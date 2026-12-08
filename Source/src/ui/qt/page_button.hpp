#pragma once

#include <QLineEdit>
#include <QToolButton>

#include <cstdint>
#include <optional>

namespace vove::ui {

enum class AppTheme : int;
enum class PageDirection { previous, next };

class PageButton final : public QToolButton {
  public:
    PageButton(PageDirection direction, const QString &tooltip, QWidget *parent);
    void set_theme(AppTheme theme);

  protected:
    void paintEvent(QPaintEvent *event) override;

  private:
    PageDirection direction_;
    AppTheme theme_{};
};

class PageIndicator final : public QLineEdit {
  public:
    explicit PageIndicator(QWidget *parent);
    void set_page(std::uint32_t index, std::uint32_t count);
    void cancel_edit();
    [[nodiscard]] std::optional<std::uint32_t> accept_page();

  protected:
    bool event(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;

  private:
    void begin_edit();
    void fit_width();
    std::uint32_t index_{};
    std::uint32_t count_{};
};

} // namespace vove::ui
