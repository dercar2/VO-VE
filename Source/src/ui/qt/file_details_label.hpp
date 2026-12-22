#pragma once

#include <QElapsedTimer>
#include <QLabel>
#include <QPointer>
#include <QTimer>

namespace vove::ui {

class FileDetailsLabel final : public QLabel {
  public:
    explicit FileDetailsLabel(QWidget *parent = nullptr);
    void setDetails(const QString &summary, const QString &details, qulonglong pending = 0);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {0, QLabel::minimumSizeHint().height()}; }

  protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void enterEvent(QEnterEvent *) override;
    void leaveEvent(QEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

  private:
    void dismiss();
    void advanceLetters();
    void stopLetters();
    int waitingWidth() const;
    QTimer letters_;
    QElapsedTimer reveal_;
    QString prefix_;
    QString glyphs_;
    qulonglong pending_{};
    QPointer<QWidget> panel_;
    bool hovered_{};
};

} // namespace vove::ui
