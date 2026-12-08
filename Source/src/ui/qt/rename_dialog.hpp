#pragma once

#include <QDialog>
#include <QString>

#include <functional>

class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QToolButton;

namespace vove::ui {

class RenameDialog final : public QDialog {
  public:
    explicit RenameDialog(const QString &file_name, QWidget *parent = nullptr,
                          bool directory = false);

    [[nodiscard]] QString file_name() const;
    // Files only: -1/+1 requests a neighbour, 0 submits without closing.
    void set_step_handler(std::function<void(int)> handler);
    void set_step_availability(bool prev, bool next);
    void set_file_name(QString file_name);
    void set_pending(bool pending);
    void set_operation_error(QString error);
    void accept() override;

  private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void request_step(int direction);
    [[nodiscard]] QString validation_error() const;
    bool update_validation();

    QString originalFileName_;
    QString operationError_;
    std::function<void(int)> stepHandler_;
    bool prevAvailable_{};
    bool nextAvailable_{};
    bool pending_{};
    QLineEdit *nameEdit_{};
    QLineEdit *extensionEdit_{};
    QWidget *quickExtensions_{};
    QToolButton *prevButton_{};
    QToolButton *nextButton_{};
    QLabel *validationLabel_{};
    QDialogButtonBox *buttons_{};
};

} // namespace vove::ui
