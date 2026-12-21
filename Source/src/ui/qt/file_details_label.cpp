#include "file_details_label.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QVariantAnimation>

#include <algorithm>

namespace vove::ui {
namespace {

// A child of the main window, like the catalog name reveal. No popup focus or layout changes.
class ColorDetailsPanel final : public QWidget {
  public:
    explicit ColorDetailsPanel(const QLabel &anchor)
        : QWidget(anchor.window()), rows_(anchor.accessibleDescription().split(QLatin1Char('\n'))) {
        setObjectName(QStringLiteral("colorDetailsPanel"));
        setAccessibleName(anchor.accessibleDescription());
        setAttribute(Qt::WA_NoMousePropagation);
        setFont(anchor.font());
        const auto metrics = fontMetrics();
        lineHeight_ = metrics.height() + 3;
        int longest = 0;
        for (const auto &row : rows_)
            longest = std::max(longest, metrics.horizontalAdvance(row));
        const int natural = longest + 2 * paddingX;
        const auto origin = anchor.mapTo(parentWidget(), QPoint(anchor.width(), 0));
        const int width = std::min(natural, std::max(1, parentWidget()->width() - 4));
        const int left = std::clamp(origin.x() - width, 2, std::max(2, parentWidget()->width() - width - 2));
        const int bottom = origin.y() - 2;
        int full = static_cast<int>(rows_.size()) * lineHeight_ + 2 * paddingY;
        if (natural > width) {
            // Exceptional ICC lists can exceed even the window. Keep each row intact.
            scroll_ = new QScrollBar(Qt::Horizontal, this);
            scroll_->setFocusPolicy(Qt::NoFocus);
            scroll_->setRange(0, natural - width);
            scroll_->setPageStep(width);
            scroll_->setSingleStep(metrics.height());
            const int bar = scroll_->sizeHint().height();
            scroll_->setGeometry(2, full - 1, width - 3, bar);
            full += bar;
            connect(scroll_, &QScrollBar::valueChanged, this, [this] { update(); });
        }
        setGeometry(left, bottom - 1, width, 1);
        auto *reveal = new QVariantAnimation(this);
        reveal->setDuration(180);
        reveal->setEasingCurve(QEasingCurve::OutCubic);
        reveal->setStartValue(1);
        reveal->setEndValue(full);
        connect(reveal, &QVariantAnimation::valueChanged, this, [this, bottom](const QVariant &v) {
            setGeometry(x(), bottom - v.toInt(), this->width(), v.toInt());
        });
        show();
        raise();
        reveal->start();
    }

  private:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().text());
        painter.fillRect(rect().adjusted(2, 1, -1, -1), palette().base());
        painter.fillRect(0, 0, 2, height(), QColor(255, 127, 0));
        painter.setClipRect(rect().adjusted(3, 1, -2, -1));
        painter.setPen(palette().color(QPalette::Text));
        const int offset = scroll_ ? scroll_->value() : 0;
        const int rowWidth = width() - 2 * paddingX + (scroll_ ? scroll_->maximum() : 0);
        int y = paddingY;
        for (const auto &row : rows_) {
            painter.drawText(QRect(paddingX - offset, y, rowWidth, lineHeight_),
                             Qt::AlignLeading | Qt::AlignVCenter | Qt::TextSingleLine, row);
            y += lineHeight_;
        }
    }

    static constexpr int paddingX = 10;
    static constexpr int paddingY = 6;
    const QStringList rows_;
    int lineHeight_{};
    QScrollBar *scroll_{};
};

} // namespace

FileDetailsLabel::FileDetailsLabel(QWidget *parent) : QLabel(parent) {
    setObjectName(QStringLiteral("fileDetailsStatus"));
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignRight | Qt::AlignVCenter | Qt::AlignAbsolute);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
}

void FileDetailsLabel::setDetails(const QString &summary, const QString &details) {
    const auto &description = summary.isEmpty() || details.isEmpty() ? summary : details;
    if (text() == summary && accessibleDescription() == description) return;
    dismiss();
    setText(summary);
    setAccessibleDescription(description);
}

void FileDetailsLabel::paintEvent(QPaintEvent *) {
    const auto area = contentsRect();
    QPainter painter(this);
    if (hovered_ || panel_) {
        painter.fillRect(area, QColor(255, 127, 0, 26));
        painter.fillRect(area.left(), area.bottom(), area.width(), 1, QColor(255, 127, 0, 130));
    }
    painter.setPen(palette().color(foregroundRole()));
    painter.drawText(area, static_cast<int>(alignment()) | Qt::TextSingleLine,
                     fontMetrics().elidedText(text(), Qt::ElideRight, area.width()));
}

void FileDetailsLabel::enterEvent(QEnterEvent *) {
    hovered_ = true;
    update();
}

void FileDetailsLabel::leaveEvent(QEvent *) {
    hovered_ = false;
    update();
}

void FileDetailsLabel::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton || text().isEmpty()) {
        event->ignore();
        return;
    }
    if (panel_) {
        dismiss();
    } else {
        panel_ = new ColorDetailsPanel(*this);
        qApp->installEventFilter(this);
        update();
    }
    event->accept();
}

void FileDetailsLabel::dismiss() {
    if (!panel_) return;
    qApp->removeEventFilter(this);
    panel_->hide();
    panel_->deleteLater();
    panel_.clear();
    update();
}

bool FileDetailsLabel::eventFilter(QObject *watched, QEvent *event) {
    if (!panel_) return false;
    const auto type = event->type();
    if (type == QEvent::KeyPress || type == QEvent::ShortcutOverride) {
        const bool escape = static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape;
        if (type == QEvent::KeyPress) dismiss();
        if (escape) event->accept();
        return escape;
    }
    if (type == QEvent::MouseButtonPress || type == QEvent::Wheel) {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && widget != this && widget != panel_ && !panel_->isAncestorOf(widget))
            dismiss();
    } else if ((watched == this || watched == window()) &&
               (type == QEvent::Hide || type == QEvent::Resize || type == QEvent::WindowDeactivate ||
                type == QEvent::FontChange || type == QEvent::PaletteChange)) {
        dismiss();
    }
    return false;
}

} // namespace vove::ui
