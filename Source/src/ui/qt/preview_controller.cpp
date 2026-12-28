#include "preview_controller.hpp"

#include "directory_list_model.hpp"
#include "external_component_detection.hpp"
#include "format_style.hpp"
#include "page_button.hpp"
#include "preview_modified_label.hpp"
#include "preview_name_label.hpp"
#include "worker_startup_text.hpp"
#include "zoom_preview.hpp"
#include "vove/color/color_transform.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QScreen>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <CoreGraphics/CoreGraphics.h>
#endif

namespace vove::ui {
namespace {

constexpr std::uint16_t kMaxGridExtent = 320;

QString monitor_key(const QScreen *screen) {
    if (!screen) return {};
#ifdef Q_OS_MACOS
    // Display names are not unique and the Qt and CoreGraphics orders can differ.
    const auto center = screen->geometry().center();
    CGDirectDisplayID display{};
    std::uint32_t count{};
    if (CGGetDisplaysWithPoint(CGPointMake(center.x(), center.y()), 1, &display, &count) !=
            kCGErrorSuccess || count != 1) {
        return QStringLiteral("0");
    }
    return QString::number(display);
#else
    return screen->name();
#endif
}

// A revalidated image may be smaller than the pending one. Drop the model's
// old size floor only when its replacement is ready, without publishing a blank.
void replace_pending(DirectoryListModel &model, qulonglong id) {
    const auto index = model.index(model.row_for_id(id), 0);
    if (index.data(DirectoryListModel::PreviewStatusRole).toInt() !=
        DirectoryListModel::VerificationPendingStatus) return;
    const QSignalBlocker blocker(&model);
    model.clear_preview(id);
}

bool revokes_preview(const preview::helper_protocol::ResponseStatus status) {
    using Status = preview::helper_protocol::ResponseStatus;
    return status == Status::source_changed || status == Status::not_found ||
           status == Status::permission_denied || status == Status::authentication_failed;
}

#ifdef Q_OS_WIN
bool is_unc_path(const QString &path) {
    return QDir::fromNativeSeparators(path).startsWith(QStringLiteral("//"));
}
#endif

QString preview_status_text(const preview::helper_protocol::ResponseStatus status) {
    using Status = preview::helper_protocol::ResponseStatus;
    switch (status) {
    case Status::unsupported:
        return QCoreApplication::translate("MainWindow", "This format is not supported yet");
    case Status::malformed:
        return QCoreApplication::translate("MainWindow", "The file is damaged");
    case Status::disconnected:
    case Status::source_unavailable:
    case Status::source_changed:
    case Status::not_found:
        return QCoreApplication::translate("MainWindow", "The file is currently unavailable");
    case Status::authentication_failed:
    case Status::permission_denied:
        return QCoreApplication::translate("MainWindow", "Cannot access the file");
    case Status::file_in_use:
        return QCoreApplication::translate("OperationNotice", "File is in use by another application");
    case Status::too_large:
        return QCoreApplication::translate("MainWindow", "Preview exceeds image processing limits");
    case Status::pdf_input_too_large:
        return QCoreApplication::translate("MainWindow",
                                           "PDF file exceeds the 2 GiB viewing limit");
    case Status::memory_limit:
        return QCoreApplication::translate("MainWindow", "Preview memory limit exceeded");
    case Status::timed_out:
    case Status::processing_timed_out:
        return QCoreApplication::translate("MainWindow", "Preview processing time limit exceeded");
    case Status::cancelled:
        return QCoreApplication::translate("MainWindow", "Preview cancelled");
    case Status::queue_busy:
        return QCoreApplication::translate("MainWindow", "Preview is waiting for the queue");
    case Status::color_profile_required:
        return QCoreApplication::translate("MainWindow", "A color profile is required for preview");
    case Status::password_required:
        return QCoreApplication::translate("MainWindow", "The document is password-protected");
    case Status::document_password_incorrect:
        return QCoreApplication::translate("MainWindow", "Incorrect password");
    case Status::ghostscript_required:
        return ghostscript_available(false)
                   ? QCoreApplication::translate(
                         "MainWindow",
                         "Ghostscript is installed, but it could not be started for this preview")
                   : QCoreApplication::translate(
                         "MainWindow",
                         "Ghostscript is not installed\n\nIt is required to preview PS, EPS, "
                         "and legacy AI files without an embedded thumbnail");
    case Status::embedded_preview_unavailable:
        return QCoreApplication::translate(
            "MainWindow",
            "Embedded preview is unavailable\n\nThe file does not contain a recognized embedded "
            "thumbnail");
    case Status::internal_error:
        return QCoreApplication::translate("MainWindow", "Failed to generate preview");
    case Status::worker_start_failed:
        return worker_startup_message();
    case Status::success_cached:
    case Status::success_offline_cached:
    case Status::success_decoded:
        return QCoreApplication::translate("MainWindow", "Preparing preview…");
    }
    return QCoreApplication::translate("MainWindow", "Failed to generate preview");
}

QString localized_color_model(QString model) {
    if (model == QStringLiteral("MIXED")) {
        return QCoreApplication::translate("MainWindow", "Mixed");
    }
    if (model == QStringLiteral("LAB")) {
        return QStringLiteral("Lab");
    }
    return model;
}

color::ProfileReport preview_profiles(const QString &payload) {
    // Older offline previews carry this warning without a structured report.
    if (payload == QLatin1StringView(color::kUnprofiledCmykApproximation))
        return {.source = color::SourceProfile::approximate};
    return color::decode_profiles(payload.toStdString());
}

QString painted_spaces(unsigned int mask, const std::string &names, const std::string &shared) {
    QStringList spaces;
    if (mask & VOVE_COLOR_GRAY) spaces << QStringLiteral("DeviceGray");
    if (mask & VOVE_COLOR_RGB) spaces << QStringLiteral("DeviceRGB");
    if (mask & VOVE_COLOR_CMYK) spaces << QStringLiteral("DeviceCMYK");
    if (mask & VOVE_COLOR_LAB) spaces << QStringLiteral("Lab");
    if (mask & VOVE_COLOR_CAL_GRAY) spaces << QStringLiteral("CalGray");
    if (mask & VOVE_COLOR_CAL_RGB) spaces << QStringLiteral("CalRGB");
    if (mask & VOVE_COLOR_PROCESS_INK) spaces << QStringLiteral("CMYK");
    if (mask & VOVE_COLOR_SPOT) spaces << QCoreApplication::translate("MainWindow", "Spot colors");
    if (!names.empty()) spaces << QString::fromStdString(names);
    if (!shared.empty()) spaces << QString::fromStdString(shared);
    if ((mask & 0xf0U) && names.empty() && shared.empty()) spaces << QStringLiteral("ICC");
    return spaces.join(QStringLiteral(", "));
}

QString pdf_color_summary(const color::ProfileReport &report, QString model, QString &details) {
    using color::OutputProfile;
    const auto &paint = report.paint;
    const auto destination = QString::fromStdString(report.destination);
    QString output;
    switch (report.output) {
    case OutputProfile::document: output = QCoreApplication::translate("MainWindow", "Output ICC: ") + destination; break;
    case OutputProfile::page: output = QCoreApplication::translate("MainWindow", "Page output ICC: ") + destination; break;
    case OutputProfile::condition: output = QCoreApplication::translate("MainWindow", "Output ICC not embedded"); break;
    case OutputProfile::none: output = QCoreApplication::translate("MainWindow", "Output not specified"); break;
    case OutputProfile::unavailable: output = QCoreApplication::translate("MainWindow", "Output undetermined"); break;
    }
    if ((paint.vectors | paint.images) & VOVE_COLOR_SPOT) {
        if (!model.isEmpty()) model += QStringLiteral(" + ");
        model += QCoreApplication::translate("MainWindow", "Spot colors");
    }
    QStringList lines{output};
    if (report.output == OutputProfile::condition) {
        auto condition = destination;
        if (destination == QLatin1String("CGATS TR 001"))
            condition = QStringLiteral("SWOP (USA), ") + destination;
        lines << (paint.page ? QCoreApplication::translate("MainWindow", "Page condition: ") : QCoreApplication::translate("MainWindow", "Condition: ")) + condition;
    }
    if (paint.kind == 'X') lines << QStringLiteral("Output Intent: PDF/X");
    if (paint.kind == 'A') lines << QStringLiteral("Output Intent: PDF/A");
    if (paint.vectors)
        lines << QCoreApplication::translate("MainWindow", "Vector and text: ") + painted_spaces(paint.vectors, paint.vector_profiles, report.objects);
    if (paint.images)
        lines << QCoreApplication::translate("MainWindow", "Images: ") + painted_spaces(paint.images, paint.image_profiles, report.objects);
    if (!paint.vectors && !paint.images && !report.objects.empty())
        lines << QCoreApplication::translate("MainWindow", "Objects: ") + QString::fromStdString(report.objects);
    details = lines.join(QLatin1Char('\n'));
    return model.isEmpty() ? output : output + QStringLiteral(" · ") + model;
}

QString color_summary(QString model, const color::ProfileReport &report,
                      const preview::helper_protocol::PreviewProvenance provenance, QString &details) {
    using color::SourceProfile;
    using color::OutputProfile;
    QString profile;
    switch (report.source) {
    case SourceProfile::approximate:
        return QCoreApplication::translate("MainWindow", "CMYK without profile · approximate colors");
    case SourceProfile::embedded:
        profile = QString::fromStdString(report.name);
        break;
    case SourceProfile::fallback:
    case SourceProfile::absent:
        profile = QCoreApplication::translate("MainWindow", "Profile not embedded");
        break;
    case SourceProfile::per_object:
        return pdf_color_summary(report, localized_color_model(std::move(model)), details);
    case SourceProfile::unavailable:
        if (provenance == preview::helper_protocol::PreviewProvenance::embedded_preview)
            return QCoreApplication::translate("MainWindow", "Document profile unavailable");
        profile = QCoreApplication::translate("MainWindow", "Document profile unavailable");
        break;
    }
    if (!report.objects.empty())
        profile += QStringLiteral(" (") + QString::fromStdString(report.objects) + QLatin1Char(')');
    if (report.output == OutputProfile::document || report.output == OutputProfile::page) {
        profile += QStringLiteral(" · ");
        profile += report.output == OutputProfile::page ? QCoreApplication::translate("MainWindow", "Page output: ") : QCoreApplication::translate("MainWindow", "Output: ");
        profile += QString::fromStdString(report.destination);
    }
    model = localized_color_model(std::move(model));
    return model.isEmpty() ? profile : model + QStringLiteral(": ") + profile;
}

} // namespace

PreviewController::PreviewController(QObject *parent, QString helper_program_override)
    : QObject(parent), previewClient_(this, 12'000, helper_program_override),
      gifAnimationClient_(this, std::move(helper_program_override)),
      folderMosaicController_(previewClient_, this) {
    previewTimer_ = new QTimer(this);
    previewTimer_->setObjectName(QStringLiteral("previewDispatchTimer"));
    previewTimer_->setSingleShot(true);
    previewTimer_->setInterval(40);
    connect(previewTimer_, &QTimer::timeout, this, [this] { dispatchVisiblePreviews(); });
    thumbnailSettleTimer_ = new QTimer(this);
    thumbnailSettleTimer_->setSingleShot(true);
    thumbnailSettleTimer_->setInterval(160);
    connect(thumbnailSettleTimer_, &QTimer::timeout, this, [this] { dispatchVisiblePreviews(); });
    nestedTimer_ = new QTimer(this);
    nestedTimer_->setSingleShot(true);
    nestedTimer_->setInterval(400);
    connect(nestedTimer_, &QTimer::timeout, this, [this] { dispatchVisiblePreviews(true); });
    folderDetailTimer_ = new QTimer(this);
    folderDetailTimer_->setSingleShot(true);
    folderDetailTimer_->setInterval(350);
    connect(folderDetailTimer_, &QTimer::timeout, this, &PreviewController::refineFolder);
    previewClient_.set_reply_handler(
        [this](PreviewReply reply) { handle_preview_reply(std::move(reply)); });
    folderMosaicController_.set_reply_handler(
        [this](FolderMosaicReply reply) { handle_folder_mosaic(std::move(reply)); });
}

PreviewController::~PreviewController() {
    if (views_.canvas != nullptr) {
        views_.canvas->animation_toggle = {};
    }
    gifAnimationClient_.frame_ready = {};
    gifAnimationClient_.finished = {};
    folderMosaicController_.set_reply_handler({});
    previewClient_.set_reply_handler({});
    stop();
}

void PreviewController::attachViews(PreviewViews views, PreviewCallbacks callbacks) {
    Q_ASSERT(views_.model == nullptr);
    Q_ASSERT(views.window && views.model && views.catalog && views.canvas && views.name &&
             views.modified && views.format && views.support && views.page_navigation &&
             views.previous_page && views.next_page && views.password && views.page_indicator &&
             views.cancel_attempt);
    views_ = views;
    callbacks_ = std::move(callbacks);
    connect(views_.model, &QAbstractItemModel::dataChanged, this,
            [this](const QModelIndex &first, const QModelIndex &last, const QList<int> &roles) {
                if (!selectedCatalogEntryId_ || selectedEntryId_ ||
                    (!roles.isEmpty() && !roles.contains(DirectoryListModel::ThumbnailRole) &&
                     !roles.contains(DirectoryListModel::PreviewStatusRole))) return;
                const auto current = views_.catalog->currentIndex();
                if (current.row() >= first.row() && current.row() <= last.row()) showFolder(current);
            });
    windowAvailable_ = views_.window->isVisible() && !views_.window->isMinimized();
    views_.window->installEventFilter(this);
    views_.canvas->installEventFilter(this);
    views_.modified->installEventFilter(this);
    views_.canvas->set_indicator_font(views_.modified->font());
    connect(
        views_.catalog->selectionModel(), &QItemSelectionModel::currentChanged, this,
        [this](const QModelIndex &current, const QModelIndex &) { selectedEntryChanged(current); });
    connect(views_.catalog->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        nestedTimer_->stop();
        folderMosaicController_.cancel_nested();
        if (thumbnailSettleTimer_->isActive()) return;
        scheduleIfIdle();
    });
    connect(views_.model, &QAbstractItemModel::rowsInserted, this, [this] { scheduleIfIdle(); });
    connect(views_.model, &QAbstractItemModel::modelReset, this, [this] {
        views_.modified->set_modified_time(std::nullopt);
        scheduleIfIdle();
    });
    connect(views_.model, &QAbstractItemModel::dataChanged, this, [this] { scheduleIfIdle(); });
    connect(views_.model, &QAbstractItemModel::layoutChanged, this, [this] { scheduleIfIdle(); });
    connect(views_.previous_page, &QToolButton::clicked, this, [this] {
        if (selectedPageIndex_ > 0) {
            requestSelectedPage(selectedPageIndex_ - 1U);
        }
    });
    connect(views_.next_page, &QToolButton::clicked, this, [this] {
        if (selectedPageIndex_ + 1U < selectedPageCount_) {
            requestSelectedPage(selectedPageIndex_ + 1U);
        }
    });
    connect(views_.page_indicator, &QLineEdit::returnPressed, this, [this] {
        if (const auto page = views_.page_indicator->accept_page(); page && *page != selectedPageIndex_)
            requestSelectedPage(*page);
    });
    connect(views_.password, &QToolButton::clicked, this,
            &PreviewController::promptForDocumentPassword);
    connect(views_.cancel_attempt, &QAction::triggered, this,
            &PreviewController::cancelForcedPreview);
    gifAnimationClient_.frame_ready = [this](QImage image, const QString &key, bool animated) {
        if (key != selectedAnimationKey_ || selectedEntryId_ == 0)
            return;
        const bool first_frame = selectedAnimationImage_.isNull();
        selectedAnimationImage_ = std::move(image);
        selectedAnimationAnimated_ = animated;
        views_.canvas->set_animation_frame(selectedAnimationImage_, key);
        views_.canvas->set_animation_state(!animated ? ZoomPreview::AnimationState::hidden
                                           : gifAnimationClient_.paused()
                                               ? ZoomPreview::AnimationState::paused
                                               : ZoomPreview::AnimationState::playing);
        if (first_frame) {
            update_page_navigation(0, 1);
            update_preview_support_label(true);
            if (selectedColorSummary_.isEmpty()) selectedColorSummary_ = QStringLiteral("RGB");
            notifyStatus();
        }
    };
    gifAnimationClient_.finished = [this](bool success, const QString &detail) {
        if (selectedAnimationKey_.isEmpty())
            return;
        if (success) {
            views_.canvas->set_animation_state(selectedAnimationAnimated_
                                                   ? ZoomPreview::AnimationState::finished
                                                   : ZoomPreview::AnimationState::hidden);
        } else {
            selectedAnimationFailed_ = true;
            views_.canvas->set_animation_state(ZoomPreview::AnimationState::hidden);
            views_.support->setText(
                QCoreApplication::translate("MainWindow", "Animation unavailable"));
            views_.support->setToolTip(detail);
            views_.support->show();
            if (selectedAnimationImage_.isNull())
                ensureSelectedPreview();
        }
    };
    views_.canvas->animation_toggle = [this] {
        if (gifAnimationClient_.active()) {
            gifAnimationClient_.set_paused(!gifAnimationClient_.paused());
            views_.canvas->set_animation_state(gifAnimationClient_.paused()
                                                   ? ZoomPreview::AnimationState::paused
                                                   : ZoomPreview::AnimationState::playing);
        } else if (!selectedAnimationKey_.isEmpty()) {
            stopSelectedAnimation();
            ensureSelectedPreview();
        }
    };

    publishRuntimeState();
    refreshExternalComponents();
    QTimer::singleShot(0, this, [this] { bindMonitorProfile(); });
}

bool PreviewController::eventFilter(QObject *watched, QEvent *event) {
    if (event == nullptr) {
        return false;
    }
    if (watched == views_.window &&
        (event->type() == QEvent::Show || event->type() == QEvent::Hide ||
         event->type() == QEvent::WindowStateChange || event->type() == QEvent::WindowActivate)) {
        QTimer::singleShot(0, this, [this] {
            views_.modified->refresh();
            setWindowAvailable(views_.window->isVisible() && !views_.window->isMinimized());
            bindMonitorProfile();
        });
    }
    if (watched == views_.modified &&
        (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange ||
         event->type() == QEvent::Polish)) {
        QTimer::singleShot(0, this,
                           [this] { views_.canvas->set_indicator_font(views_.modified->font()); });
    }
    if (watched == views_.canvas &&
        (event->type() == QEvent::Resize || event->type() == QEvent::DevicePixelRatioChange)) {
        if (selectedEntryId_ != 0) {
            refreshSelectedPreview();
        }
        schedule();
    }
    return false;
}

PreviewCatalogMode PreviewController::catalogMode() const {
    return context_.catalog_mode;
}

bool PreviewController::catalogWideProtection() const {
    return catalogMode() != PreviewCatalogMode::global_search &&
           catalogMode() != PreviewCatalogMode::recursive;
}

void PreviewController::notifyStatus() {
    if (callbacks_.status_changed) {
        callbacks_.status_changed();
    }
}

void PreviewController::publishRuntimeState() {
    const auto value =
        previewRuntimeState_ == PreviewRuntimeState::offline   ? QStringLiteral("offline")
        : previewRuntimeState_ == PreviewRuntimeState::blocked ? QStringLiteral("blocked")
                                                               : QStringLiteral("online");
    setProperty("previewRuntimeState", value);
    if (views_.window != nullptr) {
        views_.window->setProperty("previewRuntimeState", value);
    }
}

void PreviewController::updatePreviewContext(PreviewContext context) {
    context_ = context;
}

void PreviewController::schedule(const int delay_ms) {
    if (!suspended_) {
        if (delay_ms < 0) {
            previewTimer_->start();
        } else {
            previewTimer_->start(delay_ms);
        }
    }
}

void PreviewController::scheduleIfIdle() {
    if (!previewTimer_->isActive()) {
        schedule();
    }
}

void PreviewController::suspendDispatch() {
    suspended_ = true;
    previewTimer_->stop();
    thumbnailSettleTimer_->stop();
    nestedTimer_->stop();
    folderMosaicController_.cancel_nested();
}

void PreviewController::refreshSelectedMetadata() {
    const auto *entry = views_.model->entry_at(views_.catalog->currentIndex());
    views_.modified->set_modified_time(entry != nullptr && entry->kind == core::EntryKind::file
                                           ? std::optional{entry->modified_unix_ns}
                                           : std::nullopt);
}

void PreviewController::refreshSelectedPreview() {
    update_selected_preview(views_.catalog->currentIndex());
}

void PreviewController::clearSelection() {
    selectedEntryChanged({});
}

void PreviewController::prepareCatalogNavigation() {
    const auto was_protected = previewRuntimeState_ != PreviewRuntimeState::online;
    restrictOfflineFallback_ = restrictOfflineFallback_ || was_protected;
    if (was_protected) {
        strictRevalidatedPreviews_.clear();
    }
    leaveProtectedState();
}

void PreviewController::catalogOpened() {
    prepareCatalogNavigation();
    startGeneration();
    clearSelection();
}

void PreviewController::catalogRefreshed() {
    prepareCatalogNavigation();
    startGeneration(false);
    views_.model->mark_previews_verification_pending();
    if (views_.catalog->currentIndex().isValid()) {
        refreshSelectedPreview();
    }
}

void PreviewController::catalogProgress(const catalog::CatalogSessionUpdate &update,
                                        const catalog::CatalogSessionState previous_state,
                                        const bool automatic, const bool model_changed) {
    if (model_changed) {
        const auto current = views_.catalog->currentIndex();
        const auto *entry = views_.model->entry_at(current);
        views_.modified->set_modified_time(entry != nullptr && entry->kind == core::EntryKind::file
                                               ? std::optional{entry->modified_unix_ns}
                                               : std::nullopt);
        if (automatic && (entry == nullptr || entry->id != selectedCatalogEntryId_ ||
                          (selectedPreview_ && !same_source(*selectedPreview_, *entry)) ||
                          (!selectedAnimationKey_.isEmpty() &&
                           selectedAnimationKey_ != animation_source_key(*entry)))) {
            selectedEntryChanged(current);
        } else if (automatic && entry && entry->kind == core::EntryKind::directory) {
            showFolder(current);
        }
        if (update.state == catalog::CatalogSessionState::ready) {
            schedule();
        }
        if (catalogMode() == PreviewCatalogMode::recursive) {
            scheduleIfIdle();
        }
    }
    using State = catalog::CatalogSessionState;
    if (update.state == State::network_disconnected || update.state == State::timed_out ||
        update.state == State::waiting_retry) {
        const auto entered_offline = previous_state != State::network_disconnected &&
                                     previous_state != State::timed_out &&
                                     previous_state != State::waiting_retry;
        if (entered_offline || previewRuntimeState_ != PreviewRuntimeState::offline) {
            enterOfflineState(false);
        }
    } else if (update.state == State::ready &&
               (previewRevalidationPending_ ||
                previewRuntimeState_ == PreviewRuntimeState::blocked)) {
        previewRevalidationPending_ = false;
        leaveProtectedState();
        startGeneration(false);
        views_.model->mark_previews_verification_pending();
        if (views_.catalog->currentIndex().isValid()) {
            refreshSelectedPreview();
        }
        schedule();
    } else if (update.state == State::ready) {
        previewRuntimeState_ = PreviewRuntimeState::online;
        folderMosaicController_.set_offline(false);
        folderMosaicController_.set_allow_offline_fallback(!restrictOfflineFallback_);
    } else if (update.state == State::authentication_required ||
               update.state == State::permission_denied || update.state == State::unavailable) {
        enterBlockedState();
    }
}

PreviewRuntimeState PreviewController::runtimeState() const noexcept {
    return previewRuntimeState_;
}

PreviewCatalogState PreviewController::takeCatalogState() {
    return {.offline_previews = std::exchange(offlineEligiblePreviews_, {}),
            .revalidated_previews = std::exchange(strictRevalidatedPreviews_, {}),
            .runtime = previewRuntimeState_,
            .restrict_offline_fallback = restrictOfflineFallback_,
            .revalidation_pending = previewRevalidationPending_};
}

void PreviewController::restoreCatalogState(PreviewCatalogState state) {
    pageColors_.clear();
    offlineEligiblePreviews_ = std::move(state.offline_previews);
    strictRevalidatedPreviews_ = std::move(state.revalidated_previews);
    previewRuntimeState_ = state.runtime;
    restrictOfflineFallback_ = state.restrict_offline_fallback;
    previewRevalidationPending_ = state.revalidation_pending;
    publishRuntimeState();
    const auto protected_preview = previewRuntimeState_ != PreviewRuntimeState::online;
    folderMosaicController_.set_offline(protected_preview);
    folderMosaicController_.set_allow_offline_fallback(!protected_preview &&
                                                       !restrictOfflineFallback_);
    selectedColorSummary_.clear();
    selectedColorDetails_.clear();
    selectedCatalogEntryId_ = 0;
    selectedEntryId_ = 0;
    views_.canvas->setPixmap({});
    views_.canvas->setText(QCoreApplication::translate("MainWindow", "Select a file"));
    notifyStatus();
}

void PreviewController::pauseReaders() {
    suspendDispatch();
    startGeneration(false);
    previewClient_.stop();
}

void PreviewController::resume(const int delay_ms) {
    suspended_ = false;
    schedule(delay_ms);
}

void PreviewController::setWindowAvailable(const bool available) {
    windowAvailable_ = available;
    if (!available) {
        nestedTimer_->stop();
        folderMosaicController_.cancel_nested();
    } else {
        scheduleIfIdle();
    }
    gifAnimationClient_.set_suspended(!available);
}

bool PreviewController::readersIdle() const noexcept {
    return folderMosaicController_.readers_idle() && previewClient_.readers_idle() &&
           gifAnimationClient_.readers_idle();
}

void PreviewController::stop() {
    previewTimer_->stop();
    thumbnailSettleTimer_->stop();
    nestedTimer_->stop();
    folderDetailTimer_->stop();
    folderMosaicController_.clear_pending();
    gifAnimationClient_.stop();
    previewClient_.stop();
}

void PreviewController::setThumbnailExtent(const int extent) {
    const auto next = static_cast<std::uint16_t>(std::clamp<int>(extent, 64, kMaxGridExtent));
    if (next == thumbnailExtent_) return;
    thumbnailExtent_ = next;
    if (suspended_ || previewRuntimeState_ == PreviewRuntimeState::blocked) return;

    // The delegate scales existing pixels immediately. Retain active readers and
    // selection, dropping only undispatched work for the previous viewport.
    const bool first_change = !thumbnailSettleTimer_->isActive();
    thumbnailSettleTimer_->start();
    previewTimer_->stop();
    nestedTimer_->stop();
    folderMosaicController_.discard_queued();
    folderMosaicController_.cancel_nested();
    if (first_change) previewClient_.retain_generation_entries(viewportGeneration_, {});
}

void PreviewController::cancelFolderPreviews() {
    nestedTimer_->stop();
    folderMosaicController_.clear_pending();
}

void PreviewController::markPreviewUnverified(const QString &path) {
    const auto normalized = QDir::cleanPath(QDir::fromNativeSeparators(path));
    for (int row = 0; row < views_.model->rowCount(); ++row) {
        const auto *entry = views_.model->entry_at(views_.model->index(row, 0));
        if (entry != nullptr && QDir::cleanPath(QDir::fromNativeSeparators(
                                    QString::fromUtf8(entry->path_utf8))) == normalized) {
            views_.model->mark_preview_verification_pending(static_cast<qulonglong>(entry->id));
            return;
        }
    }
}

void PreviewController::markAllPreviewsUnverified() {
    views_.model->mark_previews_verification_pending();
}

void PreviewController::refreshExternalComponents(std::function<void()> completion) {
    previewClient_.refresh_external_components(
        [this, completion = std::move(completion)](const bool changed) {
            if (changed && views_.model != nullptr) {
                retry_external_component_previews();
            }
            if (completion) {
                completion();
            }
        });
}

void PreviewController::setCacheMaximumBytes(const std::uint64_t bytes) {
    previewClient_.set_cache_maximum_bytes(bytes);
}

void PreviewController::cacheCleared() {
    views_.model->clear_previews();
    completedPreviewEdges_.clear();
    folderMosaicController_.invalidate_display_images();
    startGeneration(true);
}

preview::helper_protocol::RequestId
PreviewController::inspectCache(PreviewClient::CacheHandler handler) {
    return previewClient_.inspect_cache(std::move(handler));
}

preview::helper_protocol::RequestId
PreviewController::clearCache(PreviewClient::CacheHandler handler) {
    return previewClient_.clear_cache(std::move(handler));
}

void PreviewController::retranslate() {
    const auto current = views_.catalog->currentIndex();
    const auto *entry = views_.model->entry_at(current);
    if (entry == nullptr) {
        views_.canvas->setText(QCoreApplication::translate("MainWindow", "Select a file"));
    } else if (entry->kind == core::EntryKind::directory) {
        showFolder(current);
    } else {
        if (selectedPageIndex_ == 0) {
            update_selected_preview(current);
        } else {
            update_selected_color_summary(current, selectedPreview_ &&
                same_source(*selectedPreview_, *entry) && selectedPreview_->page_index == selectedPageIndex_);
            notifyStatus();
            const auto ready = !views_.canvas->pixmap().isNull();
            update_preview_support_label(ready);
            if (!ready) {
                requestSelectedPage(selectedPageIndex_);
            }
        }
    }
}

void PreviewController::bindMonitorProfile() {
    if (views_.window == nullptr) {
        return;
    }
    auto *active_screen = views_.window->windowHandle() != nullptr
                              ? views_.window->windowHandle()->screen()
                              : views_.window->screen();
    if (previewClient_.set_monitor_name(monitor_key(active_screen))) {
        monitor_profile_changed();
    }
    if (monitorProfileBound_ || views_.window->windowHandle() == nullptr) {
        return;
    }
    monitorProfileBound_ = true;
    connect(views_.window->windowHandle(), &QWindow::screenChanged, this, [this](QScreen *changed) {
        if (previewClient_.set_monitor_name(monitor_key(changed))) {
            monitor_profile_changed();
        }
    });
}

void PreviewController::monitor_profile_changed() {
    resetSelectedPreview();
    views_.model->clear_preview_images();
    completedPreviewEdges_.clear();
    folderMosaicController_.invalidate_display_images();
    if (views_.catalog != nullptr && views_.catalog->currentIndex().isValid()) {
        if (selectedPageIndex_ > 0 && selectedPageIndex_ < selectedPageCount_) {
            requestSelectedPage(selectedPageIndex_);
        } else {
            update_selected_preview(views_.catalog->currentIndex());
            ensureSelectedPreview();
        }
    }
    if (previewTimer_ != nullptr) {
        previewTimer_->start();
    }
}

void PreviewController::startGeneration(const bool clear_previews) {
    thumbnailSettleTimer_->stop();
    nestedTimer_->stop();
    resetSelectedPreview(clear_previews);
    const auto previous_preview = previewGeneration_;
    const auto previous_viewport = viewportGeneration_;
    ++previewGeneration_;
    ++viewportGeneration_;
    if (previewGeneration_ == 0) {
        previewGeneration_ = 1;
    }
    if (viewportGeneration_ == 0) {
        viewportGeneration_ = 1;
    }
    previewClient_.cancel_generation(previous_viewport);
    if (previous_preview != previous_viewport) {
        previewClient_.cancel_generation(previous_preview);
    }
    folderMosaicController_.reset(previewGeneration_);
    if (suspended_) previewClient_.cancel_suspended_readers();
    pendingPreviewEdges_.clear();
    completedPreviewEdges_.clear();
    if (clear_previews) {
        pageColors_.clear();
        strictRevalidatedPreviews_.clear();
        offlineEligiblePreviews_.clear();
        views_.model->clear_previews();
    }
}

bool PreviewController::offline_cache_only() const noexcept {
    return previewRuntimeState_ == PreviewRuntimeState::offline;
}

bool PreviewController::preview_failure_can_disconnect(const core::DirectoryEntry &entry) const {
#ifdef VOVE_UI_TEST_HOOKS
    if (views_.window->property("testRemotePreviewSource").toBool()) {
        return true;
    }
#endif
#ifdef Q_OS_WIN
    const auto path = QDir::toNativeSeparators(QString::fromUtf8(entry.path_utf8));
    if (!is_unc_path(path) && path.size() >= 3 && path.at(1) == QLatin1Char(':')) {
        const auto root = path.left(3).toStdWString();
        if (GetDriveTypeW(root.c_str()) == DRIVE_FIXED) {
            return false;
        }
    }
#else
    Q_UNUSED(entry);
#endif
    return true;
}

void PreviewController::enterOfflineState(const bool refresh_catalog) {
    if (previewRuntimeState_ == PreviewRuntimeState::offline) {
        return;
    }
    // Cancel online readers, but keep the exact local bindings of displayed tiles.
    // An online revalidation still starts with an empty completion table.
    auto displayed = std::move(completedPreviewEdges_);
    startGeneration(false);
    completedPreviewEdges_ = std::move(displayed);
    previewRuntimeState_ = PreviewRuntimeState::offline;
    restrictOfflineFallback_ = true;
    strictRevalidatedPreviews_.clear();
    publishRuntimeState();
    folderMosaicController_.set_offline(true);
    folderMosaicController_.set_allow_offline_fallback(false);
    previewRevalidationPending_ = true;
    views_.model->mark_previews_offline();
    if (views_.catalog->currentIndex().isValid()) {
        update_selected_preview(views_.catalog->currentIndex());
    }
    if (refresh_catalog && catalogWideProtection()) {
        if (callbacks_.request_source_revalidation) {
            callbacks_.request_source_revalidation();
        }
    }
    previewTimer_->start();
}

void PreviewController::enterBlockedState() {
    if (previewRuntimeState_ == PreviewRuntimeState::blocked) {
        return;
    }
    startGeneration(false);
    previewRuntimeState_ = PreviewRuntimeState::blocked;
    publishRuntimeState();
    folderMosaicController_.set_offline(true);
    folderMosaicController_.set_allow_offline_fallback(false);
    previewRevalidationPending_ = false;
    restrictOfflineFallback_ = true;
    strictRevalidatedPreviews_.clear();
    offlineEligiblePreviews_.clear();
    pageColors_.clear();
    selectedColorSummary_.clear();
    selectedColorDetails_.clear();
    views_.model->clear_previews();
    selectedPreview_.reset();
    views_.canvas->clear();
    views_.password->hide();
    update_page_navigation(0, 0);
    update_preview_support_label(false);
    notifyStatus();
}

void PreviewController::leaveProtectedState() {
    previewRuntimeState_ = PreviewRuntimeState::online;
    publishRuntimeState();
    folderMosaicController_.set_offline(false);
    folderMosaicController_.set_allow_offline_fallback(!restrictOfflineFallback_);
}

bool PreviewController::verifiedPage(const VerifiedPreviews &previews, const core::DirectoryEntry &entry,
                                     const std::uint32_t page) noexcept {
    const auto found = previews.constFind(entry.id);
    return found != previews.cend() && found->source.edge != 0 &&
           same_source(found->source, entry) && found->pages.contains(page);
}

bool PreviewController::offlineCacheAllowed(const core::DirectoryEntry &entry,
                                            const std::uint32_t page_index) const noexcept {
    return verifiedPage(offlineEligiblePreviews_, entry, page_index);
}

void PreviewController::updateVerifiedPages(const PreviewReply &reply) {
    using Status = preview::helper_protocol::ResponseStatus;
    if (revokes_preview(reply.status)) {
        for (const auto &key : pageColors_.keys())
            if (key.first == reply.entry_id) pageColors_.remove(key);
        offlineEligiblePreviews_.remove(reply.entry_id);
        strictRevalidatedPreviews_.remove(reply.entry_id);
        return;
    }
    if ((reply.status != Status::success_cached && reply.status != Status::success_decoded) ||
        reply.image.isNull()) return;

    for (auto *previews : {&offlineEligiblePreviews_, &strictRevalidatedPreviews_}) {
        auto &verified = (*previews)[reply.entry_id];
        auto &source = verified.source;
        if (source.source_size != reply.source_size || source.modified_unix_ns != reply.modified_unix_ns ||
            source.source_revision != reply.source_revision) {
            verified.pages.clear();
            source = {reply.source_size, reply.modified_unix_ns, reply.source_revision, 0};
        }
        source.edge = std::max(source.edge, reply.presentation_edge);
        verified.pages.insert(reply.page_index);
    }
}

void PreviewController::viewportChanged() {
    const auto previous = viewportGeneration_;
    ++viewportGeneration_;
    if (viewportGeneration_ == 0) {
        viewportGeneration_ = 1;
    }
    previewClient_.cancel_generation(previous);
    folderMosaicController_.clear_pending();
    pendingPreviewEdges_.clear();
    previewTimer_->start();
}

bool PreviewController::same_source(const PreviewEdgeState &state,
                                    const core::DirectoryEntry &entry) noexcept {
    return state.source_size == entry.size_bytes &&
           state.modified_unix_ns == entry.modified_unix_ns &&
           state.source_revision == QString::fromUtf8(entry.source_revision_utf8);
}

bool PreviewController::same_source(const PreviewReply &reply,
                                    const core::DirectoryEntry &entry) noexcept {
    return reply.source_size == entry.size_bytes &&
           reply.modified_unix_ns == entry.modified_unix_ns &&
           reply.source_revision == QString::fromUtf8(entry.source_revision_utf8);
}

bool PreviewController::request_preview(const QModelIndex &index, const std::uint16_t edge,
                                        const preview::ThumbnailPriority priority) {
    if (suspended_ || previewRuntimeState_ == PreviewRuntimeState::blocked) {
        return false;
    }
    const auto *entry = views_.model->entry_at(index);
    if (entry == nullptr || entry->kind != core::EntryKind::file) {
        return false;
    }
    const auto id = static_cast<qulonglong>(entry->id);
    const auto known_offline = offline_cache_only();
    if (known_offline && !offlineCacheAllowed(*entry)) {
        return false;
    }
    const auto pending = pendingPreviewEdges_.constFind(id);
    if (pending != pendingPreviewEdges_.cend() && same_source(pending->source, *entry)) {
        return false; // Finish the first read even if the grid has grown meanwhile.
    }

    qint64 refinement_key{};
    const auto completed = completedPreviewEdges_.constFind(id);
    const auto status = index.data(DirectoryListModel::PreviewStatusRole);
    const bool checking = status.toInt() == DirectoryListModel::VerificationPendingStatus;
    if (known_offline && checking) return false;
    if (status.isValid() && completed != completedPreviewEdges_.cend() &&
        same_source(completed->source, *entry) && !(checking && completed->image_key)) {
        // Only a visible, already verified first page can benefit from a local upgrade.
        // A terminal error is not grounds for retrying the source at another grid size.
        if (priority != preview::ThumbnailPriority::visible || completed->source.edge >= edge ||
            !completed->image_key || completed->digest == cache::CacheDigest{} ||
            !offlineCacheAllowed(*entry) ||
            index.data(DirectoryListModel::ThumbnailRole).value<QImage>().cacheKey() !=
                completed->image_key) {
            return false;
        }
        refinement_key = completed->image_key;
    }
    const auto path = QString::fromUtf8(entry->path_utf8);
    const auto password = documentPasswords_.value(path);
    const auto cache_only = known_offline || refinement_key != 0;
    const auto request_id = previewClient_.request_preview(
        id, viewportGeneration_, path, entry->size_bytes, entry->modified_unix_ns,
        QString::fromUtf8(entry->source_revision_utf8), edge, priority, {}, 0, password, cache_only,
        !cache_only &&
            (!restrictOfflineFallback_ || verifiedPage(strictRevalidatedPreviews_, *entry, 0)));
    if (request_id != 0) {
        pendingPreviewEdges_.insert(
            id, {.source = {entry->size_bytes, entry->modified_unix_ns,
                            QString::fromUtf8(entry->source_revision_utf8), edge},
                 .request_id = request_id,
                 .refinement_key = refinement_key});
        return true;
    }
    return false;
}

void PreviewController::dispatchVisiblePreviews(const bool allow_nested) {
    if (suspended_ || thumbnailSettleTimer_->isActive() ||
        previewRuntimeState_ == PreviewRuntimeState::blocked) {
        return;
    }
    // Streamed batches show a transient viewport before Back/Up restores its saved anchor.
    if ((context_.catalog_mode != PreviewCatalogMode::recursive) &&
        context_.navigation_restore_pending && views_.model->loading()) {
        return;
    }
    ensureSelectedPreview();
    if (views_.model->rowCount() == 0 || !views_.catalog->isVisible()) {
        return;
    }
    const auto viewport = views_.catalog->viewport()->rect().adjusted(-32, -32, 32, 32);
    // Locate the first visible row even when the top-left point falls in tile spacing.
    int first{};
    int end = views_.model->rowCount();
    while (first < end) {
        const int middle = first + (end - first) / 2;
        if (views_.catalog->visualRect(views_.model->index(middle, 0)).bottom() < viewport.top()) {
            first = middle + 1;
        } else {
            end = middle;
        }
    }
    const auto last = std::min(views_.model->rowCount() - 1, first + 127);
    std::size_t requested{};
    QList<QModelIndex> visible_folders;
    QList<QModelIndex> visible_files;
    int first_visible{-1};
    int last_visible{-1};
    for (auto row = first; row <= last; ++row) {
        const auto index = views_.model->index(row, 0);
        if (!views_.catalog->visualRect(index).intersects(viewport)) {
            continue;
        }
        first_visible = first_visible < 0 ? row : first_visible;
        last_visible = row;
        const auto *entry = views_.model->entry_at(index);
        if (entry == nullptr) {
            continue;
        }
        if (entry->kind == core::EntryKind::directory) {
            visible_folders.push_back(index);
            continue;
        }
        visible_files.push_back(index);
    }
    const auto edge = static_cast<std::uint16_t>(thumbnailExtent_);
    QSet<qulonglong> retained_entries;
    if (first_visible >= 0) {
        for (int row = std::max(0, first_visible - 24);
             row <= std::min(views_.model->rowCount() - 1, last_visible + 48); ++row) {
            if (const auto *entry = views_.model->entry_at(views_.model->index(row, 0))) {
                retained_entries.insert(static_cast<qulonglong>(entry->id));
            }
        }
    }
    previewClient_.retain_generation_entries(viewportGeneration_, retained_entries);
    for (const auto &index : visible_files) {
        if (requested >= 96) {
            break;
        }
        if (request_preview(index, edge, preview::ThumbnailPriority::visible)) {
            ++requested;
        }
    }
    if (offline_cache_only()) {
        folderMosaicController_.clear_pending();
    } else {
        folderMosaicController_.discard_queued();
        for (const auto &index : visible_folders) {
            const auto *entry = views_.model->entry_at(index);
            if (entry != nullptr) {
                const bool checking = index.data(DirectoryListModel::PreviewStatusRole).toInt() ==
                                      DirectoryListModel::VerificationPendingStatus;
                folderMosaicController_.enqueue(
                    static_cast<qulonglong>(entry->id), QString::fromUtf8(entry->path_utf8),
                    entry->size_bytes, entry->modified_unix_ns,
                    QString::fromUtf8(entry->source_revision_utf8), edge, checking);
            }
        }
    }
    // Speculative files must not age ahead of the visible folder mosaics in the shared queue.
    if (views_.model->loading() || !folderMosaicController_.idle()) {
        nestedTimer_->stop();
        return;
    }
    // Recheck the live viewport after the quiet interval. No background queue of
    // descendant requests survives a scroll, selection or catalog replacement.
    if (windowAvailable_ && !offline_cache_only()) {
        for (const auto &index : visible_folders) {
            const auto *entry = views_.model->entry_at(index);
            if (!entry || !folderMosaicController_.needs_nested(entry->id)) continue;
            if (allow_nested && pendingPreviewEdges_.isEmpty() && !selectedPreviewRequest_) {
                folderMosaicController_.start_nested(entry->id, QString::fromUtf8(entry->path_utf8));
            } else if (!nestedTimer_->isActive()) {
                nestedTimer_->start();
            }
            return;
        }
    }
    const auto request_background_row =
        [this, edge, &requested](const int row, const preview::ThumbnailPriority priority,
                                 const std::size_t limit) {
            if (row < 0 || row >= views_.model->rowCount() || requested >= limit) {
                return;
            }
            if (request_preview(views_.model->index(row, 0), edge, priority)) {
                ++requested;
            }
        };
    if (first_visible >= 0 && last_visible >= first_visible) {
        const auto visible_requested = requested;
        for (int distance = 1; distance <= 24 && requested < visible_requested + 32; ++distance) {
            request_background_row(first_visible - distance, preview::ThumbnailPriority::nearby,
                                   visible_requested + 32);
            request_background_row(last_visible + distance, preview::ThumbnailPriority::nearby,
                                   visible_requested + 32);
        }
        const auto nearby_requested = requested;
        for (int distance = 25; distance <= 48 && requested < nearby_requested + 16; ++distance) {
            request_background_row(last_visible + distance, preview::ThumbnailPriority::rest,
                                   nearby_requested + 16);
        }
    }
}

void PreviewController::publish_thumbnail(PreviewReply &reply) {
    // presentation_edge is the size requested from the helper, not the canonical
    // cache tier. A smaller source already supplied all of its pixels.
    const auto full_size =
        std::max(reply.image.width(), reply.image.height()) < reply.presentation_edge;
    completedPreviewEdges_.insert(
        reply.entry_id, {.source = {reply.source_size, reply.modified_unix_ns, reply.source_revision,
                                    reply.presentation_edge},
                         .image_key = reply.image.cacheKey(),
                         .digest = full_size ? cache::CacheDigest{} : reply.cache_key_digest});
    views_.model->set_preview(
        reply.entry_id, reply.source_size, reply.modified_unix_ns, reply.source_revision,
        std::move(reply.image), static_cast<int>(reply.status), reply.presentation_edge,
        reply.page_count, std::move(reply.source_color_model),
        std::move(reply.source_color_profile), std::move(reply.source_profile_fingerprint),
        static_cast<int>(reply.provenance), reply.startup_diagnostic);
}

void PreviewController::handle_preview_reply(PreviewReply reply) {
    if (reply.generation != viewportGeneration_) {
        return;
    }
    qint64 refinement_key{};
    if (reply.request_id != 0) {
        const auto pending = pendingPreviewEdges_.constFind(reply.entry_id);
        if (pending == pendingPreviewEdges_.cend() || pending->request_id != reply.request_id) return;
        refinement_key = pending->refinement_key;
        pendingPreviewEdges_.remove(reply.entry_id);
    }

    const auto *entry = views_.model->entry_for_id(reply.entry_id);
    if (entry == nullptr) {
        return;
    }
    if (entry->kind != core::EntryKind::file || reply.page_index != 0 || !same_source(reply, *entry)) {
        scheduleIfIdle();
        return;
    }
    using Status = preview::helper_protocol::ResponseStatus;
    if (reply.status == Status::queue_busy || reply.status == Status::cancelled) {
        scheduleIfIdle();
        return;
    }
    if (refinement_key && !revokes_preview(reply.status)) {
        // A cache-only hit is not a fresh source check, nor is a miss a disconnect.
        // A locator may now address another artifact even for the same catalog row.
        scheduleIfIdle();
        auto completed = completedPreviewEdges_.find(reply.entry_id);
        const auto index = views_.model->index(views_.model->row_for_id(reply.entry_id), 0);
        const auto status = index.data(DirectoryListModel::PreviewStatusRole);
        if (suspended_ || completed == completedPreviewEdges_.end() ||
            completed->image_key != refinement_key || !same_source(completed->source, *entry) ||
            !offlineCacheAllowed(*entry) || !status.isValid() ||
            (status.toInt() != static_cast<int>(Status::success_cached) &&
             status.toInt() != static_cast<int>(Status::success_decoded) &&
             status.toInt() != static_cast<int>(Status::success_offline_cached)) ||
            index.data(DirectoryListModel::ThumbnailRole).value<QImage>().cacheKey() != refinement_key) {
            return;
        }
        if (reply.status != Status::success_offline_cached || reply.image.isNull() ||
            completed->digest == cache::CacheDigest{} ||
            reply.cache_key_digest != completed->digest) {
            completed->digest = {}; // Don't spin on a miss or reopen the original.
            return;
        }
        reply.status = static_cast<Status>(status.toInt());
        publish_thumbnail(reply);
        return;
    }
    updateVerifiedPages(reply);
    if (reply.entry_id == selectedEntryId_ && revokes_preview(reply.status)) {
        resetSelectedPreview();
        selectedColorSummary_.clear();
        selectedColorDetails_.clear();
        notifyStatus();
    }
    if (!reply.image.isNull()) replace_pending(*views_.model, reply.entry_id);
    publish_thumbnail(reply);

    if (reply.status == Status::disconnected || reply.status == Status::timed_out ||
        reply.status == Status::source_unavailable ||
        reply.status == Status::success_offline_cached) {
        if (!offline_cache_only() && catalogWideProtection() &&
            preview_failure_can_disconnect(*entry)) {
            enterOfflineState();
            return;
        }
    }
    if (reply.status == Status::permission_denied ||
        reply.status == Status::authentication_failed) {
        if (catalogWideProtection()) {
            enterBlockedState();
            return;
        }
    }
    if (selectedPageIndex_ == 0 &&
        views_.catalog->currentIndex().data(DirectoryListModel::EntryIdRole).toULongLong() ==
            reply.entry_id) {
        update_selected_preview(views_.catalog->currentIndex());
    }
    previewTimer_->start();
}

void PreviewController::handle_folder_mosaic(FolderMosaicReply reply) {
    if (reply.app_generation != previewGeneration_) {
        return;
    }
    scheduleIfIdle();
    if (reply.refinement_key) {
        const auto index = views_.model->index(views_.model->row_for_id(reply.folder_id), 0);
        if (suspended_ || previewRuntimeState_ != PreviewRuntimeState::online || reply.image.isNull() ||
            index.data(DirectoryListModel::PreviewStatusRole).toInt() !=
                static_cast<int>(preview::helper_protocol::ResponseStatus::success_decoded) ||
            index.data(DirectoryListModel::ThumbnailRole).value<QImage>().cacheKey() !=
                reply.refinement_key) return;
    }
    const auto status = reply.status;
    if (!reply.refinement_key && !reply.image.isNull()) {
        const auto *entry = views_.model->entry_for_id(reply.folder_id);
        if (!entry || entry->kind != core::EntryKind::directory ||
            !same_source(PreviewEdgeState{reply.source_size, reply.modified_unix_ns,
                                          reply.source_revision, reply.presentation_edge}, *entry)) return;
        replace_pending(*views_.model, reply.folder_id);
    }
    views_.model->set_preview(reply.folder_id, {.source_size = reply.source_size,
                                               .modified_unix_ns = reply.modified_unix_ns,
                                               .source_revision = std::move(reply.source_revision),
                                               .image = std::move(reply.image),
                                               .status = static_cast<int>(status),
                                               .presentation_edge = reply.presentation_edge,
                                               .has_subfolders = reply.has_subfolders});
    if (status == preview::helper_protocol::ResponseStatus::disconnected ||
        status == preview::helper_protocol::ResponseStatus::timed_out ||
        status == preview::helper_protocol::ResponseStatus::source_unavailable ||
        status == preview::helper_protocol::ResponseStatus::success_offline_cached) {
        const auto *entry = views_.model->entry_for_id(reply.folder_id);
        if (!reply.nested && catalogWideProtection() && entry != nullptr && preview_failure_can_disconnect(*entry)) {
            enterOfflineState();
        }
    } else if (status == preview::helper_protocol::ResponseStatus::authentication_failed) {
        // A denied child folder does not revoke access to its parent or siblings.
        // Its own pixels were invalidated by set_preview above; only authentication
        // failure retains the catalog-wide protection policy.
        if (catalogWideProtection()) {
            enterBlockedState();
        }
    }
}

std::optional<std::uint64_t> PreviewController::selectedFileSize() const {
    if (selectedEntryId_ == 0) return std::nullopt;
    const auto *entry = views_.model->entry_for_id(selectedEntryId_);
    if (!entry || entry->kind != core::EntryKind::file) return std::nullopt;
    return entry->size_bytes;
}

void PreviewController::selectedEntryChanged(const QModelIndex &index) {
    views_.page_indicator->cancel_edit();
    resetSelectedPreview();
    const auto *entry = views_.model->entry_at(index);
    selectedCatalogEntryId_ = entry != nullptr ? static_cast<qulonglong>(entry->id) : 0;
    selectedColorDetails_.clear();
    views_.modified->set_modified_time(entry != nullptr && entry->kind == core::EntryKind::file
                                           ? std::optional{entry->modified_unix_ns}
                                           : std::nullopt);
    if (entry == nullptr) {
        selectedEntryId_ = 0;
        update_page_navigation(0, 0);
        selectedColorSummary_.clear();
        views_.canvas->setText(QCoreApplication::translate("MainWindow", "Select a file"));
        views_.name->clear();
        views_.name->setToolTip({});
        views_.format->clear();
        views_.format->hide();
        update_preview_support_label(false);
        views_.password->hide();
        notifyStatus();
        return;
    }

    const auto file_name = QString::fromUtf8(entry->name_utf8);
    const QFileInfo file_info(file_name);
    const auto base_name = file_info.completeBaseName();
    // An unusually long suffix belongs in the wrapped literal name, not an unbounded format badge.
    const auto suffix = entry->kind != core::EntryKind::directory && !base_name.isEmpty() &&
                                file_info.suffix().size() <= 16
                            ? file_info.suffix().toUpper()
                            : QString{};
    views_.name->set_full_text(suffix.isEmpty() ? file_name : base_name);
    views_.name->setToolTip(QString::fromUtf8(entry->path_utf8));
    if (entry->kind == core::EntryKind::directory) {
        selectedEntryId_ = 0;
        update_page_navigation(0, 0);
        showFolder(index);
        views_.format->clear();
        views_.format->hide();
        selectedColorSummary_.clear();
        views_.password->hide();
    } else {
        selectedEntryId_ = static_cast<qulonglong>(entry->id);
        selectedPageIndex_ = 0;
        selectedPageCount_ = 0;
        views_.format->setText(suffix);
        views_.format->setVisible(!suffix.isEmpty());
        views_.format->setStyleSheet(
            QStringLiteral("font-weight: 700; color: %1;")
                .arg(format_color(suffix, views_.format->palette().window().color()).name()));
        update_preview_support_label(false);
        update_selected_preview(index);
        ensureSelectedPreview();
    }
    notifyStatus();
}

void PreviewController::setFolderPlaceholder(const QImage &image) {
    folderPlaceholder_ = image;
    if (selectedCatalogEntryId_ && !selectedEntryId_) {
        showFolder(views_.catalog->currentIndex());
    }
}

void PreviewController::showFolder(const QModelIndex &index) {
    const auto *entry = views_.model->entry_at(index);
    if (!entry || entry->kind != core::EntryKind::directory || entry->id != selectedCatalogEntryId_ ||
        previewRuntimeState_ == PreviewRuntimeState::blocked) return;

    // Read only what the model accepted for this folder revision, never a raw worker reply.
    const auto image = index.data(DirectoryListModel::ThumbnailRole).value<QImage>();
    const auto status = index.data(DirectoryListModel::PreviewStatusRole);
    using Status = preview::helper_protocol::ResponseStatus;
    const auto verified = status.isValid() && status.toInt() == static_cast<int>(Status::success_decoded);
    const auto pane_key = folderMosaicController_.pane_key(image);
    update_preview_support_label(!image.isNull());
    if (selectedMosaicKey_ && selectedMosaicKey_ == pane_key && verified) return;
    if (selectedMosaicKey_) resetSelectedPreview();
    if (!image.isNull()) {
        views_.canvas->set_mosaic(folderMosaicController_.pane_image(image), pane_key);
        if (verified) {
            selectedMosaicKey_ = pane_key;
            folderDetailTimer_->start();
        }
    } else if (!status.isValid() || status.toInt() == DirectoryListModel::VerificationPendingStatus) {
        views_.canvas->clear();
    } else if (verified || status.toInt() == static_cast<int>(Status::success_cached)) {
        views_.canvas->set_preview(folderPlaceholder_);
    } else {
        views_.canvas->setText(selected_preview_status_text(static_cast<Status>(status.toInt())));
    }
}

void PreviewController::refineFolder() {
    if (!selectedMosaicKey_ || suspended_ || !windowAvailable_ ||
        previewRuntimeState_ != PreviewRuntimeState::online) return;
    const auto generation = selectedPreviewGeneration_;
    const auto key = selectedMosaicKey_;
    const auto mosaic =
        views_.catalog->currentIndex().data(DirectoryListModel::ThumbnailRole).value<QImage>();
    if (folderMosaicController_.pane_key(mosaic) != key) return;
    folderMosaicController_.refine_from_cache(
        mosaic.cacheKey(), generation, [this, key, generation](QImage image) {
            if (generation != selectedPreviewGeneration_ || key != selectedMosaicKey_ || suspended_ ||
                previewRuntimeState_ != PreviewRuntimeState::online || image.isNull()) return;
            const auto current =
                views_.catalog->currentIndex().data(DirectoryListModel::ThumbnailRole).value<QImage>();
            if (folderMosaicController_.pane_key(current) == key) {
                views_.canvas->set_mosaic(image, key);
            }
        });
}

void PreviewController::update_selected_preview(const QModelIndex &index) {
    views_.canvas->setToolTip({});
    const auto *entry = views_.model->entry_at(index);
    if (entry && entry->kind == core::EntryKind::directory) {
        showFolder(index);
        return;
    }
    if (entry == nullptr || entry->id != selectedEntryId_) {
        return;
    }
    const auto current = selectedPreview_ && same_source(*selectedPreview_, *entry) &&
                         selectedPreview_->page_index == selectedPageIndex_;
    update_selected_color_summary(index, current);
    if (selectedAnimationKey_ == animation_source_key(*entry) &&
        !selectedAnimationImage_.isNull()) {
        views_.canvas->set_animation_frame(selectedAnimationImage_, selectedAnimationKey_);
        update_page_navigation(0, 1);
        if (selectedColorSummary_.isEmpty()) selectedColorSummary_ = QStringLiteral("RGB");
        notifyStatus();
        return;
    }
    const auto image = current ? selectedPreview_->image : QImage{};
    views_.canvas->setProperty("previewSourceSize", image.size());
    views_.canvas->setProperty("previewRequestedEdge",
                               current ? selectedPreview_->presentation_edge : 0);
    if (!image.isNull()) {
        const auto key = QString::fromUtf8(entry->path_utf8) + QChar::Null +
                         QString::fromUtf8(entry->source_revision_utf8) + QChar::Null +
                         QString::number(entry->size_bytes) + QLatin1Char(':') +
                         QString::number(entry->modified_unix_ns) + QLatin1Char(':') +
                         QString::number(selectedPageIndex_);
        views_.canvas->set_preview(image, key);
        views_.password->hide();
        update_preview_support_label(true);
    } else {
        const auto status = current ? QVariant(static_cast<int>(selectedPreview_->status))
                                    : index.data(DirectoryListModel::PreviewStatusRole);
        using Status = preview::helper_protocol::ResponseStatus;
        if (selectedPreviewExtended_) {
            views_.canvas->setText(QCoreApplication::translate("MainWindow", "Force preview…"));
            views_.password->hide();
        } else if (!status.isValid() ||
                   status.toInt() == static_cast<int>(Status::success_cached) ||
                   status.toInt() == static_cast<int>(Status::success_decoded) ||
                   status.toInt() == static_cast<int>(Status::success_offline_cached)) {
            views_.canvas->setText(QCoreApplication::translate("MainWindow", "Preparing preview…"));
            views_.password->hide();
        } else {
            const auto response_status =
                static_cast<preview::helper_protocol::ResponseStatus>(status.toInt());
            views_.canvas->setText(selected_preview_status_text(response_status));
            if (response_status == Status::worker_start_failed) {
                views_.canvas->setToolTip(
                    current ? worker_startup_tooltip(selectedPreview_->startup_diagnostic)
                            : index.data(DirectoryListModel::StartupDiagnosticRole).toString());
            }
            update_document_password_action(response_status);
        }
        update_preview_support_label(false);
    }
    const auto page_count =
        current && selectedPreview_->page_count != 0 ? selectedPreview_->page_count
        : selectedPageCount_ != 0                    ? selectedPageCount_
                                  : index.data(DirectoryListModel::PageCountRole).toUInt();
    update_page_navigation(selectedPageIndex_, page_count);
    notifyStatus();
}

void PreviewController::update_selected_color_summary(const QModelIndex &index, bool current) {
    selectedColorSummary_.clear();
    selectedColorDetails_.clear();
    colorResolved_ = false;
    using Status = preview::helper_protocol::ResponseStatus;
    const auto *entry = views_.model->entry_at(index);
    if (!entry || previewRuntimeState_ == PreviewRuntimeState::blocked) return;
    const auto key = qMakePair(selectedEntryId_, selectedPageIndex_);
    const auto *known = pageColors_.object(key);
    if (known && (!same_source(known->source, *entry) ||
                  known->path != QString::fromUtf8(entry->path_utf8) ||
                  !offlineCacheAllowed(*entry, selectedPageIndex_))) {
        pageColors_.remove(key);
        known = nullptr;
    }
    const auto show_known = [&] {
        selectedColorSummary_ = color_summary(known->model, preview_profiles(known->payload), known->provenance,
                                               selectedColorDetails_);
        colorResolved_ = true;
    };
    // A larger render can exceed its budget even when the tile proved the source ICC.
    // Never use page zero for another page, or reuse evidence after source revocation.
    if (current &&
        (selectedPreview_->status == Status::processing_timed_out ||
         selectedPreview_->status == Status::memory_limit ||
         selectedPreview_->status == Status::too_large)) {
        if (verifiedPage(strictRevalidatedPreviews_, *entry, selectedPageIndex_)) {
            if (known) return show_known();
            if (selectedPageIndex_ == 0) current = false;
        }
    }
    if (!current && selectedPageIndex_ != 0) {
        if (known) show_known();
        return;
    }
    const auto status = current ? QVariant(static_cast<int>(selectedPreview_->status))
                                : index.data(DirectoryListModel::PreviewStatusRole);
    const auto result = static_cast<Status>(status.toInt());
    if (status.isValid() && result == Status::color_profile_required) {
        if (known) return show_known();
        colorResolved_ = true;
        selectedColorSummary_ = preview_status_text(result);
        return;
    }
    if (!status.isValid() ||
        (result != Status::success_cached && result != Status::success_offline_cached &&
         result != Status::success_decoded)) {
        if (!status.isValid() && known) show_known();
        return;
    }
    const auto model = current ? selectedPreview_->source_color_model
                               : index.data(DirectoryListModel::SourceColorModelRole).toString();
    const auto profile = current
                             ? selectedPreview_->source_color_profile
                             : index.data(DirectoryListModel::SourceColorProfileRole).toString();
    const auto provenance = current ? selectedPreview_->provenance
        : static_cast<preview::helper_protocol::PreviewProvenance>(
              index.data(DirectoryListModel::PreviewProvenanceRole).toInt());
    const auto report = preview_profiles(profile);
    const bool confirmed = report.source != color::SourceProfile::unavailable;
    if (!confirmed && known) return show_known();
    // An empty catalog payload means deferred work, not a negative ICC result.
    if (profile.isEmpty()) {
        selectedColorSummary_ = localized_color_model(model);
        return;
    }
    colorResolved_ = true;
    if (confirmed && (!known || known->payload != profile || known->model != model) &&
        result != Status::success_offline_cached &&
        verifiedPage(strictRevalidatedPreviews_, *entry, selectedPageIndex_) &&
        !documentPasswords_.contains(QString::fromUtf8(entry->path_utf8))) {
        pageColors_.insert(key, new PageColor{
            QString::fromUtf8(entry->path_utf8),
            {entry->size_bytes, entry->modified_unix_ns, QString::fromUtf8(entry->source_revision_utf8), 0},
            model, profile, provenance});
    }
    selectedColorSummary_ = color_summary(model, report, provenance, selectedColorDetails_);
}

void PreviewController::update_preview_support_label(const bool preview_ready) {
    const auto row = views_.model->row_for_id(selectedCatalogEntryId_);
    const auto embedded =
        selectedPreview_
            ? selectedPreview_->provenance ==
                  preview::helper_protocol::PreviewProvenance::embedded_preview
            : row >= 0 && views_.model->index(row, 0)
                                  .data(DirectoryListModel::PreviewProvenanceRole)
                                  .toInt() ==
                              static_cast<int>(
                                  preview::helper_protocol::PreviewProvenance::embedded_preview);
    const auto offline =
        offline_cache_only() ||
        (selectedPreview_
             ? selectedPreview_->status ==
                   preview::helper_protocol::ResponseStatus::success_offline_cached
             : row >= 0 &&
                   views_.model->index(row, 0)
                           .data(DirectoryListModel::PreviewStatusRole)
                           .toInt() ==
                       static_cast<int>(
                           preview::helper_protocol::ResponseStatus::success_offline_cached));
    const auto checking =
        !selectedPreview_ && row >= 0 &&
        views_.model->index(row, 0).data(DirectoryListModel::PreviewStatusRole).toInt() ==
            DirectoryListModel::VerificationPendingStatus;
    const auto profile = selectedPreview_ ? selectedPreview_->source_color_profile
                                          : views_.model->index(row, 0)
                                                .data(DirectoryListModel::SourceColorProfileRole)
                                                .toString();
    const auto approximate = preview_profiles(profile).source ==
                             color::SourceProfile::approximate;
    views_.support->setVisible(preview_ready && (checking || offline || embedded || approximate));
    views_.support->setText(
        preview_ready && checking   ? QCoreApplication::translate("MainWindow", "Checking…")
        : preview_ready && offline  ? QCoreApplication::translate("MainWindow", "Cache · offline")
        : preview_ready && embedded ? QCoreApplication::translate("MainWindow", "Embedded preview")
                                    : QString{});
    if (preview_ready && approximate) {
        const auto warning =
            QCoreApplication::translate("MainWindow", "CMYK without profile · approximate colors");
        views_.support->setText(views_.support->text().isEmpty()
                                    ? warning
                                    : views_.support->text() + QStringLiteral(" · ") + warning);
    }
    if (selectedAnimationFailed_) {
        views_.support->setText(QCoreApplication::translate("MainWindow", "Animation unavailable"));
        views_.support->show();
    }
}

QString PreviewController::animation_source_key(const core::DirectoryEntry &entry) {
    return QString::fromUtf8(entry.path_utf8) + QChar::Null +
           QString::fromUtf8(entry.source_revision_utf8) + QChar::Null +
           QString::number(entry.size_bytes) + QLatin1Char(':') +
           QString::number(entry.modified_unix_ns);
}

void PreviewController::stopSelectedAnimation() {
    selectedAnimationKey_.clear();
    selectedAnimationImage_ = {};
    selectedAnimationFailed_ = false;
    selectedAnimationAnimated_ = false;
    gifAnimationClient_.stop();
    if (views_.canvas != nullptr)
        views_.canvas->set_animation_state(ZoomPreview::AnimationState::hidden);
}

void PreviewController::resetSelectedPreview(const bool clear_image) {
    const bool waiting = pendingColorRequest() != 0;
    folderDetailTimer_->stop();
    stopSelectedAnimation();
    selectedPreviewExtended_ = false;
    if (views_.cancel_attempt != nullptr) {
        views_.cancel_attempt->setEnabled(false);
    }
    if (selectedMosaicKey_) {
        previewClient_.discard_cache_lookups(selectedPreviewGeneration_);
        selectedMosaicKey_ = 0;
    } else {
        previewClient_.cancel_generation(selectedPreviewGeneration_);
    }
    constexpr auto generation_bit = 1ULL << 62U;
    selectedPreviewGeneration_ =
        generation_bit | ((selectedPreviewGeneration_ + 1U) & (generation_bit - 1U));
    selectedPreviewRequest_ = 0;
    selectedPreviewPendingEdge_ = 0;
    if (waiting) notifyStatus();
    if (clear_image) {
        selectedPreview_.reset();
        if (views_.canvas != nullptr) {
            views_.canvas->clear();
            views_.canvas->setToolTip({});
            views_.canvas->setProperty("previewSourceSize", QSize{});
            views_.canvas->setProperty("previewRequestedEdge", 0);
        }
    }
}

std::uint16_t PreviewController::selected_preview_edge() const {
    const auto size = views_.canvas->contentsRect().size();
    const auto physical_edge =
        std::ceil(std::max(size.width(), size.height()) * views_.canvas->devicePixelRatioF());
    return static_cast<std::uint16_t>(
        std::clamp(physical_edge, 512.0,
                   static_cast<double>(preview::helper_protocol::kMaximumCanonicalEdge)));
}

bool PreviewController::canForcePreview(const core::DirectoryEntry &entry) const {
    if (suspended_ || entry.kind != core::EntryKind::file || selectedPreviewExtended_ ||
        previewRuntimeState_ != PreviewRuntimeState::online) {
        return false;
    }
    const auto retryable = [](const int status) {
        using Status = preview::helper_protocol::ResponseStatus;
        return status == static_cast<int>(Status::memory_limit) ||
               status == static_cast<int>(Status::worker_start_failed) ||
               status == static_cast<int>(Status::timed_out) ||
               status == static_cast<int>(Status::processing_timed_out);
    };
    if (selectedPreview_ && selectedPreview_->entry_id == entry.id &&
        same_source(*selectedPreview_, entry) &&
        selectedPreview_->page_index == selectedPageIndex_) {
        if (retryable(static_cast<int>(selectedPreview_->status)) ||
            selectedPreview_->status == preview::helper_protocol::ResponseStatus::cancelled) {
            return true;
        }
        if (selectedPageIndex_ != 0 || selectedPreview_->image.isNull()) {
            return false;
        }
    }
    const auto row = views_.model->row_for_id(static_cast<qulonglong>(entry.id));
    const auto status = views_.model->index(row, 0).data(DirectoryListModel::PreviewStatusRole);
    return status.isValid() && retryable(status.toInt());
}

void PreviewController::forcePreview(const qulonglong entry_id) {
    const auto *entry = views_.model->entry_for_id(entry_id);
    if (entry == nullptr || !canForcePreview(*entry)) {
        return;
    }
    if (selectedEntryId_ != entry_id) {
        const auto index = views_.model->index(views_.model->row_for_id(entry_id), 0);
        views_.catalog->selectionModel()->setCurrentIndex(index,
                                                          QItemSelectionModel::ClearAndSelect);
    }
    resetSelectedPreview();
    views_.password->hide();
    views_.canvas->setText(QCoreApplication::translate("MainWindow", "Force preview…"));
    ensureSelectedPreview(true);
}

void PreviewController::cancelForcedPreview() {
    if (!selectedPreviewExtended_) {
        return;
    }
    const auto *entry = views_.model->entry_for_id(selectedEntryId_);
    resetSelectedPreview();
    if (entry == nullptr) {
        return;
    }
    // Keep a terminal result for this selection so an idle/resize tick cannot restart it.
    selectedPreview_ =
        PreviewReply{.entry_id = selectedEntryId_,
                     .generation = selectedPreviewGeneration_,
                     .source_size = entry->size_bytes,
                     .modified_unix_ns = entry->modified_unix_ns,
                     .source_revision = QString::fromUtf8(entry->source_revision_utf8),
                     .presentation_edge = preview::helper_protocol::kMaximumCanonicalEdge,
                     .status = preview::helper_protocol::ResponseStatus::cancelled,
                     .image = {},
                     .source_color_model = {},
                     .source_color_profile = {},
                     .source_profile_fingerprint = {},
                     .page_index = selectedPageIndex_,
                     .page_count = selectedPageCount_};
    update_selected_preview(views_.catalog->currentIndex());
}

void PreviewController::ensureSelectedPreview(const bool extended_limits) {
    if (suspended_ || selectedEntryId_ == 0 || views_.canvas == nullptr ||
        previewRuntimeState_ == PreviewRuntimeState::blocked) {
        return;
    }
    const auto *entry = views_.model->entry_for_id(selectedEntryId_);
    if (entry == nullptr || entry->kind != core::EntryKind::file) {
        return;
    }
    if ((selectedPreview_ && !same_source(*selectedPreview_, *entry)) ||
        (!selectedAnimationKey_.isEmpty() &&
         selectedAnimationKey_ != animation_source_key(*entry))) {
        resetSelectedPreview();
        update_page_navigation(0, 0);
        update_selected_preview(views_.catalog->currentIndex());
    }
    if (!selectedAnimationFailed_ && !offline_cache_only() &&
        QString::fromUtf8(entry->name_utf8).endsWith(QStringLiteral(".gif"), Qt::CaseInsensitive)) {
        if (selectedAnimationKey_.isEmpty()) {
            selectedAnimationKey_ = animation_source_key(*entry);
            gifAnimationClient_.start(
                QString::fromUtf8(entry->path_utf8), entry->size_bytes, entry->modified_unix_ns,
                QString::fromUtf8(entry->source_revision_utf8), selectedAnimationKey_);
            gifAnimationClient_.set_suspended(!windowAvailable_);
        }
        return;
    }
    const auto edge =
        extended_limits ? preview::helper_protocol::kMaximumCanonicalEdge : selected_preview_edge();
    if (selectedPreviewExtended_ && selectedPreviewRequest_ != 0) {
        return;
    }
    if (selectedPreviewRequest_ != 0 && selectedPreviewPendingEdge_ >= edge) {
        return;
    }
    const auto known_offline = offline_cache_only();
    if (known_offline && !offlineCacheAllowed(*entry, selectedPageIndex_)) {
        views_.canvas->setPixmap({});
        views_.canvas->setText(
            QCoreApplication::translate("MainWindow", "No verified offline copy of this page"));
        return;
    }
    if (selectedPreview_ && selectedPreview_->entry_id == selectedEntryId_ &&
        selectedPreview_->page_index == selectedPageIndex_ &&
        selectedPreview_->presentation_edge >= edge &&
        (selectedPreview_->generation == selectedPreviewGeneration_ ||
         (known_offline && !selectedPreview_->image.isNull()))) {
        return;
    }

    if (selectedPreviewRequest_ != 0) {
        resetSelectedPreview(false);
    }
    selectedPreviewPendingEdge_ = edge;
    selectedPreviewRequest_ = previewClient_.request_preview(
        selectedEntryId_, selectedPreviewGeneration_, QString::fromUtf8(entry->path_utf8),
        entry->size_bytes, entry->modified_unix_ns, QString::fromUtf8(entry->source_revision_utf8),
        edge, preview::ThumbnailPriority::visible_selected,
        [this](PreviewReply reply) { handle_selected_page_reply(std::move(reply)); },
        selectedPageIndex_, documentPasswords_.value(QString::fromUtf8(entry->path_utf8)),
        known_offline,
        !restrictOfflineFallback_ || verifiedPage(strictRevalidatedPreviews_, *entry, selectedPageIndex_),
        true, extended_limits);
    selectedPreviewExtended_ = extended_limits && selectedPreviewRequest_ != 0;
    views_.cancel_attempt->setEnabled(selectedPreviewExtended_);
    if (selectedPreviewRequest_ == 0) {
        views_.canvas->setText(
            QCoreApplication::translate("MainWindow", "Failed to queue the page"));
    }
    notifyStatus();
}

void PreviewController::requestSelectedPage(const std::uint32_t page_index) {
    if (selectedEntryId_ == 0 || page_index >= selectedPageCount_ ||
        previewRuntimeState_ == PreviewRuntimeState::blocked) {
        return;
    }
    if (page_index != selectedPageIndex_) {
        resetSelectedPreview();
    }
    selectedPageIndex_ = page_index;
    update_page_navigation(page_index, selectedPageCount_);
    update_selected_preview(views_.catalog->currentIndex());
    ensureSelectedPreview();
    if (selectedPreviewRequest_ != 0 && (!selectedPreview_ || selectedPreview_->image.isNull())) {
        views_.canvas->setPixmap({});
        views_.canvas->setText(
            QCoreApplication::translate("MainWindow", "Preparing page %1…").arg(page_index + 1U));
    }
}

void PreviewController::handle_selected_page_reply(PreviewReply reply) {
    if (reply.generation != selectedPreviewGeneration_ || reply.entry_id != selectedEntryId_ ||
        reply.page_index != selectedPageIndex_ || reply.request_id != selectedPreviewRequest_) {
        return;
    }
    const bool extended_attempt = selectedPreviewExtended_;
    selectedPreviewExtended_ = false;
    views_.cancel_attempt->setEnabled(false);
    selectedPreviewRequest_ = 0;
    selectedPreviewPendingEdge_ = 0;
    const auto *entry = views_.model->entry_for_id(reply.entry_id);
    if (entry == nullptr) {
        notifyStatus();
        return;
    }
    if (!same_source(reply, *entry)) {
        resetSelectedPreview();
        selectedPageIndex_ = 0;
        selectedPageCount_ = 0;
        update_selected_preview(views_.catalog->currentIndex());
        previewTimer_->start();
        return;
    }

    using Status = preview::helper_protocol::ResponseStatus;
    const auto offline_reply = reply.status == Status::success_offline_cached;
    if (reply.status == Status::disconnected || reply.status == Status::timed_out ||
        reply.status == Status::source_unavailable) {
        if (catalogWideProtection() && preview_failure_can_disconnect(*entry)) {
            enterOfflineState();
            return;
        }
    }
    if (reply.status == Status::permission_denied ||
        reply.status == Status::authentication_failed) {
        enterBlockedState();
        return;
    }
    updateVerifiedPages(reply);
    if ((reply.status == Status::success_cached || offline_reply || reply.status == Status::success_decoded) &&
        !reply.image.isNull()) {
        views_.password->hide();
    } else {
        views_.canvas->setPixmap({});
        views_.canvas->setText(selected_preview_status_text(reply.status));
        update_document_password_action(reply.status);
    }
    if (!extended_attempt &&
        (reply.status == Status::cancelled || reply.status == Status::queue_busy)) {
        notifyStatus();
        previewTimer_->start();
        return;
    }
    selectedPreview_ = std::move(reply);
    if (extended_attempt && selectedPreview_->page_index == 0 &&
        !selectedPreview_->image.isNull()) {
        auto tile = *selectedPreview_;
        tile.request_id = 0; // Derived locally, not a response to a pending grid request.
        tile.generation = viewportGeneration_;
        tile.presentation_edge = kMaxGridExtent;
        if (std::max(tile.image.width(), tile.image.height()) > kMaxGridExtent) {
            tile.image = tile.image.scaled(kMaxGridExtent, kMaxGridExtent,
                                           Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        handle_preview_reply(std::move(tile));
    }
    if (offline_reply && catalogWideProtection() && preview_failure_can_disconnect(*entry)) {
        enterOfflineState();
    }
    update_selected_preview(views_.catalog->currentIndex());
}

void PreviewController::promptForDocumentPassword() {
    const auto *entry = views_.model->entry_for_id(selectedEntryId_);
    if (entry == nullptr || entry->kind != core::EntryKind::file ||
        previewRuntimeState_ == PreviewRuntimeState::blocked) {
        return;
    }
    bool accepted{};
    const auto password = QInputDialog::getText(
        views_.window, QCoreApplication::translate("MainWindow", "Document password"),
        QCoreApplication::translate("MainWindow", "Enter password:"), QLineEdit::Password, {},
        &accepted, Qt::Dialog, Qt::ImhHiddenText);
    if (!accepted || password.isEmpty()) {
        return;
    }

    const auto path = QString::fromUtf8(entry->path_utf8);
    documentPasswords_.insert(path, password);
    viewportChanged();
    resetSelectedPreview();
    completedPreviewEdges_.remove(selectedEntryId_);
    selectedPageIndex_ = 0;
    selectedPageCount_ = 0;
    update_page_navigation(0, 0);
    views_.canvas->setPixmap({});
    views_.canvas->setText(QCoreApplication::translate("MainWindow", "Checking password…"));
    views_.password->hide();
    const auto row = views_.model->row_for_id(selectedEntryId_);
    ensureSelectedPreview();
    if (row < 0 || selectedPreviewRequest_ == 0) {
        views_.canvas->setText(
            QCoreApplication::translate("MainWindow", "Failed to verify the password"));
    }
}

void PreviewController::update_document_password_action(
    const preview::helper_protocol::ResponseStatus status) {
    const auto wrong_password =
        status == preview::helper_protocol::ResponseStatus::document_password_incorrect;
    const auto visible =
        previewRuntimeState_ != PreviewRuntimeState::blocked &&
        (status == preview::helper_protocol::ResponseStatus::password_required || wrong_password);
    views_.password->setVisible(visible);
    views_.password->setText(wrong_password
                                 ? QCoreApplication::translate("MainWindow", "Change password")
                                 : QCoreApplication::translate("MainWindow", "Enter password"));
}

QString PreviewController::selected_preview_status_text(
    const preview::helper_protocol::ResponseStatus status) const {
    return preview_status_text(status);
}

void PreviewController::update_page_navigation(const std::uint32_t page_index,
                                               const std::uint32_t page_count) {
    selectedPageIndex_ = page_index;
    selectedPageCount_ = page_count;
    const auto multiple_pages = page_count > 1;
    views_.page_navigation->setVisible(multiple_pages);
    views_.page_indicator->set_page(page_index, page_count);
    views_.previous_page->setEnabled(multiple_pages && page_index > 0);
    views_.next_page->setEnabled(multiple_pages && page_index + 1U < page_count);
}

void PreviewController::retry_external_component_previews() {
    using Status = preview::helper_protocol::ResponseStatus;
    const auto component_missing = [](const Status status) {
        return status == Status::ghostscript_required;
    };
    if (selectedPreview_ && component_missing(selectedPreview_->status)) {
        resetSelectedPreview();
        previewTimer_->start(0);
    }
    auto retry_ids =
        views_.model->clear_previews_with_status(static_cast<int>(Status::ghostscript_required));
    for (const auto id : retry_ids) {
        completedPreviewEdges_.remove(id);
    }
    folderMosaicController_.invalidate_display_images();
    if (!retry_ids.isEmpty() || views_.model->visible_directories() != 0) {
        update_selected_preview(views_.catalog->currentIndex());
        previewTimer_->start(0);
    }
}

} // namespace vove::ui
