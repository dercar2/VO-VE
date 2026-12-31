#include "page_button.hpp"
#ifdef Q_OS_MACOS
#include "macos_artwork.hpp"
#endif

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>

namespace vove::ui {
namespace {

struct Inks {
    QRgb fill;
    QRgb ring;
    QRgb arrow;
};

// RGB fills and vector dimensions from the author's page-navigation artwork.
constexpr std::array inks{Inks{qRgb(178, 178, 178), qRgb(91, 91, 91), qRgb(242, 242, 242)},
                          Inks{qRgb(0, 50, 68), qRgb(82, 106, 112), qRgb(241, 228, 187)},
                          Inks{qRgb(91, 169, 179), qRgb(235, 200, 160), qRgb(241, 228, 187)},
                          Inks{qRgb(91, 91, 91), qRgb(178, 178, 178), qRgb(178, 178, 178)}};

const QPainterPath &disc() {
    static const auto path = [] {
        QPainterPath result;
        result.moveTo(-10, 0);
        result.cubicTo(-10, -5.523, -5.523, -10, 0, -10);
        result.cubicTo(5.523, -10, 10, -5.523, 10, 0);
        result.cubicTo(10, 5.523, 5.523, 10, 0, 10);
        result.cubicTo(-5.523, 10, -10, 5.523, -10, 0);
        result.closeSubpath();
        return result;
    }();
    return path;
}

} // namespace

PageButton::PageButton(const PageDirection direction, const QString &tooltip, QWidget *parent)
    : QToolButton(parent), direction_(direction) {
    setFixedSize(28, 28);
    setAutoRaise(true);
    setFocusPolicy(Qt::StrongFocus);
    setToolTip(tooltip);
    setAccessibleName(tooltip);
}

void PageButton::set_theme(const AppTheme theme) {
    theme_ = theme;
    update();
}

void PageButton::paintEvent(QPaintEvent *) {
    const auto colors = inks.at(static_cast<std::size_t>(theme_));
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(width() / 2.0, height() / 2.0);
    if (!isEnabled()) {
        painter.setOpacity(0.4);
    }
#ifdef Q_OS_MACOS
    if ((direction_ == PageDirection::next) != isRightToLeft()) painter.rotate(180);
    mac::chevron(painter, mac::button_ink(*this), 4);
    return;
#endif
    painter.setPen(QPen(QColor(colors.ring), static_cast<int>(theme_) == 1 ? 1.417 : 1.0));
    painter.setBrush(QColor(colors.fill));
    painter.drawPath(disc());
    if ((direction_ == PageDirection::next) != isRightToLeft()) {
        painter.rotate(180);
    }
    QPainterPath arrow;
    arrow.moveTo(1.8204, -5.837);
    arrow.lineTo(1.8204, 5.837);
    arrow.lineTo(-4.0166, 0);
    arrow.closeSubpath();
    painter.fillPath(arrow, QColor(colors.arrow));
    if (isEnabled() && (underMouse() || isDown() ||
                        (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)))) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(QStringLiteral("#F5A623")), 1.4, Qt::SolidLine));
        painter.drawEllipse(QRectF(-12.5, -12.5, 25, 25));
    }
}

PageIndicator::PageIndicator(QWidget *parent) : QLineEdit(parent) {
    setObjectName(QStringLiteral("pageIndicator"));
    setAlignment(Qt::AlignCenter);
    setLayoutDirection(Qt::LeftToRight);
    setContextMenuPolicy(Qt::PreventContextMenu);
    setInputMethodHints(Qt::ImhDigitsOnly);
    setStyleSheet(QStringLiteral(
        "QLineEdit { background: transparent; padding: 0 3px; border: 1px solid transparent;"
        " border-radius: 4px; min-height: 0; }"
        "QLineEdit:hover, QLineEdit:focus { border-color: #F5A623; }"));
    cancel_edit();
    fit_width();
}

void PageIndicator::set_page(const std::uint32_t index, const std::uint32_t count) {
    if (index == index_ && count == count_) return;
    const auto count_changed = count_ != count;
    index_ = index;
    count_ = count;
    cancel_edit();
    if (count_changed) fit_width();
}

void PageIndicator::fit_width() {
    const auto digits = std::max<qsizetype>(4, QString::number(count_).size());
    const auto metrics = fontMetrics();
    int widest_digit{};
    for (const auto digit : QStringLiteral("0123456789"))
        widest_digit = std::max(widest_digit, metrics.horizontalAdvance(digit));
    setFixedSize(static_cast<int>(2 * digits) * widest_digit +
                     metrics.horizontalAdvance(QStringLiteral(" / ")) + 12,
                 std::max(22, metrics.height() + 4));
}

void PageIndicator::cancel_edit() {
    setReadOnly(true);
    setCursor(Qt::PointingHandCursor);
    setText(count_ > 1 ? QStringLiteral("%1 / %2").arg(index_ + 1U).arg(count_) : QString{});
    deselect();
}

void PageIndicator::begin_edit() {
    if (count_ < 2) return;
    setReadOnly(false);
    setCursor(Qt::IBeamCursor);
    setText(QString::number(index_ + 1U));
    selectAll();
}

std::optional<std::uint32_t> PageIndicator::accept_page() {
    if (isReadOnly()) return std::nullopt;
    std::uint64_t requested{};
    for (const auto digit : text().trimmed()) {
        if (!digit.isDigit()) {
            selectAll();
            return std::nullopt;
        }
        requested = requested * 10U + static_cast<unsigned>(digit.digitValue());
        if (requested > count_) {
            selectAll();
            return std::nullopt;
        }
    }
    if (requested == 0) {
        selectAll();
        return std::nullopt;
    }
    cancel_edit();
    return static_cast<std::uint32_t>(requested - 1U);
}

bool PageIndicator::event(QEvent *event) {
    if (event->type() == QEvent::ShortcutOverride) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape && (!isReadOnly() || key->isAutoRepeat())) {
            event->accept();
            return true;
        }
    }
    return QLineEdit::event(event);
}

void PageIndicator::changeEvent(QEvent *event) {
    QLineEdit::changeEvent(event);
    if (event->type() == QEvent::FontChange) fit_width();
}

void PageIndicator::focusOutEvent(QFocusEvent *event) {
    if (!isReadOnly()) cancel_edit();
    QLineEdit::focusOutEvent(event);
}

void PageIndicator::keyPressEvent(QKeyEvent *event) {
    const auto enter = event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter;
    if (enter && isReadOnly()) begin_edit();
    else if (event->key() == Qt::Key_Escape && (!isReadOnly() || event->isAutoRepeat())) {
        if (!isReadOnly()) cancel_edit();
    }
    else {
        QLineEdit::keyPressEvent(event);
        return;
    }
    event->accept();
}

void PageIndicator::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && isReadOnly() && count_ > 1) {
        setFocus(Qt::MouseFocusReason);
        begin_edit();
        event->accept();
        return;
    }
    QLineEdit::mousePressEvent(event);
}

} // namespace vove::ui
