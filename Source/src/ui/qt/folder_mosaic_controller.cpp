#include "folder_mosaic_controller.hpp"

#include "vove/core/catalog_visibility.hpp"

#include <QPainter>
#include <QPointer>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iterator>
#include <utility>
#include <vector>

namespace vove::ui {
namespace {

std::filesystem::path native_path(const QString &path) {
#ifdef Q_OS_WIN
    return std::filesystem::path(path.toStdWString());
#else
    const auto utf8 = path.toUtf8();
    return std::filesystem::path(
        std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())));
#endif
}

constexpr std::uint64_t kMosaicGenerationBit = std::uint64_t{1} << 63U;

template <typename State>
bool same_source(const State &state, const std::uint64_t source_size,
                 const std::int64_t modified_unix_ns, const QString &source_revision) {
    return state.source_size == source_size && state.modified_unix_ns == modified_unix_ns &&
           state.source_revision == source_revision;
}

} // namespace

FolderMosaicController::ActiveFolder::ActiveFolder(
    FolderRequest request_value, const ActiveGenerations generations,
    const preview::FolderMosaicBuilder::TimePoint deadline)
    : request(std::move(request_value)), source_generation(generations.source),
      preview_generation(generations.preview),
      builder(preview::FolderMosaicBuilder::TimePoint::max()), enumeration_deadline(deadline) {}

FolderMosaicController::FolderMosaicController(PreviewClient &preview_client, QObject *parent,
                                               FolderMosaicControllerOptions options,
                                               std::unique_ptr<catalog::DirectorySource> source)
    : QObject(parent), previewClient_(preview_client),
      source_(source ? std::move(source) : std::make_unique<platform::DirectoryService>()),
      options_(options) {
    timer_ = new QTimer(this);
    timer_->setInterval(16);
    QObject::connect(timer_, &QTimer::timeout, this, [this] { poll(); });
}

FolderMosaicController::~FolderMosaicController() {
    abandon_active();
}

void FolderMosaicController::set_reply_handler(ReplyHandler handler) {
    replyHandler_ = std::move(handler);
}

void FolderMosaicController::reset(const std::uint64_t app_generation) {
    abandon_active();
    nestedPaused_ = false;
    panePlans_.clear();
    queue_.clear();
    queuedFolderIds_.clear();
    completedEdges_.clear();
    pendingRetries_.clear();
    appGeneration_ = app_generation == 0 ? 1 : app_generation;
    timer_->stop();
}

void FolderMosaicController::clear_pending() {
    abandon_active();
    discard_queued();
    for (auto retry = pendingRetries_.begin(); retry != pendingRetries_.end();) {
        if (retry->exhausted) {
            ++retry;
        } else {
            retry = pendingRetries_.erase(retry);
        }
    }
    if (!active_) {
        timer_->stop();
    }
}

void FolderMosaicController::discard_queued() {
    queue_.clear();
    queuedFolderIds_.clear();
    if (!active_) {
        timer_->stop();
    }
}

void FolderMosaicController::cancel_nested() {
    if (active_ && active_->request.nested) abandon_active();
}

bool FolderMosaicController::needs_nested(const qulonglong folder_id) const {
    const auto found = completedEdges_.constFind(folder_id);
    return !offline_ && !nestedPaused_ && found != completedEdges_.cend() && found->needs_nested;
}

void FolderMosaicController::start_nested(const qulonglong folder_id, const QString &path) {
    if (!idle() || !needs_nested(folder_id)) return;
    const auto state = completedEdges_.value(folder_id);
    queue_.enqueue({.folder_id = folder_id, .path = path, .source_size = state.source_size,
                    .modified_unix_ns = state.modified_unix_ns, .source_revision = state.source_revision,
                    .presentation_edge = state.edge, .nested = true});
    start_next();
}

void FolderMosaicController::set_offline(const bool offline) {
    if (offline_ == offline) {
        return;
    }
    offline_ = offline;
    if (offline_) {
        clear_pending();
    }
}

void FolderMosaicController::set_allow_offline_fallback(const bool allow) {
    if (allowOfflineFallback_ != allow) {
        clear_pending();
    }
    allowOfflineFallback_ = allow;
}

void FolderMosaicController::invalidate_display_images() {
    clear_pending();
    panePlans_.clear();
    completedEdges_.clear();
    pendingRetries_.clear();
}

void FolderMosaicController::enqueue(const qulonglong folder_id, const QString &path,
                                     const std::uint64_t source_size,
                                     const std::int64_t modified_unix_ns, QString source_revision,
                                     const std::uint16_t presentation_edge,
                                     const bool verification_pending) {
    if (offline_ || folder_id == 0 || path.isEmpty() || presentation_edge == 0) {
        return;
    }
    const auto completed = completedEdges_.find(folder_id);
    if (completed != completedEdges_.end() &&
        (verification_pending || !same_source(*completed, source_size, modified_unix_ns, source_revision))) {
        completedEdges_.erase(completed);
    }
    const auto retry = pendingRetries_.find(folder_id);
    if (retry != pendingRetries_.end() &&
        !same_source(*retry, source_size, modified_unix_ns, source_revision)) {
        pendingRetries_.erase(retry);
    }

    for (qsizetype index = queue_.size(); index > 0; --index) {
        const auto queued_index = index - 1;
        const auto &queued = queue_.at(queued_index);
        if (queued.folder_id == folder_id &&
            ((verification_pending && queued.refinement_key) ||
             !same_source(queued, source_size, modified_unix_ns, source_revision))) {
            queue_.removeAt(queued_index);
            queuedFolderIds_.remove(folder_id);
        }
    }
    if (active_ && active_->request.folder_id == folder_id &&
        ((verification_pending && active_->request.refinement_key) ||
         !same_source(active_->request, source_size, modified_unix_ns, source_revision))) {
        abandon_active();
    }

    // A completed enumeration is independent of grid size, including empty and
    // nested results. Without the exact winning plan, keep the old pixels.
    const auto current = completedEdges_.constFind(folder_id);
    qint64 refinement_key{};
    if (current != completedEdges_.cend()) {
        if (current->edge >= presentation_edge || !current->image_key ||
            !panePlans_.contains(current->image_key)) return;
        refinement_key = current->image_key;
    }
    if (queue_.size() >= static_cast<qsizetype>(options_.maximum_queued_folders) ||
        queuedFolderIds_.contains(folder_id) || pendingRetries_.contains(folder_id) ||
        (active_ && active_->request.folder_id == folder_id)) {
        return;
    }
    queue_.enqueue({.folder_id = folder_id,
                    .path = path,
                    .source_size = source_size,
                    .modified_unix_ns = modified_unix_ns,
                    .source_revision = std::move(source_revision),
                    .presentation_edge = presentation_edge,
                    .refinement_key = refinement_key});
    queuedFolderIds_.insert(folder_id);
    start_next();
}

bool FolderMosaicController::idle() const noexcept {
    return !active_ && queue_.isEmpty();
}

bool FolderMosaicController::readers_idle() const noexcept {
    const auto *service = dynamic_cast<const platform::DirectoryService *>(source_.get());
    return idle() && (service == nullptr || service->idle());
}

void FolderMosaicController::start_next() {
    if (offline_ || active_ || queue_.isEmpty()) {
        if (!active_ && queue_.isEmpty()) {
            timer_->stop();
        }
        return;
    }
    auto request = queue_.dequeue();
    queuedFolderIds_.remove(request.folder_id);
    ++serial_;
    if (serial_ == 0 || serial_ >= kMosaicGenerationBit) {
        serial_ = 1;
    }
    const auto source_generation = static_cast<catalog::RequestGeneration>(serial_);
    const auto preview_generation = kMosaicGenerationBit | serial_;
    const auto budget = request.nested
        ? std::min(options_.budget, std::chrono::milliseconds(catalog::kMosaicSampleTimeout))
        : options_.budget;
    const auto deadline = preview::FolderMosaicClock::now() + budget;
    active_.emplace(std::move(request),
                    ActiveGenerations{.source = source_generation, .preview = preview_generation},
                    deadline);
    if (active_->request.refinement_key) {
        // Share the single folder slot: never hold partial tile sets for a whole viewport.
        timer_->stop();
        request_cached_tile(active_->request.refinement_key, preview_generation, {},
                            [this, preview_generation](QImage image) {
                                finish_refinement(preview_generation, std::move(image));
                            }, active_->request.presentation_edge);
        return;
    }
    catalog::CatalogRequest scan{.generation = source_generation,
                                 .path = native_path(active_->request.path),
                                 .maximum_entries = preview::kMaximumFolderMosaicEntries};
    if (active_->request.nested) {
        scan.recursive = true;
        scan.mosaic_sample = true;
        scan.maximum_entries = catalog::kMosaicSampleEntries;
        scan.maximum_depth = catalog::kMosaicDepth;
        scan.maximum_directories = catalog::kMosaicDirectories;
        scan.total_timeout = budget;
    }
    source_->submit(std::move(scan));
    timer_->start();
    poll();
}

void FolderMosaicController::poll() {
    if (!active_) {
        start_next();
        return;
    }
    if (active_->request.refinement_key) return;
    consume_catalog();
    if (!active_ || active_->request.refinement_key) return;
    if (active_ && !active_->enumeration_finished &&
        preview::FolderMosaicClock::now() >= active_->enumeration_deadline) {
        if (active_->request.nested) {
            finish_terminal(preview::helper_protocol::ResponseStatus::timed_out);
            return;
        }
        source_->cancel(active_->source_generation);
        active_->enumeration_finished = true;
        active_->enumeration_timed_out = true;
        const auto now = preview::FolderMosaicClock::now();
        for (auto &child : active_->deferred_children) {
            if (active_->builder.push_child(
                    {.id = child.id, .kind = preview::FolderMosaicChildKind::regular_file}, now) ==
                preview::FolderMosaicChildDisposition::accepted) {
                active_->children.insert(child.id, std::move(child.source));
            }
        }
        active_->deferred_children.clear();
        active_->builder.finish_children(now);
    }
    // PreviewClient starts each document timeout only when decoding actually begins.
    launch_probes();
    finish_if_ready();
}

void FolderMosaicController::consume_catalog() {
    if (!active_ || active_->enumeration_finished) {
        return;
    }
    for (int batch_index = 0; batch_index < 8; ++batch_index) {
        auto batch = source_->poll();
        if (!batch) {
            break;
        }
        if (batch->generation != active_->source_generation) {
            continue;
        }
        const auto now = preview::FolderMosaicClock::now();
        std::vector<EnumeratedChild> batch_children;
        batch_children.reserve(batch->entries.size());
        for (const auto &entry : batch->entries) {
            if (!core::visible_in_preview_catalog(entry)) continue;
            if (entry.kind == core::EntryKind::directory) {
                active_->has_subfolders = true;
            } else if (entry.kind == core::EntryKind::file) {
                batch_children.push_back(
                    {.id = static_cast<qulonglong>(entry.id),
                     .rank = core::mosaic_decode_rank(entry.name_utf8),
                     .source = {.path = QString::fromUtf8(entry.path_utf8),
                                .size = entry.size_bytes,
                                .modified_unix_ns = entry.modified_unix_ns,
                                .source_revision = QString::fromUtf8(entry.source_revision_utf8)}});
            }
        }
        const auto practical_order = [](const EnumeratedChild &left, const EnumeratedChild &right) {
            if (left.rank != right.rank) {
                return left.rank < right.rank;
            }
            if (left.source.size != right.source.size) {
                return left.source.size < right.source.size;
            }
            return QString::compare(left.source.path, right.source.path, Qt::CaseInsensitive) < 0;
        };
        std::ranges::sort(batch_children, practical_order);
        const auto push_child = [this, now](EnumeratedChild child) {
            const auto disposition = active_->builder.push_child(
                {.id = child.id, .kind = preview::FolderMosaicChildKind::regular_file}, now);
            if (disposition == preview::FolderMosaicChildDisposition::accepted) {
                active_->children.insert(child.id, std::move(child.source));
            }
        };
        const auto finishes_enumeration = batch->is_final || batch->error || batch->truncated;
        if (active_->request.nested || finishes_enumeration) {
            active_->deferred_children.reserve(active_->deferred_children.size() +
                                               batch_children.size());
            std::ranges::move(batch_children, std::back_inserter(active_->deferred_children));
            if (!finishes_enumeration) continue;
            std::ranges::sort(active_->deferred_children, practical_order);
            if (active_->request.nested) choose_nested_candidates();
            for (auto &child : active_->deferred_children) {
                push_child(std::move(child));
            }
            active_->deferred_children.clear();
        } else {
            for (auto &child : batch_children) {
                if (child.rank == 0) {
                    push_child(std::move(child));
                } else {
                    active_->deferred_children.push_back(std::move(child));
                }
            }
        }
        if (batch->error) {
            using Kind = catalog::CatalogErrorKind;
            using Status = preview::helper_protocol::ResponseStatus;
            switch (batch->error.kind) {
            case Kind::network_disconnected:
            case Kind::timed_out:
            case Kind::io_error:
                if (active_->request.nested) {
                    finish_terminal(batch->error.kind == Kind::network_disconnected
                                        ? Status::disconnected
                                        : batch->error.kind == Kind::timed_out
                                              ? Status::timed_out
                                              : Status::source_unavailable);
                    return;
                }
                active_->transient_failure = true;
                break;
            case Kind::authentication_required:
                active_->terminal_failure = Status::authentication_failed;
                break;
            case Kind::permission_denied:
                active_->terminal_failure = Status::permission_denied;
                break;
            case Kind::not_found:
                active_->terminal_failure = Status::not_found;
                break;
            case Kind::cancelled:
                active_->terminal_failure = Status::cancelled;
                break;
            case Kind::none:
                break;
            }
            if (active_->terminal_failure) {
                const auto status = *active_->terminal_failure;
                finish_terminal(status);
                return;
            }
        }
        if (finishes_enumeration) {
            active_->enumeration_finished = true;
            active_->builder.finish_children(now);
            break;
        }
    }
}

void FolderMosaicController::choose_nested_candidates() {
    // Files are already ordered by decoder cost. Give each top-level branch one
    // slot first, then fill remaining slots without probing more than eight files.
    constexpr auto limit = catalog::kMosaicSampleFiles;
    const auto root = native_path(active_->request.path).lexically_normal();
    QSet<QString> branches;
    std::vector<EnumeratedChild> first;
    std::vector<EnumeratedChild> extra;
    for (auto &child : active_->deferred_children) {
        const auto relative = native_path(child.source.path).lexically_relative(root);
        if (relative.empty() || !relative.has_parent_path() || *relative.begin() == "..") continue;
        const auto name = relative.begin()->u8string();
        const auto branch = QString::fromUtf8(name.data(), static_cast<qsizetype>(name.size()));
        if (!branches.contains(branch)) {
            if (first.size() >= limit) break;
            branches.insert(branch);
            first.push_back(std::move(child));
        } else if (extra.size() < limit) {
            extra.push_back(std::move(child));
        }
    }
    for (auto &child : extra) {
        if (first.size() >= limit) break;
        first.push_back(std::move(child));
    }
    active_->deferred_children = std::move(first);
}

void FolderMosaicController::launch_probes() {
    if (!active_) {
        return;
    }
    while (const auto probe = active_->builder.next_probe(preview::FolderMosaicClock::now())) {
        if (active_->terminal_failure) {
            static_cast<void>(active_->builder.submit_probe(
                {.child_id = probe->child_id, .outcome = preview::FolderMosaicProbeOutcome::error},
                preview::FolderMosaicClock::now()));
            continue;
        }
        const auto child_id = static_cast<qulonglong>(probe->child_id);
        const auto child = active_->children.constFind(child_id);
        if (child == active_->children.cend()) {
            static_cast<void>(active_->builder.submit_probe(
                {.child_id = probe->child_id, .outcome = preview::FolderMosaicProbeOutcome::error},
                preview::FolderMosaicClock::now()));
            continue;
        }
        const auto preview_generation = active_->preview_generation;
        const auto request_id = previewClient_.request_preview(
            child_id, preview_generation, child->path, child->size, child->modified_unix_ns,
            child->source_revision, active_->request.presentation_edge,
            active_->request.nested ? preview::ThumbnailPriority::rest : preview::ThumbnailPriority::folder,
            [self = QPointer<FolderMosaicController>(this), preview_generation, child_id](const PreviewReply &reply) {
                if (self) self->handle_probe(preview_generation, child_id, reply);
            },
            0, {}, false, !active_->request.nested && allowOfflineFallback_);
        if (request_id == 0) {
            static_cast<void>(active_->builder.submit_probe(
                {.child_id = probe->child_id, .outcome = preview::FolderMosaicProbeOutcome::error},
                preview::FolderMosaicClock::now()));
            continue;
        }
        active_->pending_children.insert(child_id);
    }
}

void FolderMosaicController::handle_probe(const std::uint64_t preview_generation,
                                          const qulonglong child_id, const PreviewReply &reply) {
    if (!active_ || active_->preview_generation != preview_generation ||
        !active_->pending_children.remove(child_id)) {
        return;
    }
    const bool success =
        (reply.status == preview::helper_protocol::ResponseStatus::success_cached ||
         reply.status == preview::helper_protocol::ResponseStatus::success_offline_cached ||
         reply.status == preview::helper_protocol::ResponseStatus::success_decoded) &&
        !reply.image.isNull();
    if (success) {
        active_->images.insert(child_id, reply.image);
        active_->children[child_id].digest = reply.cache_key_digest;
    }
    using Status = preview::helper_protocol::ResponseStatus;
    active_->transient_failure =
        active_->transient_failure || reply.status == Status::disconnected ||
        reply.status == Status::timed_out || reply.status == Status::source_unavailable ||
        reply.status == Status::success_offline_cached;
    if (reply.status == Status::permission_denied ||
        reply.status == Status::authentication_failed ||
        (active_->request.nested && active_->transient_failure)) {
        finish_terminal(reply.status);
        return;
    }
    static_cast<void>(active_->builder.submit_probe(
        {.child_id = child_id,
         .outcome = success ? preview::FolderMosaicProbeOutcome::image
                            : preview::FolderMosaicProbeOutcome::unsupported},
        preview::FolderMosaicClock::now()));
    launch_probes();
    finish_if_ready();
}

void FolderMosaicController::finish_terminal(
    const preview::helper_protocol::ResponseStatus status) {
    if (!active_) {
        return;
    }
    if (active_->request.nested) {
        using Status = preview::helper_protocol::ResponseStatus;
        completedEdges_[active_->request.folder_id].needs_nested = false;
        if (status == Status::disconnected) nestedPaused_ = true;
    }
    if (status == preview::helper_protocol::ResponseStatus::permission_denied ||
        status == preview::helper_protocol::ResponseStatus::authentication_failed) {
        // Keep viewport dispatch from repeatedly probing a denied source. Refresh
        // or a changed source identity permits a new attempt.
        const auto &request = active_->request;
        pendingRetries_.insert(request.folder_id, {.source_size = request.source_size,
                                                   .modified_unix_ns = request.modified_unix_ns,
                                                   .source_revision = request.source_revision,
                                                   .attempt = request.retry_attempt,
                                                   .exhausted = true});
    }
    FolderMosaicReply reply{.folder_id = active_->request.folder_id,
                            .app_generation = appGeneration_,
                            .source_size = active_->request.source_size,
                            .modified_unix_ns = active_->request.modified_unix_ns,
                            .source_revision = active_->request.source_revision,
                            .presentation_edge = active_->request.presentation_edge,
                            .status = status,
                            .image = {},
                            .nested = active_->request.nested,
                            // Failure inside a child does not invalidate the parent's listing.
                            .has_subfolders = active_->request.nested};
    source_->cancel(active_->source_generation);
    previewClient_.cancel_generation(active_->preview_generation);
    active_.reset();
    if (replyHandler_) {
        replyHandler_(std::move(reply));
    }
    start_next();
}

void FolderMosaicController::finish_if_ready() {
    if (!active_) {
        return;
    }
    const auto result = active_->builder.result(preview::FolderMosaicClock::now());
    if (!result) {
        return;
    }
    auto status = preview::helper_protocol::ResponseStatus::success_decoded;
    if (active_->terminal_failure) {
        status = *active_->terminal_failure;
    } else if (active_->transient_failure) {
        status = result->candidate_count != 0
                     ? preview::helper_protocol::ResponseStatus::success_offline_cached
                     : preview::helper_protocol::ResponseStatus::source_unavailable;
    }
    QRect bounds;
    const auto edge = std::clamp<int>(active_->request.presentation_edge, 64, 320);
    auto reply =
        FolderMosaicReply{.folder_id = active_->request.folder_id,
                          .app_generation = appGeneration_,
                          .source_size = active_->request.source_size,
                          .modified_unix_ns = active_->request.modified_unix_ns,
                          .source_revision = active_->request.source_revision,
                          .presentation_edge = active_->request.presentation_edge,
                          .status = status,
                          .image = active_->terminal_failure
                                       ? QImage{}
                                       : compose(*result, active_->images, edge, bounds),
                          .nested = active_->request.nested,
                          // A nested sample is only started after seeing a directory at the root.
                          .has_subfolders = !active_->terminal_failure &&
                                             (active_->has_subfolders || active_->request.nested)};
    const auto retry = active_->transient_failure || active_->enumeration_timed_out;
    auto retry_request = active_->request;
    if (status == preview::helper_protocol::ResponseStatus::success_decoded && !retry) {
        if (!reply.image.isNull()) {
            auto plan = std::make_unique<MosaicPlan>();
            plan->result = *result;
            plan->bounds = bounds;
            plan->pane_key = reply.image.cacheKey();
            for (std::size_t i = 0; i < result->candidate_count; ++i) {
                plan->sources[i] = active_->children.value(result->candidates[i]);
            }
            panePlans_.insert(reply.image.cacheKey(), plan.release());
        }
        completedEdges_.insert(active_->request.folder_id,
                               {.source_size = active_->request.source_size,
                                .modified_unix_ns = active_->request.modified_unix_ns,
                                .source_revision = active_->request.source_revision,
                                .edge = active_->request.presentation_edge,
                                .needs_nested = !active_->request.nested && active_->has_subfolders &&
                                                result->candidate_count == 0,
                                .has_subfolders = reply.has_subfolders,
                                .image_key = reply.image.cacheKey()});
    }
    source_->cancel(active_->source_generation);
    previewClient_.cancel_generation(active_->preview_generation);
    active_.reset();
    if (replyHandler_) {
        replyHandler_(std::move(reply));
    }
    if (retry) {
        schedule_retry(std::move(retry_request));
    }
    start_next();
}

void FolderMosaicController::schedule_retry(FolderRequest request) {
    if (request.retry_attempt >= options_.retry_delays.size()) {
        // A new viewport pass must not restart an exhausted retry cycle. Refresh or a
        // changed folder revision releases this marker through reset()/enqueue().
        pendingRetries_.insert(request.folder_id, {.source_size = request.source_size,
                                                   .modified_unix_ns = request.modified_unix_ns,
                                                   .source_revision = request.source_revision,
                                                   .attempt = request.retry_attempt,
                                                   .exhausted = true});
        return;
    }
    const auto delay = options_.retry_delays[request.retry_attempt];
    ++request.retry_attempt;
    pendingRetries_.insert(request.folder_id, {.source_size = request.source_size,
                                               .modified_unix_ns = request.modified_unix_ns,
                                               .source_revision = request.source_revision,
                                               .attempt = request.retry_attempt});
    const auto generation = appGeneration_;
    QTimer::singleShot(delay, this, [this, generation, request = std::move(request)]() mutable {
        const auto retry = pendingRetries_.find(request.folder_id);
        if (generation != appGeneration_ || retry == pendingRetries_.end() || retry->exhausted ||
            !same_source(*retry, request.source_size, request.modified_unix_ns,
                         request.source_revision) ||
            retry->attempt != request.retry_attempt) {
            return;
        }
        pendingRetries_.erase(retry);
        if (queue_.size() >= static_cast<qsizetype>(options_.maximum_queued_folders) ||
            queuedFolderIds_.contains(request.folder_id) ||
            (active_ && active_->request.folder_id == request.folder_id)) {
            return;
        }
        queuedFolderIds_.insert(request.folder_id);
        queue_.enqueue(std::move(request));
        start_next();
    });
}

void FolderMosaicController::abandon_active() {
    if (!active_) {
        return;
    }
    if (active_->request.refinement_key) {
        const auto generation = active_->preview_generation;
        active_.reset();
        previewClient_.discard_cache_lookups(generation);
        return;
    }
    source_->cancel(active_->source_generation);
    previewClient_.cancel_generation(active_->preview_generation);
    active_.reset();
}

qint64 FolderMosaicController::pane_key(const QImage &mosaic) const {
    const auto *plan = panePlans_.object(mosaic.cacheKey());
    return plan ? plan->pane_key : mosaic.cacheKey();
}

QImage FolderMosaicController::pane_image(const QImage &mosaic) const {
    const auto *plan = panePlans_.object(mosaic.cacheKey());
    return plan ? mosaic.copy(plan->bounds) : mosaic;
}

void FolderMosaicController::refine_from_cache(const qint64 mosaic_key,
                                                const std::uint64_t generation,
                                                std::function<void(QImage)> ready) {
    request_cached_tile(mosaic_key, generation, {}, std::move(ready));
}

void FolderMosaicController::finish_refinement(const std::uint64_t generation, QImage image) {
    if (!active_ || active_->preview_generation != generation) return;
    const auto request = std::move(active_->request);
    active_.reset();
    auto completed = completedEdges_.find(request.folder_id);
    if (completed != completedEdges_.end() && completed->image_key == request.refinement_key) {
        // A lost binding is terminal for this plan, not an invitation to rescan.
        completed->image_key = image.cacheKey();
        if (!image.isNull()) completed->edge = request.presentation_edge;
        if (replyHandler_) {
            replyHandler_({.folder_id = request.folder_id,
                           .app_generation = appGeneration_,
                           .source_size = request.source_size,
                           .modified_unix_ns = request.modified_unix_ns,
                           .source_revision = request.source_revision,
                           .presentation_edge = request.presentation_edge,
                           .image = std::move(image),
                           .has_subfolders = completed->has_subfolders,
                           .refinement_key = request.refinement_key});
        }
    }
    start_next();
}

void FolderMosaicController::request_cached_tile(const qint64 mosaic_key,
                                                 const std::uint64_t generation,
                                                 QHash<qulonglong, QImage> tiles,
                                                 std::function<void(QImage)> ready,
                                                 const int grid_edge) {
    if (grid_edge && (!active_ || active_->preview_generation != generation)) return;
    const auto *plan = panePlans_.object(mosaic_key);
    if (!plan || offline_) {
        if (grid_edge) ready({});
        return;
    }
    const auto next = static_cast<std::size_t>(tiles.size());
    if (next == plan->result.candidate_count) {
        QRect bounds;
        const auto edge = grid_edge ? grid_edge : (next == 1 ? 512 : 1024);
        auto image = compose(plan->result, tiles, edge, bounds);
        if (grid_edge && !image.isNull()) {
            // Preserve the pane identity and any detail lookup still using the old key.
            auto updated = std::make_unique<MosaicPlan>(*plan);
            updated->bounds = bounds;
            panePlans_.insert(image.cacheKey(), updated.release());
            ready(std::move(image));
        } else {
            ready(image.copy(bounds));
        }
        return;
    }

    // At most one low priority cache lookup at a time. A miss keeps the original mosaic;
    // selecting a folder must never cause another enumeration, source open or decode.
    const auto child = plan->result.candidates[next];
    const auto &source = plan->sources[next];
    if (source.digest == cache::CacheDigest{}) {
        if (grid_edge) ready({});
        return;
    }
    const auto request = previewClient_.request_preview(
        child, generation, source.path, source.size, source.modified_unix_ns,
        source.source_revision, static_cast<std::uint16_t>(grid_edge ? grid_edge : 512),
        grid_edge ? preview::ThumbnailPriority::folder : preview::ThumbnailPriority::rest,
        [self = QPointer<FolderMosaicController>(this), mosaic_key, generation, grid_edge, child, expected = source.digest,
         tiles = std::move(tiles),
         ready = std::move(ready)](const PreviewReply &reply) mutable {
            if (!self) return;
            // A locator can point at a replacement file or a different resolution tier.
            // Accept only the artifact that supplied the verified grid tile.
            if (reply.status != preview::helper_protocol::ResponseStatus::success_offline_cached ||
                reply.cache_key_digest != expected || reply.image.isNull()) {
                if (grid_edge) ready({});
                return;
            }
            tiles.insert(child, reply.image);
            self->request_cached_tile(mosaic_key, generation, std::move(tiles), std::move(ready),
                                      grid_edge);
        },
        0, {}, /*offline_cache_only=*/true, /*allow_offline_fallback=*/false);
    if (!request && grid_edge) finish_refinement(generation, {});
}

QImage FolderMosaicController::compose(const preview::FolderMosaicResult &result,
                                       const QHash<qulonglong, QImage> &images, const int edge,
                                       QRect &bounds) {
    if (result.candidate_count == 0) {
        return {};
    }
    QImage canvas(edge, edge, QImage::Format_RGBA8888);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    constexpr int gutter = 2;
    for (std::size_t tile_index = 0; tile_index < result.layout.tile_count; ++tile_index) {
        const auto &tile = result.layout.tiles[tile_index];
        const auto child_id = static_cast<qulonglong>(result.candidates[tile.candidate_index]);
        const auto image = images.constFind(child_id);
        if (image == images.cend() || image->isNull()) {
            continue;
        }
        const auto left = static_cast<int>(tile.column) * edge / result.layout.columns;
        const auto top = static_cast<int>(tile.row) * edge / result.layout.rows;
        const auto right =
            static_cast<int>(tile.column + tile.column_span) * edge / result.layout.columns;
        const auto bottom = static_cast<int>(tile.row + tile.row_span) * edge / result.layout.rows;
        const auto cell =
            QRect(left, top, right - left, bottom - top).adjusted(gutter, gutter, -gutter, -gutter);
        auto target_size = image->size();
        target_size.scale(cell.size(), Qt::KeepAspectRatio);
        const QRect target(QPoint(cell.center().x() - target_size.width() / 2,
                                  cell.center().y() - target_size.height() / 2),
                           target_size);
        bounds |= target;
        painter.fillRect(target, Qt::white);
        painter.drawImage(target, *image);
    }
    return canvas;
}

} // namespace vove::ui
