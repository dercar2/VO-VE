#include "places_header_button.hpp"

#include <QPainter>
#include <array>

namespace vove::ui {

PlacesHeaderButton::PlacesHeaderButton(const Glyph glyph, QWidget *parent)
    : QToolButton(parent), glyph_(glyph) {
    const bool add_favorite = glyph == Glyph::add_favorite;
    setFixedSize(add_favorite ? 31 : 24, 24);
    setAutoRaise(true);
    setFocusPolicy(add_favorite ? Qt::NoFocus : Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    feedback_.setDuration(460);
    feedback_.setStartValue(1.0);
    feedback_.setEndValue(0.0);
    connect(&feedback_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(this, &QToolButton::pressed, &feedback_, &QVariantAnimation::stop);
    connect(this, &QToolButton::clicked, this, [this] { feedback_.start(); update(); });
}

void PlacesHeaderButton::set_theme(AppTheme theme) {
    theme_ = theme;
    update();
}

void PlacesHeaderButton::paintEvent(QPaintEvent *) {
    // AddFolder.ai and Copy.ai, in AppTheme order.
    struct Inks { QRgb idle, hover; };
    static constexpr std::array inks{
        Inks{0xB2B2B2, 0x5B5B5B}, Inks{0xBAAF91, 0x8EB3C1},
        Inks{0x526A70, 0x8EB3C1}, Inks{0x5B5B5B, 0xB2B2B2}};
    const auto &colors = inks.at(static_cast<std::size_t>(theme_));
    const auto keyboard_focus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
    const bool hover = isEnabled() && (underMouse() || keyboard_focus);
    QColor ink(hover ? colors.hover : colors.idle);
    if (isEnabled() && feedback_.state() == QAbstractAnimation::Running) {
        const auto amount = feedback_.currentValue().toReal();
        const auto blend = [amount](int base, int flash) { return qRound(base + (flash - base) * amount); };
        ink.setRgb(blend(ink.red(), 255), blend(ink.green(), 127), blend(ink.blue(), 0));
    }
    if (!isEnabled()) {
        ink.setAlpha(96);
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(QRectF(rect()).center());

    if (glyph_ == Glyph::add_favorite) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRect(QRectF(-7.75, -0.7, 15.5, 1.4));
        painter.drawRect(QRectF(-0.7, -7.75, 1.4, 15.5));
    } else {
        painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(-7.0, -3.0, 10, 10));
        painter.drawRect(QRectF(-3.0, -7.0, 10, 10));
    }
}

} // namespace vove::ui
