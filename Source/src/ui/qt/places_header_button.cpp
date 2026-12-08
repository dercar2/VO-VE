#include "places_header_button.hpp"

#include <QPainter>
#include <QPolygonF>

namespace vove::ui {

PlacesHeaderButton::PlacesHeaderButton(const Glyph glyph, QWidget *parent)
    : QToolButton(parent), glyph_(glyph) {
    const bool add_favorite = glyph == Glyph::add_favorite;
    setFixedSize(add_favorite ? 31 : 24, 24);
    setAutoRaise(true);
    setFocusPolicy(add_favorite ? Qt::NoFocus : Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
}

void PlacesHeaderButton::paintEvent(QPaintEvent *) {
    constexpr auto passive_ink = QRgb{0xFFB2B2B2U};
    constexpr auto active_ink = QRgb{0xFF5BA9B3U};
    constexpr auto active_frame = QRgb{0xFFFF7F00U};
    constexpr qreal line_width = 2.0;

    const auto keyboard_focus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
    const auto active = isEnabled() && (underMouse() || isDown() || keyboard_focus);
    auto ink = QColor::fromRgba(active ? active_ink : passive_ink);
    if (!isEnabled()) {
        ink.setAlpha(96);
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(QRectF(rect()).center());
    if (active) {
        painter.setPen(QPen(QColor::fromRgba(active_frame), line_width));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(QRectF(-9.5, -9.5, 19.0, 19.0), 4.0, 4.0);
    }

    if (glyph_ == Glyph::add_favorite) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRect(QRectF(-8.0, -line_width / 2, 16.0, line_width));
        painter.drawRect(QRectF(-line_width / 2, -8.0, line_width, 16.0));
    } else {
        painter.setPen(QPen(ink, line_width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(QPolygonF{QPointF(-7, 3), QPointF(-7, -7), QPointF(3, -7)});
        painter.drawRoundedRect(QRectF(-3, -3, 10, 10), 1.5, 1.5);
    }
}

} // namespace vove::ui
