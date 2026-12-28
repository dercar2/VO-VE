#pragma once

#include <QPainter>
#include <QStyledItemDelegate>

namespace vove::ui::mac {

// Keep decoration out of the model: drawing a row must never ask Finder or
// the filesystem for an icon, especially for a disconnected mount.
class PlaceDelegate : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;

  protected:
    void initStyleOption(QStyleOptionViewItem *opt, const QModelIndex &index) const override {
        QStyledItemDelegate::initStyleOption(opt, index);
        if (parent()->objectName() != QStringLiteral("trashFavoriteView")) return;
        const auto ink = opt->palette.color(QPalette::Active, QPalette::Link);
        if (ink_ != ink) {
            ink_ = ink;
            icon_ = {};
            for (const auto mode : {QIcon::Normal, QIcon::Selected}) {
                const auto color = mode == QIcon::Selected ? QColor("#182126") : ink;
                QPixmap pixmap(36, 36);
                pixmap.setDevicePixelRatio(2);
                pixmap.fill(Qt::transparent);
                QPainter painter(&pixmap);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.translate(9, 9);
                painter.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawLine(-7, -5, 7, -5);
                painter.drawLine(-2, -7, 2, -7);
                painter.drawPolyline(QPolygonF{{-5,-3}, {-4,7}, {4,7}, {5,-3}});
                for (int x : {-1, 1}) painter.drawLine(x, -2, x, 4);
                painter.end();
                icon_.addPixmap(pixmap, mode);
            }
        }
        opt->features |= QStyleOptionViewItem::HasDecoration;
        opt->decorationSize = QSize(17, 17);
        opt->icon = icon_;
    }

  private:
    mutable QColor ink_;
    mutable QIcon icon_;
};

} // namespace vove::ui::mac
