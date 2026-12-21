#pragma once

#include <QLabel>
#include <QPointer>

namespace vove::ui {

class FileDetailsLabel final : public QLabel {
  public:
    explicit FileDetailsLabel(QWidget *parent = nullptr);
    void setDetails(const QString &summary, const QString &details);
    QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }

  protected:
    void paintEvent(QPaintEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

  private:
    void dismiss();
    QPointer<QWidget> panel_;
    bool hovered_{};
};

} // namespace vove::ui
