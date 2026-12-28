#include "main_window.hpp"

#include "about_dialog.hpp"
#include "catalog_controller.hpp"
#include "catalog_tool_button.hpp"
#include "places_header_button.hpp"
#include "components_panel.hpp"
#include "directory_item_delegate.hpp"
#include "drag_views.hpp"
#include "drop_router.hpp"
#include "external_component_detection.hpp"
#include "file_command_controller.hpp"
#include "interface_font.hpp"
#include "main_menu_dialog.hpp"
#include "navigation_button.hpp"
#include "navigation_controller.hpp"
#include "operation_notice.hpp"
#include "page_button.hpp"
#include "places_controller.hpp"
#include "preview_controller.hpp"
#include "preview_modified_label.hpp"
#include "preview_name_label.hpp"
#include "project_dialogs.hpp"
#include "release_configuration.hpp"
#include "rename_interaction_guard.hpp"
#include "selection_controller.hpp"
#include "settings_dialog.hpp"
#include "startup_registration.hpp"
#include "status_presenter.hpp"
#include "toolbar_fields.hpp"
#include "trash_controller.hpp"
#include "ui_text.hpp"
#include "update_dialog.hpp"
#include "window_shell.hpp"
#include "zoom_preview.hpp"
#include "vove/search/global_search.hpp"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QLabel>
#include <QSettings>
#include <QScrollBar>
#include <QScreen>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <utility>

namespace vove::ui {
namespace {
QString application_version() {
    const auto version = QCoreApplication::applicationVersion();
    return version.isEmpty() ? updates::compiled_application_version() : version;
}
} // namespace

MainWindow::MainWindow(QString initial_path, QWidget *parent, QString preview_helper_override,
    fileops::FileOperationServiceOptions file_operation_options, const QString &batch_journal_override,
    fileops::FileTransferServiceOptions file_transfer_options, QString global_search_helper_override,
    MainWindow *origin)
    : QMainWindow(parent), session_(origin ? origin->session_ : std::make_shared<WindowSession>()),
      settings_(std::make_unique<WindowSettings>()) {
    if (!origin) session_->journalOverride_ = batch_journal_override;
    install_main_menu_dialog_frames(this);
    shell_ = std::make_unique<WindowShell>(*this, WindowShellCallbacks{
        .preferences_changed = [this] { share_preferences(); schedule_settings_save(); },
        .language_changed = [this](AppLanguage) { retranslate_modules(); },
        .style_changed = [this](const ViewerStyle &style) { apply_style(style); },
    }, QString{}, origin ? origin->shell_.get() : nullptr);
    const auto &w = shell_->widgets();
    catalog_ = std::make_unique<CatalogController>(std::move(global_search_helper_override));
    delegate_ = std::make_unique<DirectoryItemDelegate>();
    w.listView->setModel(&catalog_->model());
    w.listView->setItemDelegate(delegate_.get());
    status_ = std::make_unique<StatusPresenter>(*w.status, *w.fileDetails, *w.previewSize,
                                                new OperationNotice(this));
    preview_ = std::make_unique<PreviewController>(nullptr, std::move(preview_helper_override));
    preview_->attachViews({this, &catalog_->model(), w.listView, w.previewCanvas, w.previewName,
        w.previewModified, w.previewFormat, w.previewSupport, w.pageNavigation,
        w.previousPageButton, w.nextPageButton, w.passwordButton, w.pageIndicator,
        w.cancelPreviewAttemptAction}, {
        .request_source_revalidation = [this] {
            if (catalog_ && !shuttingDown_) {
                catalog_->refresh_directory_sources();
                catalog_->resume_polling(120);
            }
        },
        .status_changed = [this] {
            if (status_ && preview_) status_->setSelectedFile(preview_->selectedFileSize(),
                                                             preview_->selectedColorSummary(),
                                                             preview_->selectedColorDetails(),
                                                             preview_->pendingColorRequest());
        },
    });
    navigation_ = std::make_unique<NavigationController>(catalog_->model(), NavigationViews{
        w.listView, w.pathEdit, w.historyMenu, w.backButton, w.forwardButton, w.upButton,
        w.historyButton, this, w.copyAddressButton}, NavigationActions{
        .ordinary_view = [this] { return catalog_->ordinary_view(); },
        .restore_allowed = [this] { return !catalog_->search_active() && !catalog_->trash_active(); },
        .trash_view = [this] { return catalog_->trash_active(); },
        .prepare_directory = [this] { catalog_->prepare_navigation(); },
        .open_directory = [this](const QString &path) { catalog_->open_directory(path); },
        .settings_changed = [this] { schedule_settings_save(); },
        .selection_changed = [this] {
            preview_->selectedEntryChanged(shell_->widgets().listView->currentIndex());
        },
        .commands_changed = [this] { refresh_selection_presentation(); },
        .previews_changed = [this] {
            preview_->updatePreviewContext({catalog_->search_active() ? PreviewCatalogMode::global_search :
                catalog_->recursive_active() ? PreviewCatalogMode::recursive : catalog_->trash_active() ?
                PreviewCatalogMode::trash : PreviewCatalogMode::directory, navigation_->restore_pending()});
            preview_->schedule();
        },
        .message = [this](const QString &text) { status_->setOperationMessage(text); },
    });
    FileCommandPorts ports;
    ports.peer_occupied = [this] { return peer_occupied(); };
    ports.show_peer_recovery = [this] {
        for (auto *peer : std::as_const(session_->windows_)) {
            if (peer == this || peer->commands_->busy() ||
                !(peer->commands_->recovery_pending() || peer->commands_->journal_blocked())) continue;
            peer->open_external_paths({});
            peer->commands_->show_unfinished_operation_dialog();
            return true;
        }
        return false;
    };
    ports.dialog_owner = this;
    ports.selection = [this] { return selection_ ? selection_->selection_snapshot() : SelectionSnapshot{}; };
    ports.selection_for_actions = [this] { return selection_ ? selection_->action_summary() : SelectionActionSummary{}; };
    ports.catalog = [this] {
        return FileCommandCatalogState{catalog_->path(),
            catalog_->update().state == catalog::CatalogSessionState::ready,
            catalog_->trash_active(), catalog_->search_active(), catalog_->recursive_active(),
            catalog_->search_ready(), shell_->widgets().listView->dragEnabled(),
            catalog_->search_query_current(), catalog_->removed_search_paths(), catalog_->search_generation()};
    };
    ports.entry_names = [this](const QString &parent_path) { return catalog_->model().all_entry_names(parent_path); };
    ports.guard_rename_editor = [canvas = w.previewCanvas](QDialog &dialog) {
        RenameInteractionGuard::install(dialog, *canvas);
    };
    ports.adjacent_rename_file = [this](int direction) -> std::optional<core::DirectoryEntry> {
        const auto current = shell_->widgets().listView->currentIndex();
        const auto &model = catalog_->model();
        if (!current.isValid() || (direction != 1 && direction != -1)) return {};
        for (int row = current.row() + direction; row >= 0 && row < model.rowCount(); row += direction) {
            const auto *entry = model.entry_at(model.index(row, 0));
            if (entry && entry->kind == core::EntryKind::file) return *entry;
        }
        return {};
    };
    ports.select_rename_file = [this](const core::DirectoryEntry &expected) {
        const auto &model = catalog_->model();
        const auto index = model.index(model.row_for_id(expected.id), 0);
        const auto *entry = model.entry_at(index);
        if (!entry || entry->kind != core::EntryKind::file || !same_entry_snapshot(*entry, expected)) return false;
        auto *grid = shell_->widgets().listView;
        grid->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
        grid->scrollTo(index, QAbstractItemView::EnsureVisible);
        return true;
    };
    ports.trash_operation_items = [this](const std::filesystem::path &manifest) {
        return trash_ ? trash_->operation_items(manifest) : std::size_t{};
    };
    ports.begin_preview_generation = [this](bool clear) { preview_->startGeneration(clear); };
    ports.clear_pending_mosaics = [this] {
        for (auto *window : std::as_const(session_->windows_)) window->preview_->cancelFolderPreviews();
    };
    ports.stop_animation = [this] { preview_->stopSelectedAnimation(); };
    ports.stop_preview_readers = [this] { preview_->pauseReaders(); };
    ports.readers_idle = [this] {
        if (!preview_->readersIdle()) return false;
        if (readersSuspended_)
            for (auto *peer : std::as_const(session_->windows_))
                if (peer != this && !peer->preview_->readersIdle()) return false;
        return true;
    };
    ports.suspend_preview_dispatch = [this] {
        preview_->suspendDispatch();
        if (readersSuspended_) return;
        readersSuspended_ = true;
        for (auto *peer : std::as_const(session_->windows_)) {
            if (peer == this) continue;
            peer->preview_->suspendDispatch();
            if (!peer->preview_->readersIdle()) peer->preview_->startGeneration(false);
        }
    };
    ports.resume_preview_dispatch = [this](int delay) {
        preview_->resume(delay);
        if (!std::exchange(readersSuspended_, false)) return;
        for (auto *peer : std::as_const(session_->windows_))
            if (peer != this) peer->preview_->resume(delay);
    };
    ports.mark_preview_unverified = [this](const QString &path) { preview_->markPreviewUnverified(path); };
    ports.mark_all_previews_unverified = [this] { preview_->markAllPreviewsUnverified(); };
    ports.status_changed = [this](const QString &text) { status_->setOperationMessage(text); };
    ports.actions_changed = [this](const FileCommandActionState &state) { apply_command_actions(state); };
    ports.activity_changed = [this] { publish_operation_activity(); };
    ports.diagnostic_changed = [this](const char *name, const QVariant &value) { setProperty(name, value); };
    ports.file_in_use = [this] { status_->notifyFileInUse(); };
    ports.clear_selection = [this] { preview_->clearSelection(); };
    ports.refresh_directory_sources = [this] { catalog_->refresh_directory_sources(); };
    ports.prepare_recovery_catalog = [this] { catalog_->leave_trash_for_recovery(); };
    ports.poll_catalog = [this](int interval) { catalog_->resume_polling(interval); };
    ports.reveal_paths = [this](const QStringList &paths) { navigation_->reveal_after_refresh(paths); };
    ports.refresh_after_rename = [this](const QString &path) { refresh_after_rename({path}); };
    ports.refresh_after_batch_rename = [this](const QStringList &paths) { refresh_after_rename(paths); };
    ports.load_trash_catalog = [this](bool discover) {
        if (trash_) trash_->load(discover);
        for (auto *peer : std::as_const(session_->windows_))
            if (peer != this) peer->trash_->load(false);
    };
    ports.mark_saved_search_dirty = [this] { catalog_->mark_saved_search_dirty(); };
    ports.observe_search_path = [this](const QString &path) { catalog_->observe_search_path(path); };
    ports.reconcile_search_move = [this](const QStringList &paths) {
        catalog_->reconcile_search_move(paths);
        for (auto *peer : std::as_const(session_->windows_)) {
            if (peer == this) continue;
            if (peer->catalog_->search_active()) peer->catalog_->reconcile_search_move(paths);
            else if (peer->catalog_->ordinary_view() && std::ranges::any_of(paths, [peer](const QString &path) {
                return PlacesController::same_directory_path(peer->catalog_->path(), QFileInfo(path).path());
            })) peer->catalog_->request_recheck();
        }
    };
    ports.schedule_search = [this] { catalog_->schedule_search(); };
    ports.open_path = [this](const QString &path, bool history) { navigation_->open(path, history); };
    ports.open_external_paths = [this](const QStringList &paths) { open_external_paths(paths); };
    ports.open_external_items_in_parent = [this](const QStringList &paths) { open_external_items_in_parent(paths); };
    ports.pin_path = [this](const QString &path) { if (places_) places_->add_favorite(path); };
    commands_ = std::make_unique<FileCommandController>(std::move(ports), FileCommandOptions{
        .file_operations = std::move(file_operation_options),
        .file_transfers = std::move(file_transfer_options),
        .journal_override = session_->journalOverride_,
        .transfer_probes = {},
        .drop_probes = {},
    }, this);
    commands_->setObjectName(QStringLiteral("fileCommandController"));
    selection_ = std::make_unique<SelectionController>(*w.listView, catalog_->model(), SelectionActions{
        w.createFolderAction, w.renameAction, w.deleteAction, w.copyNamesAction, w.copyPathsAction,
        w.copyObjectsAction, w.pasteObjectsAction, w.cancelPreviewAttemptAction, w.cutObjectsAction}, SelectionCallbacks{
        .availability = [this] { return commands_->availability(); },
        .status = [this](QString text) { status_->setOperationMessage(std::move(text)); },
        .paste_requested = [this] { commands_->paste_objects(); },
        .can_paste_objects = [this] {
            if (!commands_->can_paste_objects()) return false;
#ifdef Q_OS_MACOS
            // A context click can highlight a place without navigating there.
            // The command always targets the open directory, never a highlight.
            const auto &views = shell_->widgets();
            auto *focus = focusWidget();
            if (focus == views.favorites || focus == views.directoryTree) {
                const auto path = focus == views.favorites
                    ? views.favorites->currentIndex().data(Qt::UserRole).toString()
                    : views.directoryTree->currentIndex().data(DirectoryTreeModel::PathRole).toString();
                return !path.isEmpty() && PlacesController::same_directory_path(path, catalog_->path());
            }
#endif
            return true;
        },
        .transfer_requested = [this](QList<core::DirectoryEntry>, fileops::FileTransferKind kind) {
            commands_->prompt_transfer_selected(kind);
        },
        .open_requested_path = [this](QString path) { navigation_->open(path); },
        .show_in_folder_requested = [this](core::DirectoryEntry entry) { catalog_->show_entry_in_folder(entry); },
        .can_force_preview = [this](const core::DirectoryEntry &entry) { return preview_->canForcePreview(entry); },
        .force_preview_requested = [this](qulonglong id) { preview_->forcePreview(id); },
        .extended_preview_active = [this] { return preview_->forcedPreviewActive(); },
        .native_open_allowed = [this] { return !shuttingDown_; },
        .external_applications_changed = [this] { sync_external_applications(); schedule_settings_save(); },
        .trash_menu_requested = [this](QPoint point) { trash_->show_context_menu(point); },
        .refresh_command_actions = [this] { refresh_selection_presentation(); },
        .selection_summary_changed = [this](QString text) { status_->setSelectionSummary(std::move(text)); },
        .paste_cut_requested = [this](const QList<core::DirectoryEntry> &entries, std::function<void()> complete) {
            commands_->paste_cut_objects(entries, std::move(complete));
        },
    });
    places_ = std::make_unique<PlacesController>(PlacesViewPort{
        w.favorites, w.trashFavorite, w.directoryTree, w.favoritesScrollBar}, PlacesCallbacks{
        .open_requested_path = [this](QString path) { navigation_->open(path); },
        .file_command_intent = [this](PlacesCommand command) {
            if (command == PlacesCommand::show_trash) trash_->show(); else trash_->cleanup();
        },
        .can_empty_trash = [this] { return trash_ && trash_->can_cleanup(); },
        .favorites_changed = [this] {
            for (auto *peer : std::as_const(session_->windows_))
                if (peer != this) peer->places_->restore_favorites(places_->favorite_places());
            schedule_settings_save();
        },
    });
#ifdef Q_OS_MACOS
    for (auto *model : {w.directoryTree->selectionModel(), w.favorites->selectionModel()})
        connect(model, &QItemSelectionModel::currentChanged, selection_.get(),
                &SelectionController::update_paste_action);
    connect(qApp, &QApplication::focusChanged, selection_.get(), [this](QWidget *before, QWidget *after) {
        if ((before && before->window() == this) || (after && after->window() == this))
            selection_->update_paste_action();
    });
#endif
    trash_ = std::make_unique<TrashController>(*catalog_, *commands_, TrashViews{
        this, w.listView, w.favorites, w.trashFavorite}, TrashCallbacks{
        .message = [this](const QString &text) { status_->setOperationMessage(text); },
        .changed = [this] { publish_catalog_status(); },
    });
    catalog_->attachViews({this, w.listView, w.filterEdit, w.globalSearchEdit, w.sortField,
        w.sortDirection, w.recursiveViewButton, w.refreshButton, w.globalSearchMessage,
        w.sizeSlider, delegate_.get(), w.renameAction}, *preview_, *navigation_, *commands_, *places_, *selection_, {
        .settings_changed = [this] { schedule_settings_save(); },
        .status_changed = [this] { publish_catalog_status(); },
        .drag_active = [this] { return drops_ && drops_->active(); },
        .leave_trash = [this] { trash_->leave(); },
        .refresh_trash = [this] { trash_->load(); },
    });
    drops_ = std::make_unique<DropRouter>(DropViewPort{w.listView, w.directoryTree, w.favorites,
        w.trashFavorite, w.favoritesHeader, w.previewPanel, w.previewCanvas}, catalog_->model(), DropCallbacks{
        .state = [this] { return DropState{catalog_->path(), catalog_->trash_active(),
            catalog_->search_active(), catalog_->recursive_active()}; },
        .can_transfer = [this] { return commands_->drop_transfer_allowed(); },
        .can_validate_external = [this] { return commands_->external_drop_validation_allowed(); },
        .recovery_pending = [this] { return commands_->recovery_pending() || commands_->journal_blocked(); },
        .pin_requested = [this](QStringList paths) { for (const auto &path : paths) places_->add_favorite(path); },
        .begin_external_directory_validation = [this](QStringList paths) {
            return commands_->begin_external_directory_drop(ExternalDirectoryDropIntent::pin, std::move(paths));
        },
        .begin_external_transfer_validation = [this](QStringList paths, QString destination,
            fileops::FileTransferKind kind, bool to_trash, QList<core::DirectoryEntry> search_entries) {
            return commands_->begin_external_transfer_drop(std::move(paths), destination, kind,
                to_trash, false, std::move(search_entries));
        },
        .transfer_requested = [this](QList<core::DirectoryEntry> entries, QString destination,
            fileops::FileTransferKind kind) { return commands_->start_transfer_selection(entries, destination, kind); },
        .trash_requested = [this](QList<core::DirectoryEntry> entries) { return commands_->prompt_move_entries_to_trash(entries); },
        .drag_status_changed = [this](std::optional<DragStatusMessage> message) {
            status_->setDragStatus(std::move(message));
            setProperty("dragStatusActive", status_->dragStatusActive());
        },
        .open_external_paths = [this](QStringList paths) { open_external_paths(paths); },
        .peer_source = [this](const QObject *source) -> DropRouter * {
            for (auto *peer : std::as_const(session_->windows_)) {
                if (peer == this) continue;
                const auto &views = peer->shell_->widgets();
                if (trusted_internal_drop_source(source, views.listView, views.listView->viewport()) ||
                    trusted_internal_drop_source(source, views.directoryTree, views.directoryTree->viewport()))
                    return peer->drops_.get();
            }
            return nullptr;
        },
        .receive_objects = [this](const QList<core::DirectoryEntry> &entries, const QString &destination,
                                  fileops::FileTransferKind kind) {
            return commands_->start_object_transfer(entries, destination, kind);
        },
    });
    QObject *owners[]{catalog_.get(), preview_.get(), navigation_.get(), selection_.get(),
                      places_.get(), trash_.get(), drops_.get(), status_.get()};
    for (auto *owner : owners) owner->setParent(this);
    connect_commands();
    settings_->set_save_provider([this] { return capture_settings(); });
    restore_settings(origin);
    for (auto *peer : std::as_const(session_->windows_)) {
        peer->occupied_ = peer->commands_->owns_operation();
        if (peer->readersSuspended_) preview_->suspendDispatch();
    }
    session_->windows_.append(this);
    if (!origin) {
        commands_->load_recovery_state();
        static_cast<void>(commands_->refresh_current_operation_journal_state());
    }
    if (initial_path.isEmpty()) initial_path = preferences_.last_path;
    if (initial_path.isEmpty()) initial_path = QDir::homePath();
    navigation_->open(initial_path);
    QTimer::singleShot(0, this, [this] {
        preview_->bindMonitorProfile();
        trash_->load(false);
    });
}

MainWindow::~MainWindow() {
    shuttingDown_ = true;
    detach_window();
    settings_.reset();
    catalog_->stop();
    drops_.reset();
    trash_.reset();
    commands_.reset();
    selection_.reset();
    preview_->stop();
    preview_.reset();
    navigation_.reset();
    places_.reset();
    catalog_.reset();
    delegate_.reset();
    status_.reset();
    shell_.reset();
}

MainWindow *WindowSession::current() const {
    return windows_.isEmpty() ? nullptr : windows_.front();
}

bool WindowSession::deliver(const QStringList &paths) {
    auto *target = current();
    if (!target) return false;
    if (paths.isEmpty()) target->new_window();
    else target->open_external_paths(paths);
    return true;
}

void WindowSession::shutdown() {
    while (auto *window = current()) delete window;
}

MainWindow *MainWindow::new_window() {
    auto *window = new MainWindow(navigation_->path(), nullptr, {}, {}, {}, {}, {}, this);
    window->setAttribute(Qt::WA_DeleteOnClose);
    if (!window->isMaximized() && !window->isFullScreen()) {
        auto bounds = screen()->availableGeometry();
        auto rect = window->geometry();
        rect.moveTopLeft(geometry().topLeft() + QPoint(24, 24));
        if (rect.right() > bounds.right()) rect.moveLeft(bounds.left());
        if (rect.bottom() > bounds.bottom()) rect.moveTop(bounds.top());
        window->move(rect.topLeft());
    }
    window->open_external_paths({});
    return window;
}

void MainWindow::changeEvent(QEvent *event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && isActiveWindow() && session_ &&
        session_->windows_.removeOne(this)) session_->windows_.prepend(this);
}

void MainWindow::detach_window() {
    if (!session_->windows_.removeOne(this)) return;
    if (auto *next = session_->current(); next && commands_ &&
        (commands_->recovery_pending() || commands_->journal_blocked())) {
        next->commands_->load_recovery_state();
        static_cast<void>(next->commands_->refresh_current_operation_journal_state());
    }
    for (auto *peer : std::as_const(session_->windows_)) {
        if (readersSuspended_) peer->preview_->resume(0);
        if (occupied_) peer->commands_->update_actions();
    }
}

bool MainWindow::peer_occupied() const {
    for (auto *peer : std::as_const(session_->windows_))
        if (peer != this && peer->commands_->owns_operation()) return true;
    return false;
}

void MainWindow::notify_peers() {
    if (!commands_ || shuttingDown_ || peerUpdatePending_ || session_->windows_.size() < 2) return;
    // Refresh buttons after callbacks finish, not in the middle of a multi-step move.
    // Commands themselves always check live state synchronously.
    peerUpdatePending_ = true;
    QTimer::singleShot(0, this, [this] {
        peerUpdatePending_ = false;
        const auto occupied = commands_->owns_operation();
        if (std::exchange(occupied_, occupied) == occupied) return;
        for (auto *peer : std::as_const(session_->windows_)) {
            if (peer == this) continue;
            peer->commands_->update_actions();
            if (!occupied) peer->preview_->scheduleIfIdle();
        }
    });
}

void MainWindow::share_preferences() {
    if (restoringSettings_ || shuttingDown_ || !shell_) return;
    for (auto *peer : std::as_const(session_->windows_)) {
        if (peer == this) continue;
        if (peer->shell_->language() != shell_->language())
            static_cast<void>(peer->shell_->apply_language(shell_->language()));
        if (peer->shell_->theme() != shell_->theme()) peer->shell_->apply_theme(shell_->theme());
    }
}

void MainWindow::sync_external_applications() {
    for (auto *peer : std::as_const(session_->windows_))
        if (peer != this) peer->selection_->set_registry_data(selection_->external_applications());
}

void MainWindow::connect_commands() {
    const auto &w = shell_->widgets();
    connect(w.newWindowAction, &QAction::triggered, this, [this] { new_window(); });
    connect(w.pathEdit, &QLineEdit::returnPressed, this, [this] { navigation_->open(shell_->widgets().pathEdit->text()); });
    connect(w.chooseFolderAction, &QAction::triggered, this, [this] {
        navigation_->choose_directory(shell_->widgets().chooseFolderAction->text());
    });
    connect(w.addFavoriteButton, &QToolButton::clicked, this, [this] { places_->add_current_favorite(); });
    connect(w.createFolderAction, &QAction::triggered, this, [this] {
        const auto *view = shell_->widgets().listView;
        const auto current = view->currentIndex();
        const auto *entry = view->selectionModel()->isSelected(current)
                                ? catalog_->model().entry_at(current) : nullptr;
        auto suggested = entry ? QString::fromUtf8(entry->name_utf8) : QString{};
        if (entry && entry->kind == core::EntryKind::file)
            suggested = QFileInfo(suggested).completeBaseName();
        commands_->prompt_create_directory(suggested);
    });
    connect(w.renameAction, &QAction::triggered, this, [this] { commands_->prompt_rename_selected(); });
    connect(w.deleteAction, &QAction::triggered, this, [this] { commands_->prompt_delete_selected(); });
    connect(w.permanentDeleteAction, &QAction::triggered, this,
            [this] { commands_->prompt_delete_selected(true); });
    connect(w.trashAction, &QAction::triggered, this, [this] { trash_->show(); });
    connect(w.settingsAction, &QAction::triggered, this, [this] { show_settings_dialog(); });
    connect(w.updateAction, &QAction::triggered, this, [this] { show_update_dialog(); });
    connect(w.componentsAction, &QAction::triggered, this, [this] { show_components_dialog(); });
    connect(w.aboutAction, &QAction::triggered, this, [this] { AboutDialog(application_version(), this).exec(); });
    connect(w.donateAction, &QAction::triggered, this, [this] { show_project_contact_dialog(this, true); });
    connect(w.reportIssueAction, &QAction::triggered, this, [this] { show_project_contact_dialog(this, false); });
    connect(w.refreshShortcut, &QShortcut::activated, this, [this] { catalog_->refresh(); });
    connect(w.backShortcut, &QShortcut::activated, this, [this] { navigation_->back(); });
    connect(w.forwardShortcut, &QShortcut::activated, this, [this] { navigation_->forward(); });
    connect(w.upShortcut, &QShortcut::activated, this, [this] { navigation_->up(); });
}
void MainWindow::apply_style(const ViewerStyle &style) {
    if (!delegate_) return;
    delegate_->set_placeholder_theme(style.theme);
    if (preview_) preview_->setFolderPlaceholder(delegate_->folder_placeholder());
    delegate_->set_folder_colors(style.folder_frame, style.folder_text);
    delegate_->set_file_label_colors(style.file_text, style.page_background, style.page_text, style.page_border);
    if (status_) status_->setThemeColors(style.muted,
        QColor(style.theme == AppTheme::white || style.theme == AppTheme::vanilla ? "#0080B3" : "#F5A623"));
    if (places_) places_->update_directory_tree();
    if (shell_) shell_->widgets().listView->viewport()->update();
}
void MainWindow::retranslate_modules() {
    if (preview_) preview_->retranslate();
    if (places_) places_->retranslate();
    if (status_) {
        status_->setInterfaceFont(shell_->widgets().listView->font());
        status_->retranslate();
    }
    if (commands_) commands_->update_actions();
    if (catalog_ && selection_) catalog_->update_tools();
}
void MainWindow::publish_catalog_status() {
    if (!status_ || !catalog_) return;
    const auto &model = catalog_->model();
    status_->setCatalogSnapshot({catalog_->update(), catalog_->trash_active(), catalog_->search_active(),
        catalog_->recursive_active(), static_cast<std::uint64_t>(model.rowCount()), model.total_size(),
        model.visible_directories(), catalog_->search_status(), catalog_->search_roots(),
        trash_ ? trash_->status_summary() : std::nullopt});
    if (selection_) selection_->update_clipboard_actions();
}
void MainWindow::publish_operation_activity() {
    if (!commands_ || shuttingDown_) return;
    status_->setOperationActivity({commands_->mutation_in_flight(), commands_->recovery_pending(), commands_->journal_blocked()});
    catalog_->update_tools();
    if (selection_) selection_->update_clipboard_actions();
}
void MainWindow::refresh_selection_presentation() {
    if (selection_) apply_selection_presentation(present_file_selection(
        selection_->action_summary(), presentedTrashView_, presentedSelectionMutationEnabled_));
}
void MainWindow::apply_selection_presentation(const FileSelectionActionState &state) {
    const auto &w = shell_->widgets();
    w.renameAction->setText(state.rename_text);
    w.renameAction->setToolTip(state.rename_tooltip);
    w.renameAction->setEnabled(state.rename_enabled);
    w.deleteAction->setText(state.delete_text);
    w.deleteAction->setEnabled(state.delete_enabled);
    w.permanentDeleteAction->setText(QCoreApplication::translate("MainWindow", "Delete permanently"));
    w.permanentDeleteAction->setEnabled(state.delete_enabled);
    if (selection_) selection_->apply_clipboard_actions(state.selection, presentedTrashView_);
}
void MainWindow::apply_command_actions(const FileCommandActionState &state) {
    notify_peers();
    presentedTrashView_ = state.availability.trash_view;
    presentedSelectionMutationEnabled_ = state.availability.selection_mutation_allowed();
    apply_selection_presentation(state);
    const auto &w = shell_->widgets();
    w.trashAction->setEnabled(state.trash_enabled);
    w.createFolderAction->setEnabled(state.create_directory_enabled);
    w.createFolderButton->setEnabled(state.create_directory_enabled);
    if (catalog_) catalog_->update_tools();
    if (selection_) selection_->update_paste_action();
}
WindowSettingsSnapshot MainWindow::capture_settings() const {
    auto snapshot = shell_->capture_presentation(preferences_);
    snapshot.last_path = navigation_->path();
    snapshot.search_roots = catalog_->search_roots();
    snapshot.favorites.clear();
    for (const auto &place : places_->favorite_places()) snapshot.favorites.push_back({place.path, place.name});
    snapshot.external_applications = selection_->external_applications();
    return snapshot;
}
void MainWindow::schedule_settings_save() {
    if (settings_ && !restoringSettings_ && !shuttingDown_) settings_->schedule_save();
}
void MainWindow::restore_settings(const MainWindow *origin) {
    restoringSettings_ = true;
    if (origin) {
        preferences_ = origin->capture_settings();
        preferences_.filter.clear();
    } else {
        QSettings stored;
        preferences_ = WindowSettings::load(stored);
    }
    selection_->set_registry_data(preferences_.external_applications);
    shell_->restore_presentation(preferences_);
    QList<FavoritePlace> favorites;
    for (const auto &place : preferences_.favorites) favorites.push_back({place.label, place.path});
    places_->restore_favorites(favorites);
    catalog_->set_search_roots(preferences_.search_roots);
    preview_->setCacheMaximumBytes(preferences_.cache_maximum_bytes);
    trash_->set_maximum_bytes(preferences_.trash_maximum_bytes);
    commands_->set_trash_maximum_bytes(preferences_.trash_maximum_bytes);
    catalog_->apply_thumbnail_extent(shell_->widgets().sizeSlider->value());
    catalog_->apply_filter();
    catalog_->apply_sort();
    apply_style(shell_->style());
    retranslate_modules();
    restoringSettings_ = false;
}
void MainWindow::open_external_path(const QString &path, const bool select_file) {
    if (select_file) { open_external_paths({path}); return; }
    if (isMinimized()) showNormal(); else show();
    raise();
    activateWindow();
    if (!path.isEmpty()) navigation_->open(path);
}
void MainWindow::open_external_paths(const QStringList &paths) {
    if (isMinimized()) showNormal(); else show();
    raise();
    activateWindow();
    QStringList normalized;
    QSet<QString> seen;
    for (const auto &path : paths) {
        auto item = QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(path)).absoluteFilePath());
#ifdef Q_OS_WIN
        const auto key = item.toCaseFolded();
#else
        const auto &key = item;
#endif
        if (!item.isEmpty() && !seen.contains(key)) { seen.insert(key); normalized.push_back(std::move(item)); }
    }
    if (!normalized.isEmpty()) commands_->request_external_open(std::move(normalized));
}
void MainWindow::open_external_items_in_parent(const QStringList &paths) {
    if (paths.isEmpty()) return;
    const auto parent = QFileInfo(paths.front()).absolutePath();
    if (parent.isEmpty()) return;
#ifdef Q_OS_WIN
    constexpr auto sensitivity = Qt::CaseInsensitive;
#else
    constexpr auto sensitivity = Qt::CaseSensitive;
#endif
    QStringList siblings;
    for (const auto &path : paths)
        if (QFileInfo(path).absolutePath().compare(parent, sensitivity) == 0) siblings.push_back(path);
    if (siblings.isEmpty()) return;
    shell_->widgets().filterEdit->clear();
    if (!PlacesController::same_directory_path(catalog_->path(), parent) || !catalog_->ordinary_view()) {
        navigation_->open_revealing(parent, siblings);
    } else {
        navigation_->reveal_after_refresh(siblings, true);
        if (catalog_->update().state == catalog::CatalogSessionState::ready) navigation_->restore_reveal();
    }
}
void MainWindow::refresh_after_rename(const QStringList &paths) {
    navigation_->reveal_after_refresh(paths);
    catalog_->refresh_directory_sources();
    catalog_->resume_polling(16);
}
SelectionSnapshot MainWindow::selection_snapshot() const { return selection_->selection_snapshot(); }
bool MainWindow::invoke_selection_command(const SelectionCommand &command) const {
    return selection_->invoke_selection_command(command);
}
void MainWindow::show_update_dialog() {
    auto configuration = updates::compiled_release_configuration();
#ifdef VOVE_UI_TEST_HOOKS
    if (property("disableUpdateNetwork").toBool()) {
        configuration.manifest_url = QUrl{};
        configuration.public_key.clear();
        configuration.releases_api_url = QUrl{};
    }
#endif
    updates::UpdateDialog dialog(std::move(configuration), application_version(), this);
    dialog.exec();
}
void MainWindow::show_components_dialog() {
    const auto specs = [](bool refresh) {
        std::vector<ComponentSpec> result{
            {QStringLiteral("LINE Seed JP"), ui_text(UiTextId::line_seed_purpose),
                QUrl(QStringLiteral("https://raw.githubusercontent.com/google/fonts/main/ofl/lineseedjp/LINESeedJP-Regular.ttf")),
                line_seed_jp_available(refresh), false},
            {QStringLiteral("Ghostscript"), ui_text(UiTextId::ghostscript_purpose),
                QUrl(QStringLiteral("https://ghostscript.com/releases/gsdnld.html")), ghostscript_available(false), true},
        };
#ifdef Q_OS_WIN
        result.push_back({QStringLiteral("Everything"), ui_text(UiTextId::everything_purpose),
            QUrl(QStringLiteral("https://www.voidtools.com/downloads/")), everything_available(refresh), false});
#elif defined(Q_OS_LINUX)
        result.push_back({QStringLiteral("bubblewrap"), ui_text(UiTextId::bubblewrap_purpose),
            QUrl(QStringLiteral("https://github.com/containers/bubblewrap")), bubblewrap_available(), true});
        result.push_back({QStringLiteral("plocate"), ui_text(UiTextId::plocate_purpose),
            QUrl(QStringLiteral("https://plocate.sesse.net/")), plocate_available(refresh), false});
#endif
        return result;
    };
    show_project_components_dialog(this, specs, [this](std::function<void()> done) {
        preview_->refreshExternalComponents(std::move(done));
    });
}
void MainWindow::show_settings_dialog() {
    SettingsDialogData data{.search_roots = catalog_->search_roots(), .applications = {},
        .startup_enabled = startup_registration_enabled(),
        .cache_maximum_bytes = preferences_.cache_maximum_bytes,
        .trash_maximum_bytes = preferences_.trash_maximum_bytes};
    for (const auto &application : selection_->external_applications())
        data.applications.push_back({application.name, application.path});
    const SettingsDialogActions actions{
        .choose_search_root = [this] {
            return QFileDialog::getExistingDirectory(this, QCoreApplication::translate("MainWindow",
                "Allow Global Search in Folder"), navigation_->path(), QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        },
        .set_startup_enabled = set_startup_registration_enabled,
        .inspect_cache = [this](SettingsCacheCompletion complete) {
            return preview_->inspectCache([complete = std::move(complete)](const CacheReply &reply) {
                complete({reply.success, reply.bytes});
            }) != 0;
        },
        .clear_cache = [this](SettingsCacheCompletion complete) {
            return preview_->clearCache([complete = std::move(complete)](const CacheReply &reply) {
                complete({reply.success, reply.bytes});
            }) != 0;
        },
        .cache_cleared = [this] {
            for (auto *window : std::as_const(session_->windows_)) window->preview_->cacheCleared();
        },
        .empty_trash = [this] { trash_->cleanup(); },
    };
    const auto result = vove::ui::show_settings_dialog(this, data, actions);
    if (!result) return;
    std::vector<std::string> encoded;
    for (const auto &root : result->search_roots) encoded.push_back(root.toUtf8().toStdString());
    QStringList roots;
    for (const auto &root : search::normalize_allowed_roots(encoded)) roots.push_back(QString::fromUtf8(root));
    for (auto *window : std::as_const(session_->windows_)) {
        const auto roots_changed = roots != window->catalog_->search_roots();
        window->catalog_->set_search_roots(roots);
        window->preferences_.cache_maximum_bytes = result->cache_maximum_bytes;
        window->preview_->setCacheMaximumBytes(result->cache_maximum_bytes);
        window->preferences_.trash_maximum_bytes = result->trash_maximum_bytes;
        window->trash_->set_maximum_bytes(result->trash_maximum_bytes);
        window->commands_->set_trash_maximum_bytes(result->trash_maximum_bytes);
        if ((roots_changed || window == this) && window->catalog_->search_active() &&
            !window->shell_->widgets().globalSearchEdit->text().trimmed().isEmpty())
            window->catalog_->start_search();
    }
    const auto applications = selection_->external_applications();
    for (const auto &application : applications)
        if (!result->retained_application_paths.contains(application.path))
            static_cast<void>(selection_->remove_external_application(application.path));
    schedule_settings_save();
}
void MainWindow::closeEvent(QCloseEvent *event) {
    if (!commands_->can_close()) { event->ignore(); return; }
    navigation_->save();
    settings_->save_now();
    if (session_->windows_.size() == 1 || commands_->owns_operation())
        static_cast<void>(commands_->save_recovery_state());
    QMainWindow::closeEvent(event);
    if (event->isAccepted() && testAttribute(Qt::WA_DeleteOnClose)) detach_window();
}

} // namespace vove::ui
