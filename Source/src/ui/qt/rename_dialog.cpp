#include "rename_dialog.hpp"

#include "format_style.hpp"
#include "round_button_artwork.hpp"
#include "vove/fileops/file_operation.hpp"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <filesystem>
#include <string>
#include <utility>

namespace vove::ui {
namespace {

class FileStepButton final : public QToolButton {
  public:
    FileStepButton(bool next, const QString &label, QWidget *parent)
        : QToolButton(parent), next_(next) {
        setFixedSize(28, 28);
        setAutoRaise(true);
        setFocusPolicy(Qt::TabFocus); // Mouse navigation keeps the active editor.
        setAccessibleName(label);
        const QKeySequence shortcut(Qt::CTRL | (next ? Qt::Key_Right : Qt::Key_Left));
        setToolTip(QStringLiteral("%1 (%2)")
                       .arg(label, shortcut.toString(QKeySequence::NativeText)));
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        const auto colors = palette();
        const bool active = underMouse() || isDown() ||
                            (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange));
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (!isEnabled()) painter.setOpacity(0.45);
        painter.translate(width() / 2.0, height() / 2.0);
        painter.fillPath(artwork::round_button_ring(), colors.mid());
        if (next_) painter.rotate(180);
        QPainterPath arrow;
        arrow.moveTo(1.8206, -5.837);
        arrow.lineTo(1.8206, 5.837);
        arrow.lineTo(-4.0164, 0);
        arrow.closeSubpath();
        painter.fillPath(arrow, active && isEnabled() ? colors.highlight() : colors.buttonText());
    }

  private:
    bool next_;
};

QString normalized_extension(QString extension) {
    if (extension.startsWith(QLatin1Char('.'))) {
        extension.remove(0, 1);
    }
    return extension;
}

bool valid_filename(const QString &filename) {
    if (!filename.isValidUtf16()) {
        return false;
    }
    try {
#ifdef Q_OS_WIN
        // Narrow Windows paths would interpret Unicode through the process code page.
        const auto path = std::filesystem::path(filename.toStdWString());
#else
        const auto utf8 = filename.toUtf8();
        const auto path = std::filesystem::path(
            std::string(utf8.constData(), static_cast<std::size_t>(utf8.size())));
#endif
        std::string detail;
        return fileops::valid_destination_filename(path, detail);
    } catch (const std::filesystem::filesystem_error &) {
        return false;
    }
}

QHBoxLayout *extension_buttons(QLineEdit &edit, QWidget &parent) {
    auto *layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    for (const auto &extension :
         {QStringLiteral("jpg"), QStringLiteral("psd"), QStringLiteral("cdr"), QStringLiteral("ai"),
          QStringLiteral("pdf")}) {
        auto *button = new QPushButton(extension, &parent);
        button->setObjectName(QStringLiteral("renameExtensionQuick_%1").arg(extension));
        const auto color = format_color(extension, parent.palette().window().color()).name();
        button->setStyleSheet(QStringLiteral("QPushButton { color: %1; border: 1px solid %1; "
                                             "padding: 2px 7px; background: transparent; } "
                                             "QPushButton:hover { background: %1; color: white; }")
                                  .arg(color));
        QObject::connect(button, &QPushButton::clicked, &edit,
                         [&edit, extension] { edit.setText(extension); });
        layout->addWidget(button);
    }
    layout->addStretch(1);
    return layout;
}

} // namespace

RenameDialog::RenameDialog(const QString &file_name, QWidget *parent, const bool directory)
    : QDialog(parent), originalFileName_(file_name) {
    setObjectName(QStringLiteral("renameDialog"));
    setWindowTitle(QCoreApplication::translate("RenameDialog", "Rename"));

    auto *root = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    nameEdit_ = new QLineEdit(file_name, this);
    nameEdit_->setObjectName(QStringLiteral("renameName"));
    const auto name_label = QCoreApplication::translate("RenameDialog", "Name");
    nameEdit_->setAccessibleName(name_label);
    form->addRow(name_label, nameEdit_);

    if (!directory) {
        extensionEdit_ = new QLineEdit(this);
        extensionEdit_->setObjectName(QStringLiteral("renameExtension"));
        const auto extension_label = QCoreApplication::translate("RenameDialog", "Extension");
        extensionEdit_->setAccessibleName(extension_label);
        form->addRow(extension_label, extensionEdit_);
        quickExtensions_ = new QWidget(this);
        quickExtensions_->setLayout(extension_buttons(*extensionEdit_, *quickExtensions_));
        form->addRow(QString{}, quickExtensions_);
    }
    root->addLayout(form);

    validationLabel_ = new QLabel(this);
    validationLabel_->setObjectName(QStringLiteral("renameValidation"));
    validationLabel_->setTextFormat(Qt::PlainText);
    validationLabel_->setWordWrap(true);
    root->addWidget(validationLabel_);

    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    buttons_->setObjectName(QStringLiteral("renameButtons"));
    buttons_->button(QDialogButtonBox::Ok)
        ->setText(QCoreApplication::translate("RenameDialog", "Rename"));
    buttons_->button(QDialogButtonBox::Ok)->setDefault(true);
    connect(buttons_, &QDialogButtonBox::accepted, this, &RenameDialog::accept);
    auto *cancel_box = buttons_;
    if (directory) {
        root->addWidget(buttons_);
    } else {
        auto *actions = new QHBoxLayout;
        actions->setSpacing(10);
        auto *group = new QWidget(this);
        group->setLayoutDirection(Qt::LeftToRight); // Keep physical order in sync with shortcuts.
        auto *submit = new QHBoxLayout(group);
        submit->setContentsMargins(0, 0, 0, 0);
        submit->setSpacing(2);
        prevButton_ = new FileStepButton(
            false, QCoreApplication::translate("RenameDialog", "Previous file"), group);
        nextButton_ = new FileStepButton(
            true, QCoreApplication::translate("RenameDialog", "Next file"), group);
        prevButton_->setObjectName(QStringLiteral("renamePrevious"));
        nextButton_->setObjectName(QStringLiteral("renameNext"));
        submit->addWidget(prevButton_);
        submit->addWidget(buttons_);
        submit->addWidget(nextButton_);
        prevButton_->hide();
        nextButton_->hide();
        cancel_box = new QDialogButtonBox(this);
        cancel_box->setObjectName(QStringLiteral("renameCancelButtons"));
        actions->addStretch();
        actions->addWidget(group);
        actions->addWidget(cancel_box);
        root->addLayout(actions);
        connect(prevButton_, &QToolButton::clicked, this, [this] { request_step(-1); });
        connect(nextButton_, &QToolButton::clicked, this, [this] { request_step(1); });
    }
    cancel_box->addButton(QDialogButtonBox::Cancel)
        ->setText(QCoreApplication::translate("RenameDialog", "Cancel"));
    connect(cancel_box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    if (!directory) {
        installEventFilter(this);
        for (auto *widget : findChildren<QWidget *>()) {
            if (widget->focusPolicy() != Qt::NoFocus) widget->installEventFilter(this);
        }
    }

    const auto edited = [this] {
        operationError_.clear();
        update_validation();
    };
    connect(nameEdit_, &QLineEdit::textChanged, this, edited);
    if (extensionEdit_) {
        connect(extensionEdit_, &QLineEdit::textChanged, this, edited);
        setTabOrder(nameEdit_, extensionEdit_);
        set_file_name(file_name);
    } else {
        update_validation();
    }
    nameEdit_->setFocus(Qt::OtherFocusReason);
    nameEdit_->selectAll();
    resize(400, sizeHint().height());
}

void RenameDialog::set_step_handler(std::function<void(int)> handler) {
    if (!extensionEdit_) return;
    stepHandler_ = std::move(handler);
    prevButton_->setVisible(static_cast<bool>(stepHandler_));
    nextButton_->setVisible(static_cast<bool>(stepHandler_));
    update_validation();
}

void RenameDialog::set_step_availability(const bool prev, const bool next) {
    if (!extensionEdit_) return;
    prevAvailable_ = prev;
    nextAvailable_ = next;
    update_validation();
}

void RenameDialog::set_file_name(QString file_name) {
    if (!extensionEdit_) return;
    originalFileName_ = std::move(file_name);
    const auto dot = originalFileName_.lastIndexOf(QLatin1Char('.'));
    const bool split = dot > 0 && dot + 1 < originalFileName_.size();
    const QSignalBlocker name_blocker(nameEdit_), extension_blocker(extensionEdit_);
    nameEdit_->setText(split ? originalFileName_.left(dot) : originalFileName_);
    extensionEdit_->setText(split ? originalFileName_.mid(dot + 1) : QString{});
    (focusWidget() == extensionEdit_ ? extensionEdit_ : nameEdit_)->selectAll();
    operationError_.clear();
    update_validation();
}

void RenameDialog::set_pending(const bool pending) {
    if (!extensionEdit_) return;
    pending_ = pending;
    nameEdit_->setReadOnly(pending);
    extensionEdit_->setReadOnly(pending);
    quickExtensions_->setEnabled(!pending);
    update_validation();
}

void RenameDialog::set_operation_error(QString error) {
    if (!extensionEdit_) return;
    operationError_ = std::move(error);
    update_validation();
}

bool RenameDialog::eventFilter(QObject *watched, QEvent *event) {
    if (stepHandler_ && (event->type() == QEvent::ShortcutOverride ||
                         event->type() == QEvent::KeyPress)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->modifiers() == Qt::ControlModifier &&
            (key->key() == Qt::Key_Left || key->key() == Qt::Key_Right)) {
            event->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat()) {
                request_step(key->key() == Qt::Key_Left ? -1 : 1);
            }
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void RenameDialog::request_step(const int direction) {
    if (!(direction < 0 ? prevButton_ : nextButton_)->isEnabled() || !stepHandler_) return;
    const auto handler = stepHandler_;
    handler(direction);
}

QString RenameDialog::file_name() const {
    if (!extensionEdit_) {
        return nameEdit_->text();
    }
    const auto extension = normalized_extension(extensionEdit_->text());
    return extension.isEmpty() ? nameEdit_->text()
                               : nameEdit_->text() + QLatin1Char('.') + extension;
}

QString RenameDialog::validation_error() const {
    const auto name = nameEdit_->text();
    if (name.isEmpty()) {
        return extensionEdit_ ? QCoreApplication::translate("RenameDialog", "Enter a file name")
                              : QCoreApplication::translate("RenameDialog", "Enter a folder name");
    }
    if (extensionEdit_) {
        const auto extension = normalized_extension(extensionEdit_->text());
        if ((!extensionEdit_->text().isEmpty() && extension.isEmpty()) ||
            extension.contains(QLatin1Char('.'))) {
            return QCoreApplication::translate("RenameDialog", "Enter a single extension");
        }
    }
    const auto candidate = file_name();
    if (name == QStringLiteral(".") || name == QStringLiteral("..") ||
        !valid_filename(candidate)) {
        return extensionEdit_
                   ? QCoreApplication::translate("RenameDialog", "Enter a valid file name")
                   : QCoreApplication::translate("RenameDialog", "Enter a valid folder name");
    }
    return {};
}

bool RenameDialog::update_validation() {
    const auto error = validation_error();
    validationLabel_->setText(error.isEmpty() ? operationError_ : error);
    const bool ready = !pending_ && error.isEmpty();
    if (extensionEdit_) {
        prevButton_->setEnabled(ready && stepHandler_ && prevAvailable_);
        nextButton_->setEnabled(ready && stepHandler_ && nextAvailable_);
    }
    const auto acceptable = ready && file_name() != originalFileName_;
    buttons_->button(QDialogButtonBox::Ok)->setEnabled(acceptable);
    return acceptable;
}

void RenameDialog::accept() {
    if (!update_validation()) return;
    if (const auto handler = stepHandler_) {
        handler(0);
    } else {
        QDialog::accept();
    }
}

} // namespace vove::ui
