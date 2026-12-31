#pragma once

#include "preview_client.hpp"
#include "vove/platform/directory_service.hpp"
#include "vove/preview/folder_mosaic.hpp"

#include <QCache>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QString>

#include <chrono>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QTimer;

namespace vove::ui {

struct FolderMosaicReply {
    qulonglong folder_id{};
    std::uint64_t app_generation{};
    std::uint64_t source_size{};
    std::int64_t modified_unix_ns{};
    QString source_revision;
    std::uint16_t presentation_edge{};
    preview::helper_protocol::ResponseStatus status{
        preview::helper_protocol::ResponseStatus::success_decoded};
    QImage image;
    bool nested{};
    bool has_subfolders{};
    qint64 refinement_key{};
};

struct FolderMosaicControllerOptions {
    // Bound directory enumeration, not time spent waiting in the shared preview queue.
    std::chrono::milliseconds budget{preview::kFolderMosaicBudget};
    std::size_t maximum_queued_folders{128};
    std::array<std::chrono::milliseconds, 3> retry_delays{
        std::chrono::seconds(1), std::chrono::seconds(3), std::chrono::seconds(10)};
};

class FolderMosaicController final : public QObject {
  public:
    using ReplyHandler = std::function<void(FolderMosaicReply)>;

    explicit FolderMosaicController(PreviewClient &preview_client, QObject *parent = nullptr,
                                    FolderMosaicControllerOptions options = {},
                                    std::unique_ptr<catalog::DirectorySource> source = {});
    ~FolderMosaicController() override;

    FolderMosaicController(const FolderMosaicController &) = delete;
    FolderMosaicController &operator=(const FolderMosaicController &) = delete;

    void set_reply_handler(ReplyHandler handler);
    void reset(std::uint64_t app_generation);
    void clear_pending();
    void discard_queued();
    void cancel_nested();
    [[nodiscard]] bool needs_nested(qulonglong folder_id) const;
    void start_nested(qulonglong folder_id, const QString &path);
    void set_offline(bool offline);
    void set_allow_offline_fallback(bool allow);
    void invalidate_display_images();
    [[nodiscard]] qint64 pane_key(const QImage &mosaic) const;
    [[nodiscard]] QImage pane_image(const QImage &mosaic) const;
    void refine_from_cache(qint64 mosaic_key, std::uint64_t generation,
                           std::function<void(QImage)> ready);
    void enqueue(qulonglong folder_id, const QString &path, std::uint64_t source_size,
                 std::int64_t modified_unix_ns, QString source_revision,
                 std::uint16_t presentation_edge, bool verification_pending = false);
    [[nodiscard]] bool idle() const noexcept;
    [[nodiscard]] bool readers_idle() const noexcept;

  private:
#ifdef VOVE_UI_TEST_HOOKS
    friend struct PreviewControllerTestAccess;
#endif
    struct FolderRequest {
        qulonglong folder_id{};
        QString path;
        std::uint64_t source_size{};
        std::int64_t modified_unix_ns{};
        QString source_revision;
        std::uint16_t presentation_edge{};
        std::size_t retry_attempt{};
        bool nested{};
        qint64 refinement_key{};
    };

    struct ChildSource {
        QString path;
        std::uint64_t size{};
        std::int64_t modified_unix_ns{};
        QString source_revision;
        cache::CacheDigest digest{};
    };

    struct EnumeratedChild {
        qulonglong id{};
        int rank{};
        ChildSource source;
    };

    struct CompletedFolder {
        std::uint64_t source_size{};
        std::int64_t modified_unix_ns{};
        QString source_revision;
        std::uint16_t edge{};
        bool needs_nested{};
        bool has_subfolders{};
        qint64 image_key{};
    };

    struct MosaicPlan {
        preview::FolderMosaicResult result;
        std::array<ChildSource, preview::kMaximumFolderMosaicCandidates> sources;
        QRect bounds;
        qint64 pane_key{};
    };

    struct PendingRetry {
        std::uint64_t source_size{};
        std::int64_t modified_unix_ns{};
        QString source_revision;
        std::size_t attempt{};
        bool exhausted{};
    };

    struct ActiveGenerations {
        catalog::RequestGeneration source{};
        std::uint64_t preview{};
    };

    struct ActiveFolder {
        FolderRequest request;
        catalog::RequestGeneration source_generation{};
        std::uint64_t preview_generation{};
        preview::FolderMosaicBuilder builder;
        preview::FolderMosaicBuilder::TimePoint enumeration_deadline;
        QHash<qulonglong, ChildSource> children;
        std::vector<EnumeratedChild> deferred_children;
        QHash<qulonglong, QImage> images;
        QSet<qulonglong> pending_children;
        bool enumeration_finished{};
        bool has_subfolders{};
        bool enumeration_timed_out{};
        bool transient_failure{};
        std::optional<preview::helper_protocol::ResponseStatus> terminal_failure;

        ActiveFolder(FolderRequest request_value, ActiveGenerations generations,
                     preview::FolderMosaicBuilder::TimePoint deadline);
    };

    void start_next();
    void poll();
    void consume_catalog();
    void choose_nested_candidates();
    void launch_probes();
    void handle_probe(std::uint64_t preview_generation, qulonglong child_id,
                      const PreviewReply &reply);
    void finish_terminal(preview::helper_protocol::ResponseStatus status);
    void finish_if_ready();
    void abandon_active();
    void schedule_retry(FolderRequest request);
    void finish_refinement(std::uint64_t generation, QImage image);
    void request_cached_tile(qint64 mosaic_key, std::uint64_t generation,
                             QHash<qulonglong, QImage> tiles, std::function<void(QImage)> ready,
                             int grid_edge = 0);
    [[nodiscard]] static QImage compose(const preview::FolderMosaicResult &result,
                                        const QHash<qulonglong, QImage> &images, int edge,
                                        QRect &bounds);

    PreviewClient &previewClient_;
    std::unique_ptr<catalog::DirectorySource> source_;
    FolderMosaicControllerOptions options_;
    QTimer *timer_{};
    QQueue<FolderRequest> queue_;
    QSet<qulonglong> queuedFolderIds_;
    QHash<qulonglong, CompletedFolder> completedEdges_;
    // Keyed by the exact published grid image. Keep only the winning paths, never the pixels.
    QCache<qint64, MosaicPlan> panePlans_{256};
    QHash<qulonglong, PendingRetry> pendingRetries_;
    std::optional<ActiveFolder> active_;
    ReplyHandler replyHandler_;
    std::uint64_t appGeneration_{1};
    std::uint64_t serial_{};
    bool offline_{};
    bool nestedPaused_{};
    bool allowOfflineFallback_{true};
};

} // namespace vove::ui
