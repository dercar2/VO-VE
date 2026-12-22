#include "file_details_label.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QVariantAnimation>

#include <algorithm>

namespace vove::ui {
namespace {

constexpr int delayMs = 250;
constexpr int revealMs = 210;
constexpr int letterCount = 10;

int letterStep(const QFontMetrics &metrics) {
    return std::max(1, metrics.horizontalAdvance(QLatin1Char('W')));
}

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
    connect(&letters_, &QTimer::timeout, this, &FileDetailsLabel::advanceLetters);
}

void FileDetailsLabel::setDetails(const QString &summary, const QString &details, qulonglong pending) {
    const auto &description = summary.isEmpty() || details.isEmpty() ? summary : details;
    if (pending == pending_ && text() == summary && accessibleDescription() == description) return;
    dismiss();
    if (pending && pending != pending_) {
        stopLetters();
        if (isVisible()) letters_.start(delayMs);
    } else if (!pending) {
        if (pending_ && !glyphs_.isEmpty() && !summary.isEmpty() && summary != text()) {
            reveal_.start();
            letters_.start(16);
        } else {
            stopLetters();
        }
    }
    pending_ = pending;
    if (pending_) prefix_ = summary.isEmpty() ? QString{} : summary + QStringLiteral(": ");
    setCursor(pending_ ? Qt::ArrowCursor : Qt::PointingHandCursor);
    setText(summary);
    setAccessibleDescription(description);
    updateGeometry();
    update();
}

void FileDetailsLabel::showEvent(QShowEvent *event) {
    QLabel::showEvent(event);
    if (pending_) letters_.start(delayMs);
}

void FileDetailsLabel::hideEvent(QHideEvent *event) {
    stopLetters();
    QLabel::hideEvent(event);
}

void FileDetailsLabel::stopLetters() {
    letters_.stop();
    glyphs_.clear();
    reveal_.invalidate();
    updateGeometry();
}

void FileDetailsLabel::advanceLetters() {
    if (pending_) {
        const auto first = glyphs_.isEmpty();
        if (first) {
            glyphs_.resize(letterCount);
            letters_.setInterval(110);
        }
        auto *random = QRandomGenerator::global();
        for (int i = 0; i < letterCount; ++i) {
            if (first || random->bounded(3) == 0)
                glyphs_[i] = QLatin1Char(static_cast<char>('A' + random->bounded(26)));
        }
    } else if (!reveal_.isValid() || reveal_.elapsed() >= revealMs) {
        stopLetters();
    }
    update();
}

int FileDetailsLabel::waitingWidth() const {
    return fontMetrics().horizontalAdvance(prefix_) + letterCount * letterStep(fontMetrics());
}

QSize FileDetailsLabel::sizeHint() const {
    auto hint = QLabel::sizeHint();
    if (pending_ || reveal_.isValid()) hint.setWidth(std::max(hint.width(), waitingWidth()));
    return hint;
}

void FileDetailsLabel::paintEvent(QPaintEvent *) {
    const auto area = contentsRect();
    QPainter painter(this);
    if ((hovered_ && !pending_) || panel_) {
        painter.fillRect(area, QColor(255, 127, 0, 26));
        painter.fillRect(area.left(), area.bottom(), area.width(), 1, QColor(255, 127, 0, 130));
    }
    painter.setPen(palette().color(foregroundRole()));
    const auto metrics = fontMetrics();
    const auto label = metrics.elidedText(text(), Qt::ElideRight, area.width());
    const auto flags = static_cast<int>(alignment()) | Qt::TextSingleLine;
    if (!pending_ && !reveal_.isValid()) {
        painter.drawText(area, flags, label);
        return;
    }
    // Keep the right edge fixed. Expand only the painted line, never the layout per frame.
    const auto elapsed = reveal_.isValid() ? std::min<qint64>(revealMs, reveal_.elapsed()) : 0;
    const auto t = static_cast<double>(elapsed) / revealMs;
    const auto progress = 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t);
    const int initial = std::min(area.width(), waitingWidth());
    const int target = metrics.horizontalAdvance(label);
    const int width = initial + qRound((target - initial) * progress);
    const int left = area.right() + 1 - width;
    const int prefix = (pending_ || label.startsWith(prefix_)) ? metrics.horizontalAdvance(prefix_) : 0;
    const int split = left + prefix + qRound((width - prefix) * t);
    painter.setClipRect(area);
    if (pending_) {
        painter.drawText(QRect(left, area.top(), width, area.height()),
                         Qt::AlignAbsolute | Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                         glyphs_.isEmpty() ? label : prefix_);
    } else {
        painter.setClipRect(QRect(left, area.top(), split - left, area.height()), Qt::IntersectClip);
        painter.drawText(QRect(left, area.top(), target, area.height()), flags, label);
    }
    // Random letters are decoration only: never place them in the label or accessible text.
    painter.setClipRect(area);
    painter.setOpacity(0.38 * (1.0 - t));
    const int step = letterStep(metrics);
    for (int x = area.right() + 1 - step, i = 0; !glyphs_.isEmpty() && x >= split; x -= step, ++i)
        painter.drawText(QRect(x, area.top(), step, area.height()), Qt::AlignCenter,
                         QString(glyphs_.at(i % letterCount)));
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
    if (pending_ || event->button() != Qt::LeftButton || text().isEmpty()) {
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
