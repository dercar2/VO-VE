#pragma once

#include <QPainter>
#include <QToolButton>

namespace vove::ui::mac {

inline constexpr int quiet_ink_alpha = 140;

inline QColor button_ink(const QToolButton &button) {
    if (button.isEnabled() && (button.isDown() || button.underMouse() ||
        (button.hasFocus() && button.window()->testAttribute(Qt::WA_KeyboardFocusChange))))
        return QColor("#ff9c26");
    auto ink = button.palette().color(QPalette::Active, QPalette::Link);
    if (!button.isEnabled()) ink.setAlpha(90);
    return ink;
}

inline void chevron(QPainter &painter, const QColor &ink, qreal size = 5) {
    painter.setPen(QPen(ink, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(QPolygonF{{size * 0.5, -size}, {-size * 0.5, 0}, {size * 0.5, size}});
}

} // namespace vove::ui::mac
