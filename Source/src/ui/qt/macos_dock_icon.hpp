#pragma once

#include <QImage>
#include <QPainter>

namespace vove::ui {

// Optical insets of the bitmap icons in the Sequoia Dock. The small
// representations are slightly larger relative to the canvas.
inline QImage macos_dock_image(const QImage &artwork, int size) {
    if (artwork.isNull() || artwork.width() != artwork.height()) return {};
    int inset;
    switch (size) {
    case 16: inset = 1; break;
    case 32: inset = 2; break;
    case 64: inset = 6; break;
    case 128: inset = 12; break;
    case 256: inset = 25; break;
    case 512: inset = 50; break;
    case 1024: inset = 100; break;
    default: return {};
    }
    QImage result(size, size, QImage::Format_ARGB32_Premultiplied);
    result.fill(Qt::transparent);
    const auto side = size - 2 * inset;
    QPainter painter(&result);
    painter.drawImage(inset, inset, artwork.scaled(side, side, Qt::KeepAspectRatio,
                                                   Qt::SmoothTransformation));
    painter.end();
    return result;
}

} // namespace vove::ui
