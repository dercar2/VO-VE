#include "drop_router.hpp"

#include "places_controller.hpp"

#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QScrollBar>
#include <QSet>
#include <QStyle>
#include <QUrl>

#include <algorithm>
#include <utility>

namespace vove::ui {

bool trusted_internal_drop_source(const QObject *source, const QObject *view,
                                  const QObject *viewport) noexcept {
    return source != nullptr && (source == view || source == viewport);
}

namespace {
int drag_scroll_step(const QAbstractItemView &view, const QPoint position) {
    const auto bounds = view.viewport()->rect();
    if (!bounds.contains(position)) return 0;
    const auto margin = std::min(32, bounds.height() / 3);
    const auto above = position.y() - bounds.top();
    const auto below = bounds.bottom() - position.y();
    const auto depth = margin - std::min(above, below);
    if (depth <= 0) return 0;
    const auto step = view.verticalScrollMode() == QAbstractItemView::ScrollPerItem
        ? 1 : 4 + 20 * depth / margin;
    const auto *bar = view.verticalScrollBar();
    return above < below ? -std::min(step, bar->value() - bar->minimum())
                         : std::min(step, bar->maximum() - bar->value());
}

bool same_snapshot(const core::DirectoryEntry &left, const core::DirectoryEntry &right) {
    return left.kind == right.kind && left.path_utf8 == right.path_utf8 &&
           left.size_bytes == right.size_bytes && left.modified_unix_ns == right.modified_unix_ns &&
           left.source_revision_utf8 == right.source_revision_utf8;
}
bool directories_only(const QList<core::DirectoryEntry> &entries) {
    return !entries.isEmpty() && std::ranges::all_of(entries, [](const auto &entry) {
        return entry.kind == core::EntryKind::directory;
    });
}
bool objects_only(const QList<core::DirectoryEntry> &entries) {
    return !entries.isEmpty() && std::ranges::all_of(entries, [](const auto &entry) {
        return entry.kind == core::EntryKind::file || entry.kind == core::EntryKind::directory;
    });
}
}

std::optional<QStringList> local_file_paths(const QMimeData *mime) {
    constexpr qsizetype maximum_paths = 1024;
    constexpr qsizetype maximum_path_units = 32767;
    constexpr qsizetype maximum_total_units = qsizetype{1024} * 1024;
    constexpr qsizetype maximum_mime_bytes = qsizetype{2} * 1024 * 1024;
    if (!mime || !mime->hasUrls()) return std::nullopt;
    const auto encoded = mime->data(QStringLiteral("text/uri-list"));
    if (encoded.isEmpty() || encoded.size() > maximum_mime_bytes || encoded.contains('\0')) return std::nullopt;
    const auto urls = mime->urls();
    if (urls.isEmpty() || urls.size() > maximum_paths) return std::nullopt;
    QStringList paths;
    QSet<QString> seen;
    qsizetype total{};
    for (const auto &url : urls) {
        if (!url.isValid() || !url.isLocalFile() ||
            url.scheme().compare(QStringLiteral("file"), Qt::CaseInsensitive) != 0 ||
            !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()) return std::nullopt;
        auto path = QDir::cleanPath(QDir::fromNativeSeparators(url.toLocalFile()));
        if (path.isEmpty() || path.contains(QChar::Null) || path.size() > maximum_path_units ||
            !QDir::isAbsolutePath(path)) return std::nullopt;
        total += path.size();
        if (total > maximum_total_units) return std::nullopt;
        auto key = path;
#ifdef Q_OS_WIN
        key = key.toCaseFolded();
#endif
        if (!seen.contains(key)) { seen.insert(key); paths.push_back(std::move(path)); }
    }
    return paths.isEmpty() ? std::nullopt : std::optional<QStringList>(std::move(paths));
}

DropRouter::DropRouter(DropViewPort views, DirectoryListModel &model, DropCallbacks callbacks, QObject *parent)
    : QObject(parent), views_(std::move(views)), model_(model), callbacks_(std::move(callbacks)) {
    dragScrollTimer_.setInterval(32);
    connect(&dragScrollTimer_, &QTimer::timeout, this, &DropRouter::scroll_drag_target);
    const auto watch = [this](QObject *object) {
        if (!object || watched_.contains(object)) return;
        watched_.push_back(object);
        object->installEventFilter(this);
    };
    for (auto *view : {static_cast<QAbstractItemView *>(views_.catalog.data()),
                      static_cast<QAbstractItemView *>(views_.tree.data()),
                      static_cast<QAbstractItemView *>(views_.favorites.data()),
                      static_cast<QAbstractItemView *>(views_.trash_favorite.data())})
        if (view) { view->setAcceptDrops(true); view->viewport()->setAcceptDrops(true); watch(view->viewport()); }
    for (const auto &widget : {views_.favorites_header, views_.preview_panel, views_.preview_canvas})
        if (widget) { widget->setAcceptDrops(true); watch(widget); }
    for (const auto &view : {views_.favorites, views_.trash_favorite}) if (view) {
        view->setDragEnabled(false);
        view->setDragDropMode(QAbstractItemView::DropOnly);
    }
}
DropRouter::~DropRouter() {
    for (const auto &object : watched_) if (object) object->removeEventFilter(this);
    callbacks_.drag_status_changed = {};
    clear_feedback();
}
QString DropRouter::tr(const char *text) { return QCoreApplication::translate("MainWindow", text); }

DropRouter::Target DropRouter::target_at(QAbstractItemView *view, const bool header,
                                        const QPoint position, const DropState &state,
                                        const bool internal, const bool tree_drag) const {
    Target target;
    target.pin = header;
    if (header || !view) return target;
    if (view == views_.favorites.data()) target.favorite_view = views_.favorites;
    else if (view == views_.trash_favorite.data()) target.favorite_view = views_.trash_favorite;
    target.favorite_item = target.favorite_view ? target.favorite_view->itemAt(position) : nullptr;
    target.trash = PlacesController::is_trash_favorite(target.favorite_item);
    target.pin = view == views_.favorites.data() && (!target.favorite_item || tree_drag);
    if (target.pin) return target;
    if (target.favorite_item) {
        target.transfer = true;
        if (!target.trash) target.path = target.favorite_item->data(Qt::UserRole).toString();
    } else if (view == views_.tree.data() && !tree_drag) {
        target.path = view->indexAt(position).data(DirectoryTreeModel::PathRole).toString();
        target.transfer = !target.path.isEmpty();
    } else if (view == views_.catalog.data()) {
        const auto index = view->indexAt(position);
        const auto *entry = model_.entry_at(index);
        if (entry && entry->kind == core::EntryKind::directory) target.path = QString::fromUtf8(entry->path_utf8);
        else if (!internal || !index.isValid()) target.path = state.current_path;
        target.transfer = !target.path.isEmpty();
    }
    return target;
}

void DropRouter::set_pin_highlight(bool active) {
    auto *header = views_.favorites_header.data();
    if (!header || header->property("pinDropActive").toBool() == active) return;
    header->setProperty("pinDropActive", active);
    header->style()->unpolish(header);
    header->style()->polish(header);
    header->update();
}
void DropRouter::set_favorite_target(FavoritesView *view, QListWidgetItem *item) {
    if (views_.favorites) views_.favorites->set_drop_target_item(view == views_.favorites ? item : nullptr);
    if (views_.trash_favorite) views_.trash_favorite->set_drop_target_item(view == views_.trash_favorite ? item : nullptr);
}
void DropRouter::set_move_cursor(bool move) {
    if (set_local_drag_move_feedback(move)) {
        if (cursorOverride_) { QApplication::restoreOverrideCursor(); cursorOverride_ = false; }
        return;
    }
    if (move && !cursorOverride_) {
        QApplication::setOverrideCursor(QCursor(Qt::DragMoveCursor));
        cursorOverride_ = true;
    } else if (!move && cursorOverride_) {
        QApplication::restoreOverrideCursor();
        cursorOverride_ = false;
    }
}
void DropRouter::set_status(bool transfer, bool move, int count, const QString &message) {
    if (feedback_ && feedback_->transfer == transfer && feedback_->move == move &&
        feedback_->count == count && feedback_->message == message) return;
    feedback_ = DragStatusMessage{transfer, move, count, message};
    if (callbacks_.drag_status_changed)
        callbacks_.drag_status_changed(feedback_);
}
void DropRouter::show_target_feedback(const Target &target, const int count, const bool shift,
                                      const bool known_kind) {
    const auto move = target.trash || (target.transfer && shift);
    set_pin_highlight(target.pin);
    set_favorite_target(target.pin ? nullptr : target.favorite_view,
                        target.pin ? nullptr : target.favorite_item);
    set_move_cursor(move);
    if (target.trash) set_status(false, true, count, tr("Move to VO-VE Trash: %1").arg(count));
    else if (target.pin) set_status(false, false, count, known_kind
        ? tr("Add folders to Favorites: %1").arg(count) : tr("Checking folders for Favorites\xE2\x80\xA6"));
    else set_status(true, move, count);
}
void DropRouter::clear_target_feedback() {
    set_local_drag_move_feedback(false);
    if (cursorOverride_) { QApplication::restoreOverrideCursor(); cursorOverride_ = false; }
    set_pin_highlight(false);
    set_favorite_target(nullptr, nullptr);
    if (feedback_) {
        feedback_.reset();
        if (callbacks_.drag_status_changed) callbacks_.drag_status_changed(std::nullopt);
    }
}

void DropRouter::clear_feedback() {
    stop_drag_scroll();
    externalMime_.clear();
    externalPaths_.clear();
    clear_target_feedback();
}

bool DropRouter::update_drag_scroll(QAbstractItemView *view, const QPoint position,
                                   const QMimeData *mime, const ScrollHover hover) {
    if (!view || !view->isVisible() || !view->viewport()->acceptDrops() ||
        drag_scroll_step(*view, position) == 0) {
        stop_drag_scroll();
        return false;
    }
    dragScrollView_ = view;
    dragScrollMime_ = mime;
    dragScrollPosition_ = position;
    dragScrollHover_ = hover;
    if (!dragScrollTimer_.isActive()) dragScrollTimer_.start();
    return true;
}

void DropRouter::scroll_drag_target() {
    const auto state = callbacks_.state ? callbacks_.state() : DropState{};
    const auto view = dragScrollView_;
    if (!view || !dragScrollMime_ || !view->isVisible() || !view->viewport()->acceptDrops() ||
        (view == views_.catalog && (state.trash_view || state.global_search || state.recursive_view)) ||
        (callbacks_.recovery_pending && callbacks_.recovery_pending()) ||
        !callbacks_.can_transfer || !callbacks_.can_transfer() ||
        (dragScrollHover_.needs_validation &&
         (!callbacks_.can_validate_external || !callbacks_.can_validate_external()))) {
        clear_feedback();
        return;
    }
    const auto step = drag_scroll_step(*view, dragScrollPosition_);
    if (step == 0) {
        stop_drag_scroll();
        return;
    }
    auto *bar = view->verticalScrollBar();
    bar->setValue(bar->value() + step);
    if (!view || dragScrollView_ != view) return;
    const auto hover = dragScrollHover_;
    const auto target = target_at(view, false, dragScrollPosition_, state, hover.local, false);
    const auto available = target.pin ? hover.can_pin :
        target.transfer && !(hover.search_source && target.trash);
    if (available) show_target_feedback(target, hover.count, hover.shift, hover.internal);
    else clear_target_feedback();
}

void DropRouter::stop_drag_scroll() {
    dragScrollTimer_.stop();
    dragScrollView_.clear();
    dragScrollMime_.clear();
}

bool DropRouter::eventFilter(QObject *watched, QEvent *event) {
    if (!event || !watched_.contains(watched)) return false;
    if (event->type() == QEvent::Hide && dragScrollView_ && watched == dragScrollView_->viewport()) {
        clear_feedback();
        return false;
    }
    if (event->type() == QEvent::DragLeave) {
        clear_feedback();
        event->accept();
        return true;
    }
    const auto is_drop = event->type() == QEvent::Drop;
    const auto is_enter = event->type() == QEvent::DragEnter;
    if (!is_drop && !is_enter && event->type() != QEvent::DragMove) return false;
    auto *drop = static_cast<QDropEvent *>(event);
    const auto state = callbacks_.state ? callbacks_.state() : DropState{};
    const auto catalog = views_.catalog && watched == views_.catalog->viewport();
    const auto tree = views_.tree && watched == views_.tree->viewport();
    const auto favorites = views_.favorites && watched == views_.favorites->viewport();
    const auto trash_favorite = views_.trash_favorite && watched == views_.trash_favorite->viewport();
    const auto header = views_.favorites_header && watched == views_.favorites_header;
    const auto preview = (views_.preview_panel && watched == views_.preview_panel) ||
                         (views_.preview_canvas && watched == views_.preview_canvas);
    QAbstractItemView *target_view = catalog ? static_cast<QAbstractItemView *>(views_.catalog.data())
        : tree ? static_cast<QAbstractItemView *>(views_.tree.data())
        : favorites ? static_cast<QAbstractItemView *>(views_.favorites.data())
        : trash_favorite ? static_cast<QAbstractItemView *>(views_.trash_favorite.data()) : nullptr;
    const auto reject = [this, drop] {
        clear_feedback();
        drop->ignore();
        return true;
    };
    if ((state.trash_view && (catalog || preview)) ||
        (catalog && (state.global_search || state.recursive_view))) return reject();
    const auto *mime = drop->mimeData();
    if (!mime || !(drop->possibleActions() & Qt::CopyAction)) return reject();
    const auto private_type = model_.mimeTypes().value(1);
    const auto has_private = !private_type.isEmpty() && mime->hasFormat(private_type);
    if (preview) {
        if (has_private || !callbacks_.open_external_paths) return reject();
        auto paths = local_file_paths(mime);
        if (!paths) return reject();
        clear_feedback();
        if (is_drop) {
            callbacks_.open_external_paths(std::move(*paths));
        } else {
            const auto count = static_cast<int>(paths->size());
            set_status(false, false, count,
                QCoreApplication::translate("MainWindow", "Open %n item(s)", nullptr, count));
        }
        drop->setDropAction(Qt::CopyAction);
        drop->accept();
        return true;
    }
    const QObject *source = drop->source();
#ifdef VOVE_TEST_ALLOW_SYNTHETIC_INTERNAL_DRAG
    if (!source) source = mime->property("testDragSource").value<QObject *>();
#endif
    const auto from_view = [source](const QAbstractItemView *view) {
        return trusted_internal_drop_source(source, view, view ? view->viewport() : nullptr);
    };
    if (from_view(views_.favorites) || from_view(views_.trash_favorite)) return reject();
    const auto has_tree = mime->hasFormat(QString::fromLatin1(directoryTreeDragMime));
    auto *origin = this;
    if (source && (has_private || has_tree) && callbacks_.peer_source)
        if (auto *peer = callbacks_.peer_source(source)) origin = peer;
    auto catalog_source = from_view(origin->views_.catalog);
    auto tree_source = from_view(origin->views_.tree);
#ifdef VOVE_TEST_ALLOW_SYNTHETIC_INTERNAL_DRAG
    catalog_source = catalog_source || source == nullptr;
    tree_source = tree_source || source == nullptr;
#endif
    QList<core::DirectoryEntry> entries;
    const auto internal = has_private && catalog_source && origin->model_.decode_internal_drag(mime, entries);
    const auto tree_drag = !has_private && has_tree && tree_source;
    if ((has_private && !internal) || (has_tree && !tree_drag)) return reject();
    const auto local = internal && origin == this;
    if (origin != this && !origin->callbacks_.state) return reject();
    const auto source_state = origin == this ? state : origin->callbacks_.state();
    const auto search_source = internal && source_state.global_search;
    if (internal && (!local || search_source) &&
        (!origin->views_.catalog || !origin->views_.catalog->dragEnabled() ||
        !std::ranges::all_of(entries, [origin](const auto &entry) {
            const auto *current = origin->model_.entry_for_id(entry.id);
            return current && same_snapshot(*current, entry);
        }))) return reject();
    const auto position = drop->position().toPoint();
    const auto same_grid = local || (internal && !search_source && !source_state.recursive_view &&
        PlacesController::same_directory_path(source_state.current_path, state.current_path));
    const auto target = target_at(target_view, header, position, state, same_grid, tree_drag);
    QStringList paths;
    if (internal) for (const auto &entry : entries) paths.push_back(QString::fromUtf8(entry.path_utf8));
    else {
        if (is_enter || externalMime_ != mime || externalPaths_.isEmpty()) {
            externalMime_.clear();
            externalPaths_.clear();
            if (auto parsed = local_file_paths(mime)) {
                externalMime_ = const_cast<QMimeData *>(mime);
                externalPaths_ = std::move(*parsed);
            }
        }
        paths = externalPaths_;
    }
    // Global results must be revalidated against the original search generation.
    const auto &commands = internal ? origin->callbacks_ : callbacks_;
    const auto validate_available = commands.can_validate_external && commands.can_validate_external();
    const auto transfer_available = commands.can_transfer && commands.can_transfer() &&
        (origin == this || (callbacks_.can_transfer && callbacks_.can_transfer()));
    const auto recovery = commands.recovery_pending && commands.recovery_pending();
    const auto needs_validation = !internal || search_source;
    const auto can_validate = !needs_validation || validate_available;
    const auto can_pin = (!internal || directories_only(entries)) && (tree_drag || can_validate);
    const auto can_transfer = transfer_available && can_validate && (!internal || objects_only(entries));
    const auto available = !paths.isEmpty() && (target.pin ? can_pin :
        target.transfer && can_transfer && !(search_source && target.trash));
    auto *scroll_view = !is_drop && !recovery && !paths.isEmpty() && can_transfer &&
        (catalog || (!tree_drag && (tree || favorites))) ? target_view : nullptr;
    const auto shift = drop->modifiers().testFlag(Qt::ShiftModifier);
    const ScrollHover hover{static_cast<int>(paths.size()), internal, needs_validation, can_pin, shift,
                            same_grid, search_source};
    const auto accept_hover = [drop](const bool scrolling) {
        drop->setDropAction(Qt::CopyAction);
        if (scrolling) static_cast<QDragMoveEvent *>(drop)->accept(QRect{});
        else drop->accept();
        return true;
    };
    // Enter admits an authenticated catalog payload even over a gutter; later moves
    // still enforce the exact destination. Global results remain valid drag sources.
    if (is_enter && internal && !header && !recovery && !entries.isEmpty()) {
        clear_feedback();
        return accept_hover(update_drag_scroll(scroll_view, position, mime, hover));
    }
    const auto scrolling = update_drag_scroll(scroll_view, position, mime, hover);
    if (!available) {
        // An edge accepts the hover for scrolling even when the row under it cannot accept
        // files. A real Drop still goes through the normal destination and operation checks.
        if (scrolling) {
            clear_target_feedback();
            return accept_hover(true);
        }
        reject();
        if (target.transfer && recovery) set_status(false, false, 0,
            tr("An incomplete file operation must be resolved first. Press F5"));
        return true;
    }
    const auto kind = shift ? fileops::FileTransferKind::move : fileops::FileTransferKind::copy;
    if (!is_drop) {
        show_target_feedback(target, hover.count, shift, internal || tree_drag);
        return accept_hover(scrolling);
    }
    // Capture all values before clearing feedback: validation/execution may navigate.
    clear_feedback();
    bool accepted{};
    if (target.pin) {
        if (tree_drag || (internal && !search_source)) {
            if (callbacks_.pin_requested) { callbacks_.pin_requested(paths); accepted = true; }
        } else if (callbacks_.begin_external_directory_validation)
            accepted = callbacks_.begin_external_directory_validation(paths);
    } else if (internal && !search_source) {
        if (target.trash) {
            if (commands.trash_requested) accepted = commands.trash_requested(entries);
        } else if (!local && callbacks_.receive_objects) {
            accepted = callbacks_.receive_objects(entries, target.path, kind);
        } else if (commands.transfer_requested) accepted = commands.transfer_requested(entries, target.path, kind);
    } else if (commands.begin_external_transfer_validation)
        accepted = commands.begin_external_transfer_validation(paths, target.path, kind, target.trash,
            search_source ? entries : QList<core::DirectoryEntry>{});
    if (accepted) { drop->setDropAction(Qt::CopyAction); drop->accept(); }
    else drop->ignore();
    return true;
}

} // namespace vove::ui
