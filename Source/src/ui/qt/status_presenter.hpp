#pragma once

#include "vove/catalog/catalog_session.hpp"

#include <QColor>
#include <QFont>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>

#include <cstdint>
#include <optional>

class QLabel;

namespace vove::ui {

class OperationNotice;
class FileDetailsLabel;

struct TrashStatusSummary {
    bool available{};
    std::uint64_t total_items{};
    std::uint64_t total_bytes{};
};

// Values only: no model, coordinator, backend commands or root-window access.
struct CatalogStatusSnapshot {
    catalog::CatalogSessionUpdate update;
    bool trash_view{};
    bool global_search{};
    bool recursive_view{};
    std::uint64_t visible_items{};
    std::uint64_t total_items{};
    std::uint64_t visible_directories{};
    QString search_status;
    QStringList search_roots;
    std::optional<TrashStatusSummary> trash; // Missing means still loading.
};

struct OperationStatusActivity {
    bool active{}; // Presentation only; FileCommands remains the busy-state authority.
    bool recovery_pending{};
    bool journal_blocked{};
};

struct DragStatusMessage {
    bool transfer{};
    bool move{};
    int count{};
    QString message;
};

// Presentation only. Catalog may clear a message independently of file operation activity;
// activity updates must never resurrect it or decide whether a command is allowed.
class StatusPresenter final : public QObject {
  public:
    explicit StatusPresenter(QLabel &status, FileDetailsLabel &file_details, QLabel &preview_size,
                             OperationNotice *notice = nullptr, QObject *parent = nullptr);
    ~StatusPresenter() override;

    void setCatalogSnapshot(CatalogStatusSnapshot snapshot);
    void setSelectionSummary(QString summary);
    void setSelectedFile(std::optional<std::uint64_t> size, QString color_summary = {},
                         QString color_details = {}, qulonglong pending_color_request = 0);
    void setOperationMessage(QString message);
    void setOperationActivity(OperationStatusActivity activity);
    void setDragStatus(std::optional<DragStatusMessage> message);
    [[nodiscard]] bool dragStatusActive() const noexcept;

    // Exact legacy accents: light themes #0080B3; blue/dark #F5A623.
    // Technical #FF7900 and drag #ff414c/#00b7ff are intentionally fixed.
    void setThemeColors(QColor muted, QColor operation_accent);
    void setInterfaceFont(const QFont &base_font);
    void retranslate();
    void notifyFileInUse();

  private:
#ifdef VOVE_UI_TEST_HOOKS
    friend struct StatusPresenterTestAccess;
#endif
    void render();
    void updatePulse();
    void advancePulse();
    void applyColor();
    [[nodiscard]] QString catalogText() const;
    [[nodiscard]] QString withSelectionAndOperation(QString text) const;
    void renderFileDetails();

    QPointer<QLabel> status_;
    QPointer<FileDetailsLabel> fileDetails_;
    QPointer<QLabel> previewSize_;
    QPointer<OperationNotice> notice_;
    CatalogStatusSnapshot catalog_;
    OperationStatusActivity activity_;
    QString selectionSummary_;
    QString operationStatus_;
    QString dragStatus_;
    std::optional<DragStatusMessage> dragMessage_;
    std::optional<std::uint64_t> selectedSize_;
    QString selectedColorSummary_;
    QString selectedColorDetails_;
    qulonglong pendingColorRequest_{};
    QColor muted_{QStringLiteral("#5DA9B5")};
    QColor operationAccent_{QStringLiteral("#F5A623")};
    QTimer operationStatusPulseTimer_;
    int operationStatusPulsePhase_{};
    bool technicalStatusActive_{};
};

} // namespace vove::ui
