#include "directory_item_delegate.hpp"

#include "directory_list_model.hpp"
#include "format_style.hpp"
#include "external_component_detection.hpp"
#include "vove/core/directory_entry.hpp"
#include "vove/preview/helper_protocol.hpp"

#include <QAbstractItemView>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHelpEvent>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTimer>
#include <QToolTip>
#include <QVariantAnimation>

#include <algorithm>
#include <array>

namespace vove::ui {

static constexpr int captionAlignment = Qt::AlignLeading | Qt::AlignVCenter;

// Window child, not a popup: a long caption may cross the grid edge without taking input.
class DirectoryItemDelegate::CatalogNameTip final : public QWidget {
  public:
    CatalogNameTip(QAbstractItemView &view, DirectoryItemDelegate &delegate)
        : QWidget(view.window()), view_(&view), delegate_(&delegate) {
        setObjectName(QStringLiteral("catalogNameTip"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        hide();
        reveal_.setDuration(180);
        reveal_.setEasingCurve(QEasingCurve::OutCubic);
        connect(&reveal_, &QVariantAnimation::valueChanged, this, [this](const QVariant &width) {
            setGeometry(revealX(width.toInt()), y(), width.toInt(), height());
        });
        connect(&pathPan_, &QVariantAnimation::valueChanged, this, [this] { update(); });
        gap_.setSingleShot(true);
        gap_.setInterval(150);
        connect(&gap_, &QTimer::timeout, this, &CatalogNameTip::reset);
        connect(view.verticalScrollBar(), &QScrollBar::valueChanged, this, &CatalogNameTip::reset);
        connect(view.horizontalScrollBar(), &QScrollBar::valueChanged, this, &CatalogNameTip::reset);
        connect(view.model(), &QAbstractItemModel::modelAboutToBeReset, this, &CatalogNameTip::reset);
        connect(view.model(), &QAbstractItemModel::layoutAboutToBeChanged, this, &CatalogNameTip::reset);
        connect(view.model(), &QAbstractItemModel::rowsAboutToBeRemoved, this, &CatalogNameTip::reset);
        connect(&view, &QObject::destroyed, this, &QObject::deleteLater);
        view.viewport()->installEventFilter(this);
        view.window()->installEventFilter(this);
    }

    void present(const QModelIndex &index) {
        if (!view_ || !delegate_ || (isVisible() && current_ == index)) return;
        const auto text = index.data(Qt::DisplayRole).toString();
        if (text.isEmpty() || index.data(Qt::ToolTipRole).toString() != text) {
            reset();
            return;
        }
        const bool animate = !isVisible() && (!gap_.isActive() || current_ == index);
        gap_.stop();
        reveal_.stop();
        pathPan_.stop();
        current_ = index;
        QStyleOptionViewItem option;
        option.initFrom(view_);
        option.font = view_->font();
        option.rect = view_->visualRect(index);
        const auto caption = delegate_->name_rect(option, index);
        const auto anchor = view_->viewport()->mapTo(parentWidget(), caption.topLeft());
        const bool directory = index.data(DirectoryListModel::EntryKindRole).toInt() ==
                               static_cast<int>(core::EntryKind::directory);
        ink_ = delegate_->caption_color(directory);
        setFont(option.font);
        setPalette(option.palette);
        setAccessibleName(text);
        const auto path = delegate_->searchPathsVisible_
            ? QDir::toNativeSeparators(index.data(DirectoryListModel::EntryPathRole).toString())
            : QString{};
        setAccessibleDescription(path);
        // Keep the grid's text box (including its vertical centering) inside the frame.
        constexpr QPoint inset(5, 2);
        const auto origin = anchor - inset;
        anchorX_ = origin.x();
        const int maxWidth = parentWidget()->width() - 2 * inset.x() - 2;
        const int room = std::max(1, maxWidth - (path.isEmpty() ? anchorX_ : 0));
        const QFontMetrics metrics(option.font);
        const int natural = metrics.horizontalAdvance(text) + 2;
        textRect_ = QRect(inset, QSize(natural, caption.height()));
        flags_ = captionAlignment;
        pathRect_ = {};
        if (!path.isEmpty()) {
            pathFont_ = option.font;
            if (pathFont_.pointSizeF() > 0)
                pathFont_.setPointSizeF(pathFont_.pointSizeF() * 0.9);
            else
                pathFont_.setPixelSize(std::max(1, qRound(pathFont_.pixelSize() * 0.9)));
            const QFontMetrics pathMetrics(pathFont_);
            pathRect_ = QRect(inset.x(), dividerY() + 1 + pathPadding,
                              pathMetrics.horizontalAdvance(path) + 2, pathMetrics.height() + 2);
            flags_ |= Qt::TextSingleLine;
        } else if (natural > room) {
            textRect_.setWidth(room);
            flags_ |= Qt::TextWrapAnywhere;
            const int wrapped = metrics.boundingRect(textRect_, flags_, text).height();
            textRect_.setHeight(caption.height() + std::max(0, wrapped - metrics.height()));
        }
        const int full = std::min(room, std::max(textRect_.width(), pathRect_.width())) + 2 * inset.x();
        const int high = pathRect_.isEmpty() ? textRect_.bottom() + 1 + inset.y()
                                             : pathRect_.bottom() + 1 + pathPadding;
        int start = full;
        if (animate) {
            const auto base = directory ? text : QFileInfo(text).completeBaseName();
            start = std::min({full, caption.width() + 2 * inset.x(),
                              inset.x() + metrics.horizontalAdvance(base) + 2});
        }
        const int top = std::clamp(origin.y(), 0, std::max(0, parentWidget()->height() - high));
        setGeometry(revealX(start), top, start, high);
        show();
        raise();
        update();
        if (animate) {
            reveal_.setStartValue(start);
            reveal_.setEndValue(full);
            reveal_.start();
        }
        // An address wider than the whole window gets one readable pass, not a third row.
        const int overflow = pathRect_.width() - room;
        if (overflow > 0) {
            constexpr int pauseMs = 850;
            const int duration = pauseMs + overflow * 10;
            pathPan_.setDuration(duration);
            pathPan_.setKeyValues({{0, 0}, {qreal(pauseMs) / duration, 0}, {1, overflow}});
            pathPan_.start();
        }
    }

  private:
    int revealX(int width) const {
        // Grow right from the caption, then slide left only at the window edge.
        return pathRect_.isEmpty() ? anchorX_
            : std::max(0, std::min(anchorX_, parentWidget()->width() - width - 2));
    }

    void reset() {
        gap_.stop();
        reveal_.stop();
        pathPan_.stop();
        current_ = QPersistentModelIndex{};
        hide();
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        if ((!isVisible() && !gap_.isActive()) || !view_) return false;
        const auto type = event->type();
        if (watched == view_->viewport() && type == QEvent::MouseMove) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            const auto index = view_->indexAt(mouse->pos());
            if (mouse->buttons() != Qt::NoButton) {
                reset();
            } else if (index.isValid()) {
                present(index);
            } else if (isVisible()) {
                // Crossing the spacing between adjacent tiles is still one hover.
                hide();
                reveal_.stop();
                pathPan_.stop();
                gap_.start();
            }
        } else if (type == QEvent::Leave || type == QEvent::Hide || type == QEvent::Resize ||
                   type == QEvent::WindowDeactivate || type == QEvent::MouseButtonPress ||
                   type == QEvent::KeyPress || type == QEvent::Wheel || type == QEvent::DragEnter) {
            reset();
        }
        return false;
    }

    int dividerY() const { return textRect_.bottom() + 1 + textRect_.top(); }

    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), palette().text());
        painter.fillRect(rect().adjusted(accentWidth, 1, -1, -1), palette().base());
        painter.setPen(ink_);
        const int limit = std::max(1, parentWidget()->width() - 2 * textRect_.left() - 2);
        if (textRect_.width() > limit && !pathRect_.isEmpty()) {
            painter.save();
            painter.translate(textRect_.topLeft());
            painter.scale(qreal(limit) / textRect_.width(), 1);
            painter.drawText(QRect(QPoint(), textRect_.size()), flags_, accessibleName());
            painter.restore();
        } else {
            painter.drawText(textRect_, flags_, accessibleName());
        }
        const int split = pathRect_.isEmpty() ? height() : dividerY() + 1;
        painter.fillRect(0, 0, accentWidth, split, QColor(255, 127, 0));
        if (!pathRect_.isEmpty()) {
            auto rule = palette().text().color();
            rule.setAlpha(42);
            painter.fillRect(accentWidth, dividerY(), width() - accentWidth - 1, 1, rule);
            painter.fillRect(0, split, accentWidth, height() - split, QColor("#5BA9B3"));
            painter.setFont(pathFont_);
            painter.setPen(palette().text().color());
            painter.setClipRect(rect().adjusted(pathRect_.left(), 0, -pathRect_.left(), 0));
            const int offset = pathRect_.width() > limit ? pathPan_.currentValue().toInt() : 0;
            painter.drawText(pathRect_.translated(-offset, 0), flags_, accessibleDescription());
        }
    }

    static constexpr int accentWidth = 2;
    static constexpr int pathPadding = 5;
    int flags_ = captionAlignment;
    QColor ink_;
    QPointer<QAbstractItemView> view_;
    QPointer<DirectoryItemDelegate> delegate_;
    QPersistentModelIndex current_;
    QTimer gap_;
    QVariantAnimation reveal_{this};
    QVariantAnimation pathPan_{this};
    int anchorX_{};
    QRect textRect_;
    QRect pathRect_;
    QFont pathFont_;
};

bool DirectoryItemDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view,
                                      const QStyleOptionViewItem &option, const QModelIndex &index) {
    if (event->type() != QEvent::ToolTip || !index.isValid() ||
        index.data(Qt::ToolTipRole) != index.data(Qt::DisplayRole)) {
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }
    if (!nameTip_) {
        view->setMouseTracking(true);
        nameTip_ = new CatalogNameTip(*view, *this);
    }
    QToolTip::hideText();
    nameTip_->present(index);
    return true;
}

DirectoryItemDelegate::DirectoryItemDelegate(QObject *parent) : QStyledItemDelegate(parent) {}

void DirectoryItemDelegate::set_thumbnail_extent(const int extent) {
    extent_ = std::clamp(extent, 64, 320);
}

int DirectoryItemDelegate::thumbnail_extent() const noexcept {
    return extent_;
}

void DirectoryItemDelegate::set_placeholder_theme(const AppTheme theme) {
    const std::array names{"north", "vanilla", "breeze", "twilight"};
    const auto name = QString::fromLatin1(names.at(static_cast<std::size_t>(theme)));
    folderPlaceholder_.load(QStringLiteral(":/artwork/empty-folder-%1.png").arg(name));
    filePlaceholder_.load(QStringLiteral(":/artwork/empty-file-%1.png").arg(name));
}

void DirectoryItemDelegate::set_folder_colors(const QColor &frame, const QColor &text) {
    folderFrameColor_ = frame;
    folderTextColor_ = text;
}

void DirectoryItemDelegate::set_file_label_colors(const QColor &text, const QColor &page_background,
                                                  const QColor &page_text,
                                                  const QColor &page_border) {
    fileTextColor_ = text;
    pageBackgroundColor_ = page_background;
    pageTextColor_ = page_text;
    pageBorderColor_ = page_border;
}

QRect DirectoryItemDelegate::thumbnail_rect(const QStyleOptionViewItem &option) const {
    return {option.rect.x() + 16, option.rect.y() + 8, extent_, std::max(48, extent_ * 3 / 4)};
}

QRect DirectoryItemDelegate::page_badge_rect(const QStyleOptionViewItem &option,
                                             const QModelIndex &index) const {
    const auto page_count = index.data(DirectoryListModel::PageCountRole).toULongLong();
    if (page_count <= 1 || index.data(DirectoryListModel::EntryKindRole).toInt() ==
                               static_cast<int>(core::EntryKind::directory)) {
        return {};
    }
    auto count_font = option.font;
    if (count_font.pointSizeF() > 0) {
        count_font.setPointSizeF(count_font.pointSizeF() * 0.9);
    } else {
        count_font.setPixelSize(std::max(1, qRound(count_font.pixelSize() * 0.9)));
    }
    const auto text = QString::number(page_count);
    const auto thumbnail = thumbnail_rect(option);
    const auto height = std::min(QFontMetrics(option.font).height() + 2, extent_ / 2);
    const auto width =
        text.size() == 1
            ? height
            : std::min(
                  extent_ / 2,
                  std::max(height,
                           qCeil(QFontMetricsF(count_font).tightBoundingRect(text).width()) + 4));
    const QRect bounds(thumbnail.left(), thumbnail.bottom() + 9, extent_, height);
    const QRect badge(bounds.right() - width + 1, bounds.top(), width, height);
    return QStyle::visualRect(option.direction, bounds, badge);
}

QRect DirectoryItemDelegate::name_rect(const QStyleOptionViewItem &option,
                                       const QModelIndex &index) const {
    return caption_rect(option, page_badge_rect(option, index));
}

QRect DirectoryItemDelegate::caption_rect(const QStyleOptionViewItem &option,
                                          const QRect &badge) const {
    const auto thumbnail = thumbnail_rect(option);
    const QRect bounds(thumbnail.left(), thumbnail.bottom() + 9, extent_,
                       QFontMetrics(option.font).height() + 2);
    auto name = bounds;
    if (!badge.isEmpty()) {
        name.setWidth(std::max(0, extent_ - badge.width() - 8));
    }
    return QStyle::visualRect(option.direction, bounds, name);
}

QRegion DirectoryItemDelegate::item_hit_region(const QStyleOptionViewItem &option,
                                               const QModelIndex &index) const {
    const auto thumbnail = thumbnail_rect(option);
    const auto badge = page_badge_rect(option, index);
    const auto name = caption_rect(option, badge);
    QRegion hit(thumbnail);
    hit += name;
    hit += badge;
    const auto directory = index.data(DirectoryListModel::EntryKindRole).toInt() ==
                           static_cast<int>(core::EntryKind::directory);
    if (!directory && !QFileInfo(index.data(Qt::DisplayRole).toString()).suffix().isEmpty()) {
        hit += QRect(thumbnail.left(), name.bottom() + 1, extent_,
                     QFontMetrics(option.font).height() + 2);
    }
    return hit;
}

void DirectoryItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                  const QModelIndex &index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setLayoutDirection(option.direction);

    const bool selected = option.state.testFlag(QStyle::State_Selected);
    painter->fillRect(option.rect, option.palette.base());

    const bool directory = index.data(DirectoryListModel::EntryKindRole).toInt() ==
                           static_cast<int>(core::EntryKind::directory);
    const auto thumbnail = thumbnail_rect(option);
    if (selected) {
        painter->fillRect(thumbnail, option.palette.alternateBase());
    }

    const auto image = index.data(DirectoryListModel::ThumbnailRole).value<QImage>();
    const auto raw_preview_status = index.data(DirectoryListModel::PreviewStatusRole).toInt();
    const auto status = static_cast<preview::helper_protocol::ResponseStatus>(raw_preview_status);
    if (!image.isNull()) {
        const auto size = image.size().scaled(thumbnail.size(), Qt::KeepAspectRatio);
        const QRect image_rect(thumbnail.center() - QPoint(size.width() / 2, size.height() / 2), size);
        // Folder mosaics already contain a white canvas for each individual artwork.
        if (!directory) {
            painter->fillRect(image_rect, Qt::white);
        }
        painter->drawImage(image_rect, image);
    } else {
        if (!directory &&
            (status == preview::helper_protocol::ResponseStatus::ghostscript_required ||
             status == preview::helper_protocol::ResponseStatus::embedded_preview_unavailable)) {
            auto message_font = option.font;
            message_font.setBold(true);
            painter->setFont(message_font);
            painter->setPen(option.palette.text().color());
            QString message;
            if (status == preview::helper_protocol::ResponseStatus::ghostscript_required) {
                message = ghostscript_available()
                              ? QCoreApplication::translate("DirectoryItemDelegate",
                                                            "Ghostscript\nrequired")
                              : QCoreApplication::translate("DirectoryItemDelegate",
                                                            "Ghostscript\nnot installed");
            } else {
                message =
                    QCoreApplication::translate("DirectoryItemDelegate", "No embedded\npreview");
            }
            painter->drawText(thumbnail.adjusted(10, 10, -10, -10),
                              Qt::AlignCenter | Qt::TextWordWrap, message);
        } else {
            const auto &placeholder = directory ? folderPlaceholder_ : filePlaceholder_;
            if (!placeholder.isNull()) {
                painter->drawImage(thumbnail, placeholder);
            }
        }
    }

    if (!image.isNull() &&
        (status == preview::helper_protocol::ResponseStatus::success_offline_cached ||
         raw_preview_status == DirectoryListModel::VerificationPendingStatus)) {
        const auto text =
            raw_preview_status == DirectoryListModel::VerificationPendingStatus
                ? QCoreApplication::translate("DirectoryItemDelegate", "Checking...")
                : QCoreApplication::translate("DirectoryItemDelegate", "Cached - offline");
        auto offline_font = option.font;
        offline_font.setBold(true);
        offline_font.setPointSize(std::max(7, offline_font.pointSize() - 1));
        const auto width = std::min(extent_ - 14, QFontMetrics(offline_font).horizontalAdvance(text) + 14);
        const QRect offline_badge(thumbnail.right() - width - 7, thumbnail.bottom() - 27, width, 20);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(QStringLiteral("#48545E")));
        painter->drawRoundedRect(offline_badge, 3, 3);
        painter->setPen(Qt::white);
        painter->setFont(offline_font);
        painter->drawText(offline_badge, Qt::AlignCenter, text);
    }
    painter->setFont(option.font);
    const auto file_name = index.data(Qt::DisplayRole).toString();
    const QFileInfo file_info(file_name);
    const auto suffix = directory ? QString{} : file_info.suffix();
    auto base_name = file_name;
    if (!suffix.isEmpty()) {
        base_name.chop(suffix.size() + 1);
    }
    const QFontMetrics metrics(option.font);
    auto extension_font = option.font;
    extension_font.setBold(true);
    const auto page_badge = page_badge_rect(option, index);
    const auto name_rect = caption_rect(option, page_badge);
    QRect extension_rect(thumbnail.left(), name_rect.bottom() + 1, extent_, metrics.height() + 2);
    if (!page_badge.isEmpty()) {
        const auto text = index.data(DirectoryListModel::PageCountRole).toString();
        auto count_font = option.font;
        if (count_font.pointSizeF() > 0) {
            count_font.setPointSizeF(count_font.pointSizeF() * 0.9);
        } else {
            count_font.setPixelSize(std::max(1, qRound(count_font.pixelSize() * 0.9)));
        }
        auto glyphs = QFontMetricsF(count_font).tightBoundingRect(text);
        const auto badge_width = page_badge.width();
        const auto badge_height = page_badge.height();

        // Keep every digit inside the authored badge, including at the smallest grid size.
        const auto scale =
            std::min({qreal(1), (badge_width - 4) / std::max(qreal(1), glyphs.width()),
                      (badge_height - 4) / std::max(qreal(1), glyphs.height())});
        if (scale < 1) {
            if (count_font.pointSizeF() > 0) {
                count_font.setPointSizeF(count_font.pointSizeF() * scale);
            } else {
                count_font.setPixelSize(std::max(1, qFloor(count_font.pixelSize() * scale)));
            }
            glyphs = QFontMetricsF(count_font).tightBoundingRect(text);
        }
        painter->setPen(QPen(pageBorderColor_, 1.0));
        painter->setBrush(pageBackgroundColor_);
        painter->drawRect(QRectF(page_badge).adjusted(0.5, 0.5, -0.5, -0.5));
        painter->setFont(count_font);
        painter->setPen(pageTextColor_);
        painter->save();
        painter->setClipRect(page_badge.adjusted(2, 2, -2, -2), Qt::IntersectClip);
        painter->drawText(QRectF(page_badge).center() - glyphs.center(), text);
        painter->restore();
    }
    painter->setFont(option.font);
    painter->setPen(caption_color(directory));
    painter->drawText(name_rect, captionAlignment,
                      metrics.elidedText(base_name, Qt::ElideRight, name_rect.width()));

    if (!suffix.isEmpty()) {
        painter->setFont(extension_font);
        painter->setPen(format_color(suffix, option.palette.base().color()));
        painter->drawText(extension_rect, Qt::AlignLeading | Qt::AlignVCenter, suffix.toUpper());
    }
    if (directory && !selected) {
        QPen border(folderFrameColor_);
        border.setWidthF(1.5);
        painter->setPen(border);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(QRectF(thumbnail).adjusted(0.75, 0.75, -0.75, -0.75));
    }
    if (selected) {
        QPen border(QColor(QStringLiteral("#F5A623")));
        border.setWidth(2);
        painter->setPen(border);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(thumbnail.adjusted(0, 0, -1, -1));
    }
    painter->restore();
}

QSize DirectoryItemDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const {
    constexpr int horizontal_air = 48;
    constexpr int vertical_air_and_labels = 62;
    return {extent_ + horizontal_air, std::max(48, extent_ * 3 / 4) + vertical_air_and_labels};
}

} // namespace vove::ui
