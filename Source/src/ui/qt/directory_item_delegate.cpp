#include "directory_item_delegate.hpp"

#include "directory_list_model.hpp"
#include "format_style.hpp"
#include "external_component_detection.hpp"
#include "vove/core/directory_entry.hpp"
#include "vove/preview/helper_protocol.hpp"
#ifdef Q_OS_MACOS
#include "window_settings.hpp"
#endif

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
#include <QPainterPath>
#ifdef Q_OS_MACOS
#include <QItemSelectionModel>
#include <QPixmap>
#endif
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

namespace {

QColor selection_ink(const QPalette &palette, bool frame = false) {
    if (palette.base().color().lightness() > 127)
        return frame ? QColor("#FA8515") : QColor("#B45600");
    return frame ? QColor("#FFA62D") : QColor("#FFAD36");
}

#ifdef Q_OS_MACOS
QImage mac_folder_pattern(AppTheme theme) {
    // The four source PNGs have different margins. Use one alpha mask for every theme.
    const QImage artwork(QStringLiteral(":/artwork/empty-folder-breeze.png"));
    if (artwork.isNull()) return {};
    auto tile = artwork.copy(92, 94, 116, 99).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    {
        // North, Vanilla, Breeze, Twilight. Navy needs extra contrast on the Breeze canvas.
        const std::array inks{
            std::array{QColor(121, 121, 121, 51), QColor(191, 191, 191, 51)},
            std::array{QColor(51, 96, 115, 51), QColor(123, 178, 182, 51)},
            std::array{QColor(5, 31, 45, 115), QColor(81, 143, 158, 51)},
            std::array{QColor(83, 83, 83, 51), QColor(153, 153, 153, 51)}};
        const auto &[first, second] = inks.at(static_cast<std::size_t>(theme));
        QPainter ink(&tile);
        ink.setCompositionMode(QPainter::CompositionMode_SourceIn);
        ink.fillRect(0, 0, 58, 49, first);
        ink.fillRect(58, 0, 58, 49, second);
        ink.fillRect(0, 49, 58, 50, second);
        ink.fillRect(58, 49, 58, 50, first);
    }

    QImage pattern(504, 504, QImage::Format_ARGB32_Premultiplied);
    pattern.fill(Qt::transparent);
    QRect field(0, 0, tile.width() * 3, tile.height() * 7 / 2);
    field.moveCenter(pattern.rect().center());
    QPainter painter(&pattern);
    if (theme != AppTheme::blue) {
        painter.translate(0, pattern.height());
        painter.scale(1, -1);
    }
    painter.drawTiledPixmap(field, QPixmap::fromImage(tile));
    painter.end();
    return pattern;
}

// Logical points. The slot is independent of aspect ratio, selection and page count.
struct MacGrid {
    int edge;
    bool compact() const { return edge <= 112; }
    QSize pitch() const {
        return QSize(edge + (compact() ? 39 : 40), edge + (compact() ? 50 : 59));
    }
    QFont name_font(QFont font) const {
        font.setPixelSize(compact() ? 14 : 16);
        return font;
    }
    QFont format_font(QFont font) const {
        font.setPixelSize(compact() ? 12 : 14);
        font.setBold(true);
        return font;
    }
    static QFont count_font(QFont font) {
        font.setPixelSize(11);
        return font;
    }

    struct Layout {
        QRect thumbnail, frame, artwork, name, format, badge;
    };

    Layout layout(const QStyleOptionViewItem &option, const QModelIndex &index) const {
        const bool folder = index.data(DirectoryListModel::EntryKindRole).toInt() ==
                            static_cast<int>(core::EntryKind::directory);
        Layout result;
        const QRect square(option.rect.x() + (option.rect.width() - edge) / 2,
                           option.rect.y() + (compact() ? 10 : 14), edge, edge);
        result.thumbnail = square;
        result.frame = square.adjusted(-4, -4, 4, 4);
        result.artwork = folder ? square.adjusted(6, 6, -6, -6) : square;
        const auto span = folder ? result.frame : square;
        const QRect line(span.left(), square.bottom() + (compact() ? 8 : 9), span.width(),
                         compact() ? 18 : 20);
        auto name = line;
        result.format = QRect(line.left(), line.bottom() + 1, span.width(), compact() ? 14 : 16);
        if (!folder) {
            const auto pages = index.data(DirectoryListModel::PageCountRole).toULongLong();
            if (pages > 1) {
                constexpr int side = 15;
                const auto digits = QFontMetrics(count_font(option.font)).horizontalAdvance(
                    QString::number(pages));
                const int width = std::clamp(digits + 6, side, edge / 2);
                const QRect badge(line.right() - width + 1, line.center().y() - side / 2,
                                  width, side);
                result.badge = QStyle::visualRect(option.direction, line, badge);
                name.adjust(0, 0, -width - 5, 0);
            }
        }
        result.name = QStyle::visualRect(option.direction, line, name);
        return result;
    }
};
#endif

constexpr int mark_side = 14;
constexpr int stack_step = 5;

QRect folder_mark(const QStyleOptionViewItem &option, const QModelIndex &index, QRect line) {
    line = line.intersected(option.rect);
    if (line.isEmpty()) return {};
    const int width = mark_side + (index.data(DirectoryListModel::HasSubfoldersRole).toBool()
                                       ? 2 * stack_step : 0);
    const int height = std::min(mark_side, line.height());
    const QRect mark(line.left(), line.top() + (line.height() - height) / 2, width, height);
    return QStyle::visualRect(option.direction, line, mark);
}

QPainterPath folder_outline() {
    QPainterPath path;
    path.moveTo(1, 3.5);
    path.quadTo(1, 2, 2.5, 2);
    path.lineTo(5, 2);
    path.lineTo(6.7, 3.8);
    path.lineTo(11.5, 3.8);
    path.quadTo(13, 3.8, 13, 5.3);
    path.lineTo(13, 10.5);
    path.quadTo(13, 12, 11.5, 12);
    path.lineTo(2.5, 12);
    path.quadTo(1, 12, 1, 10.5);
    path.closeSubpath();
    return path;
}

void draw_folder_mark(QPainter &painter, const QRect &box, QColor ink, const QColor &background) {
    if (box.isEmpty()) return;
    static const auto outline = folder_outline();
    const bool rtl = painter.layoutDirection() == Qt::RightToLeft;
    const int last = box.width() == mark_side ? 0 : 2;
    painter.save();
    painter.translate(box.topLeft());
    painter.scale(1, qreal(box.height()) / mark_side);
    ink.setAlpha(155);
    painter.setPen(QPen(ink, 1.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(background);
    for (int i = last; i >= 0; --i) {
        const auto x = (rtl ? last - i : i) * stack_step;
        painter.drawPath(outline.translated(x, last / 2 - i));
    }
    painter.restore();
}

} // namespace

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
        connect(view.selectionModel(), &QItemSelectionModel::selectionChanged, this, &CatalogNameTip::reset);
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
        ink_ = view_->selectionModel()->isSelected(index) ? selection_ink(option.palette)
                                                         : delegate_->caption_color(directory);
#ifdef Q_OS_MACOS
        option.font = MacGrid{delegate_->thumbnail_extent()}.name_font(option.font);
        setLayoutDirection(option.direction);
#endif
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
#ifdef Q_OS_MACOS
        if (isRightToLeft())
            anchorX_ = parentWidget()->width() - anchor.x() - caption.width() - inset.x();
        anchorX_ = std::max(0, anchorX_);
#endif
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

    void reset() {
        gap_.stop();
        reveal_.stop();
        pathPan_.stop();
        current_ = QPersistentModelIndex{};
        hide();
    }

  private:
    int revealX(int width) const {
        // Grow from the caption's leading edge, sliding only for a global path.
        const int offset = pathRect_.isEmpty() ? anchorX_
            : std::max(0, std::min(anchorX_, parentWidget()->width() - width - 2));
#ifdef Q_OS_MACOS
        if (isRightToLeft()) return parentWidget()->width() - offset - width;
#endif
        return offset;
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
#ifdef Q_OS_MACOS
        const int accentX = isRightToLeft() ? width() - accentWidth : 0;
        auto border = palette().text().color();
        border.setAlpha(78);
        // Extend the leading corners past the widget clip so the accent stays square.
        constexpr qreal radius = 5;
        auto frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isRightToLeft()) frame.adjust(0, 0, radius, 0);
        else frame.adjust(-radius, 0, 0, 0);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setBrush(palette().base());
        painter.setPen(border);
        painter.drawRoundedRect(frame, radius, radius);
        painter.restore();
#else
        constexpr int accentX = 0;
        painter.fillRect(rect(), palette().text());
        painter.fillRect(rect().adjusted(accentWidth, 1, -1, -1), palette().base());
#endif
        painter.setPen(ink_);
        const int limit = std::max(1, parentWidget()->width() - 2 * textRect_.left() - 2);
        auto name = textRect_;
#ifdef Q_OS_MACOS
        if (isRightToLeft())
            name.moveLeft(width() - textRect_.left() - std::min(limit, textRect_.width()));
#endif
        if (textRect_.width() > limit && !pathRect_.isEmpty()) {
            painter.save();
            painter.translate(name.topLeft());
            painter.scale(qreal(limit) / textRect_.width(), 1);
            painter.drawText(QRect(QPoint(), textRect_.size()), flags_, accessibleName());
            painter.restore();
        } else {
            painter.drawText(name, flags_, accessibleName());
        }
        const int split = pathRect_.isEmpty() ? height() : dividerY() + 1;
        painter.fillRect(accentX, 0, accentWidth, split, QColor(255, 127, 0));
        if (!pathRect_.isEmpty()) {
            auto rule = palette().text().color();
            rule.setAlpha(42);
            painter.fillRect(accentX ? 1 : accentWidth, dividerY(), width() - accentWidth - 1, 1, rule);
            painter.fillRect(accentX, split, accentWidth, height() - split, QColor("#5BA9B3"));
            painter.setFont(pathFont_);
            painter.setPen(palette().text().color());
            painter.setClipRect(rect().adjusted(pathRect_.left(), 0, -pathRect_.left(), 0));
            const int offset = pathRect_.width() > limit ? pathPan_.currentValue().toInt() : 0;
            auto path = pathRect_.translated(-offset, 0);
#ifdef Q_OS_MACOS
            path = QStyle::visualRect(layoutDirection(), rect(), path);
#endif
            painter.drawText(path, flags_, accessibleDescription());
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

void DirectoryItemDelegate::set_search_paths_visible(bool visible) {
#ifdef Q_OS_MACOS
    if (nameTip_ && visible != searchPathsVisible_) nameTip_->reset();
#endif
    searchPathsVisible_ = visible;
}

void DirectoryItemDelegate::set_thumbnail_extent(const int extent) {
#ifdef Q_OS_MACOS
    if (nameTip_ && extent != extent_) nameTip_->reset();
#endif
    extent_ = std::clamp(extent, 64, 320);
}

int DirectoryItemDelegate::thumbnail_extent() const noexcept {
    return extent_;
}

void DirectoryItemDelegate::set_placeholder_theme(const AppTheme theme) {
#ifdef Q_OS_MACOS
    if (nameTip_) nameTip_->reset();
#endif
    const std::array names{"north", "vanilla", "breeze", "twilight"};
    const auto name = QString::fromLatin1(names.at(static_cast<std::size_t>(theme)));
    filePlaceholder_.load(QStringLiteral(":/artwork/empty-file-%1.png").arg(name));
#ifdef Q_OS_MACOS
    folderPlaceholder_ = mac_folder_pattern(theme);
#else
    folderPlaceholder_.load(QStringLiteral(":/artwork/empty-folder-%1.png").arg(name));
#endif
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

#ifdef Q_OS_MACOS
QRect DirectoryItemDelegate::name_rect(const QStyleOptionViewItem &option,
                                       const QModelIndex &index) const {
    return MacGrid{extent_}.layout(option, index).name;
}

QRegion DirectoryItemDelegate::item_hit_region(const QStyleOptionViewItem &option,
                                               const QModelIndex &index) const {
    const auto item = MacGrid{extent_}.layout(option, index);
    QRegion hit(item.frame);
    hit += item.name;
    hit += item.badge;
    if (index.data(DirectoryListModel::EntryKindRole).toInt() == static_cast<int>(core::EntryKind::directory))
        hit += folder_mark(option, index, item.format);
    else if (!QFileInfo(index.data(Qt::DisplayRole).toString()).suffix().isEmpty())
        hit += item.format;
    return hit;
}
#else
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
    const QRect line(thumbnail.left(), name.bottom() + 1, extent_, name.height());
    if (directory)
        hit += folder_mark(option, index, line);
    else if (!QFileInfo(index.data(Qt::DisplayRole).toString()).suffix().isEmpty())
        hit += line;
    return hit;
}
#endif

void DirectoryItemDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                                  const QModelIndex &index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setLayoutDirection(option.direction);

    const bool selected = option.state.testFlag(QStyle::State_Selected);
    painter->fillRect(option.rect, option.palette.base());

    const bool directory = index.data(DirectoryListModel::EntryKindRole).toInt() ==
                           static_cast<int>(core::EntryKind::directory);
#ifdef Q_OS_MACOS
    const MacGrid grid{extent_};
    const auto item = grid.layout(option, index);
    const auto thumbnail = item.thumbnail;
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
#else
    const auto thumbnail = thumbnail_rect(option);
    if (selected) {
        painter->fillRect(thumbnail, option.palette.alternateBase());
    }
#endif

    const auto image = index.data(DirectoryListModel::ThumbnailRole).value<QImage>();
    const auto preview_status = index.data(DirectoryListModel::PreviewStatusRole);
    const auto raw_preview_status = preview_status.toInt();
    const auto status = static_cast<preview::helper_protocol::ResponseStatus>(raw_preview_status);
    if (!image.isNull()) {
#ifdef Q_OS_MACOS
        const auto size = image.size().scaled(item.artwork.size(), Qt::KeepAspectRatio);
        const auto image_rect = QStyle::alignedRect(option.direction, Qt::AlignCenter, size, item.artwork);
#else
        const auto size = image.size().scaled(thumbnail.size(), Qt::KeepAspectRatio);
        const QRect image_rect(thumbnail.center() - QPoint(size.width() / 2, size.height() / 2), size);
#endif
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
#ifdef Q_OS_MACOS
                if (preview_status.isValid() &&
                    raw_preview_status != DirectoryListModel::VerificationPendingStatus) {
                    const auto size = placeholder.size().scaled(item.artwork.size(), Qt::KeepAspectRatio);
                    painter->drawImage(QStyle::alignedRect(option.direction, Qt::AlignCenter, size,
                                                           item.artwork), placeholder);
                }
#else
                painter->drawImage(thumbnail, placeholder);
#endif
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
#ifdef Q_OS_MACOS
    const auto name_font = grid.name_font(option.font);
    const QFontMetrics metrics(name_font);
    const auto extension_font = grid.format_font(option.font);
    const auto page_badge = item.badge;
    const auto name_rect = item.name;
    const auto extension_rect = item.format;
#else
    const auto &name_font = option.font;
    const QFontMetrics metrics(option.font);
    auto extension_font = option.font;
    extension_font.setBold(true);
    const auto page_badge = page_badge_rect(option, index);
    const auto name_rect = caption_rect(option, page_badge);
    QRect extension_rect(thumbnail.left(), name_rect.bottom() + 1, extent_, metrics.height() + 2);
#endif
    if (!page_badge.isEmpty()) {
        const auto text = index.data(DirectoryListModel::PageCountRole).toString();
#ifdef Q_OS_MACOS
        auto count_font = MacGrid::count_font(option.font);
#else
        auto count_font = option.font;
        if (count_font.pointSizeF() > 0) {
            count_font.setPointSizeF(count_font.pointSizeF() * 0.9);
        } else {
            count_font.setPixelSize(std::max(1, qRound(count_font.pixelSize() * 0.9)));
        }
#endif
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
#ifdef Q_OS_MACOS
        auto border = folderFrameColor_;
        border.setAlpha(96);
        painter->setPen(QPen(border, 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(page_badge).adjusted(0.5, 0.5, -0.5, -0.5), 2.5, 2.5);
        painter->setPen(folderFrameColor_);
#else
        painter->setPen(QPen(pageBorderColor_, 1.0));
        painter->setBrush(pageBackgroundColor_);
        painter->drawRect(QRectF(page_badge).adjusted(0.5, 0.5, -0.5, -0.5));
        painter->setPen(pageTextColor_);
#endif
        painter->setFont(count_font);
        painter->save();
        painter->setClipRect(page_badge.adjusted(2, 2, -2, -2), Qt::IntersectClip);
        painter->drawText(QRectF(page_badge).center() - glyphs.center(), text);
        painter->restore();
    }
    painter->setFont(name_font);
    const auto ink = selected ? selection_ink(option.palette) : caption_color(directory);
    if (directory)
        draw_folder_mark(*painter, folder_mark(option, index, extension_rect), ink,
                         option.palette.base().color());
    painter->setPen(ink);
    painter->drawText(name_rect, captionAlignment,
                      metrics.elidedText(base_name, Qt::ElideRight, name_rect.width()));

    if (!suffix.isEmpty()) {
        painter->setFont(extension_font);
        painter->setPen(format_color(suffix, option.palette.base().color()));
        painter->drawText(extension_rect, Qt::AlignLeading | Qt::AlignVCenter, suffix.toUpper());
    }
#ifdef Q_OS_MACOS
    if (directory || selected) {
        const qreal inset = selected ? 1.0 : 0.5;
        const auto border = selected ? selection_ink(option.palette, true) : folderFrameColor_;
        painter->setPen(QPen(border, 2 * inset));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(QRectF(item.frame).adjusted(inset, inset, -inset, -inset), 8, 8);
    }
#else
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
#endif
    painter->restore();
}

QSize DirectoryItemDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const {
#ifdef Q_OS_MACOS
    return MacGrid{extent_}.pitch();
#else
    constexpr int horizontal_air = 48;
    constexpr int vertical_air_and_labels = 62;
    return {extent_ + horizontal_air, std::max(48, extent_ * 3 / 4) + vertical_air_and_labels};
#endif
}

} // namespace vove::ui
