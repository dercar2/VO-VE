#include "toolbar_fields.hpp"

#include <QAbstractItemView>
#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QToolButton>
#ifdef Q_OS_MACOS
#include <QStyle>
#include <QVariant>
#endif

#include <algorithm>
#include <array>
#include <utility>

namespace vove::ui {
namespace {

struct Inks {
    QRgb background;
    QRgb border;
    QRgb placeholder;
    QRgb input;
    QRgb sort;
    QRgb arrow;
    QRgb direction;
    QRgb clear;
};

#ifdef Q_OS_MACOS
// North, Vanilla, Breeze and Twilight, in AppTheme order.
constexpr std::array inks{
    Inks{0xffffffff, 0xffc7cbce, 0xff62686e, 0xff2c3034, 0xff2c3034, 0xff53636e, 0xff53636e, 0xff62686e},
    Inks{0xfffff6db, 0xffbaa979, 0xff646659, 0xff2f525b, 0xff2f525b, 0xff287480, 0xff287480, 0xff287480},
    Inks{0xff203840, 0xff54727b, 0xffa1c4cb, 0xfff4eacb, 0xfff4eacb, 0xff96d6df, 0xff96d6df, 0xffa1c4cb},
    Inks{0xff2c2c2f, 0xff606064, 0xffb6b6bc, 0xffececef, 0xffececef, 0xffccccd2, 0xffccccd2, 0xffb6b6bc}};
constexpr QRgb active_border = 0xffffa62d;

int field_height(const QWidget &field, bool compact) {
    return std::max(compact ? 28 : 30, field.fontMetrics().height() + 6);
}

void draw_search_symbol(QPainter &painter, const SearchField &field, const QColor &color) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::RoundCap));
    painter.translate(field.isRightToLeft() ? field.width() - 16.0 : 16.0, field.height() / 2.0);
    if (field.objectName() == QStringLiteral("globalSearch")) {
        painter.drawRoundedRect(QRectF(-7.5, -6.5, 15, 10.5), 1.5, 1.5);
        painter.drawLine(QPointF(-7, 1.5), QPointF(7, 1.5));
        painter.drawLine(QPointF(0, 4), QPointF(0, 6.5));
        painter.drawLine(QPointF(-3, 6.5), QPointF(3, 6.5));
    } else {
        painter.drawEllipse(QPointF(-1, -1), 5.2, 5.2);
        painter.drawLine(QPointF(2.8, 2.8), QPointF(6.3, 6.3));
    }
}

void draw_breadcrumbs(QPainter &painter, const AddressField &field, const Inks &colors,
                      const QString &path) {
    const auto direction = field.layoutDirection();
    const auto mirror = [&](const QRect &rect) {
        return QStyle::visualRect(direction, field.rect(), rect);
    };
    auto area = field.rect().adjusted(5, 0, -5, 0);
    // QLineEdit positions the chooser itself. Its width is style- and DPI-dependent.
    if (auto *button = field.findChild<QToolButton *>(); button && !button->isHidden()) {
        const auto bounds = mirror(button->geometry());
        if (bounds.center().x() < field.width() / 2)
            area.setLeft(bounds.right() + 4);
        else
            area.setRight(bounds.left() - 4);
    }
    if (area.isEmpty()) return;

    // Only the display drops the macOS mount prefix. Never resolve a path while painting.
    auto parts = path.startsWith(QLatin1Char('/'))
                     ? path.split(QLatin1Char('/'), Qt::SkipEmptyParts)
                     : QStringList{path};
    if (parts.size() > 1 && path.startsWith(QStringLiteral("/Volumes/"))) parts.removeFirst();
    if (parts.isEmpty()) parts.append(QStringLiteral("/"));
    const auto fm = field.fontMetrics();
    constexpr int gap = 22;
    auto first = parts.size() - 1;
    int used = fm.horizontalAdvance(parts.last());
    while (first > 0) {
        const int extra = gap + fm.horizontalAdvance(parts.at(first - 1));
        if (used + extra > area.width()) break;
        used += extra;
        --first;
    }

    painter.setRenderHint(QPainter::Antialiasing);
    painter.setClipRect(mirror(area));
    const auto rtl = field.isRightToLeft();
    int x = area.left();
    for (auto i = first; i < parts.size(); ++i) {
        const auto leaf = i == parts.size() - 1;
        const auto label = fm.elidedText(parts.at(i), Qt::ElideMiddle, area.right() + 1 - x);
        const int width = fm.horizontalAdvance(label);
        painter.setPen(field.palette().color(QPalette::Text));
        painter.drawText(mirror(QRect(x, 0, width, field.height())),
                         static_cast<int>(Qt::AlignCenter) | Qt::TextSingleLine, label);
        if (leaf) break;
        x += width;
        const auto center = QRectF(mirror(QRect(x, 0, gap, field.height()))).center();
        const qreal tip = rtl ? -1.5 : 1.5;
        QPainterPath separator;
        separator.moveTo(center + QPointF(-tip, -3));
        separator.lineTo(center + QPointF(tip, 0));
        separator.lineTo(center + QPointF(-tip, 3));
        painter.setPen(QPen(QColor(colors.placeholder), 1.1));
        painter.drawPath(separator);
        x += gap;
    }
}
#else
// RGB inks and vector proportions from design/fields.ai, in application theme order.
constexpr std::array inks{
    Inks{qRgb(242, 242, 242), qRgb(178, 178, 178), qRgb(178, 178, 178), qRgb(26, 26, 26),
         qRgb(91, 91, 91), qRgb(178, 178, 178), qRgb(91, 91, 91), qRgb(91, 91, 91)},
    Inks{qRgb(241, 228, 187), qRgb(47, 82, 91), qRgb(237, 196, 95), qRgb(91, 169, 179),
         qRgb(8, 133, 161), qRgb(91, 169, 179), qRgb(47, 82, 91), qRgb(91, 169, 179)},
    Inks{qRgb(33, 56, 64), qRgb(241, 228, 187), qRgb(47, 82, 91), qRgb(241, 228, 187),
         qRgb(94, 165, 182), qRgb(91, 169, 179), qRgb(241, 228, 187), qRgb(91, 169, 179)},
    Inks{qRgb(51, 51, 51), qRgb(178, 178, 178), qRgb(91, 91, 91), qRgb(230, 230, 230),
         qRgb(178, 178, 178), qRgb(91, 91, 91), qRgb(178, 178, 178), qRgb(178, 178, 178)}};

constexpr QRgb active_border = qRgb(255, 127, 0);
#endif

void draw_frame(QPainter &painter, const QRect &rect, const QColor &border) {
    painter.setRenderHint(QPainter::Antialiasing);
#ifdef Q_OS_MACOS
    painter.setPen(QPen(border, 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);
#else
    painter.setPen(QPen(border, 1.4));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(rect).adjusted(0.7, 0.7, -0.7, -0.7), 4, 4);
#endif
}

class ClearIcon final : public QIconEngine {
  public:
    explicit ClearIcon(const QRgb color) : color_(color) {}

    QIconEngine *clone() const override {
        return new ClearIcon(color_);
    }

    void paint(QPainter *painter, const QRect &rect, QIcon::Mode, QIcon::State) override {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->translate(QRectF(rect).center());
        const auto scale = std::min(rect.width(), rect.height()) / 18.0;
        painter->scale(scale, scale);
        QPainterPath cross;
        cross.moveTo(-5.975, -4.973);
        cross.lineTo(-4.973, -5.975);
        cross.lineTo(0, -1.002);
        cross.lineTo(4.973, -5.975);
        cross.lineTo(5.975, -4.973);
        cross.lineTo(1.002, 0);
        cross.lineTo(5.975, 4.973);
        cross.lineTo(4.973, 5.975);
        cross.lineTo(0, 1.002);
        cross.lineTo(-4.973, 5.975);
        cross.lineTo(-5.975, 4.973);
        cross.lineTo(-1.002, 0);
        cross.closeSubpath();
        painter->fillPath(cross, QColor(color_));
        painter->restore();
    }

    QPixmap pixmap(const QSize &size, const QIcon::Mode mode, const QIcon::State state) override {
        QPixmap result(size);
        result.fill(Qt::transparent);
        QPainter painter(&result);
        paint(&painter, QRect(QPoint{}, size), mode, state);
        return result;
    }

  private:
    QRgb color_;
};

class SortField final : public QComboBox {
  public:
    explicit SortField(QWidget *parent) : QComboBox(parent) {
        setStyleSheet(QStringLiteral("QComboBox { background: transparent; border: 0; "
                                     "padding: 0; min-height: 0; }"));
        // Use item-view styling consistently, including platforms with menu-like combo popups.
        setItemDelegate(new QStyledItemDelegate(this));
        view()->setMouseTracking(true);
    }

    void showPopup() override {
        QComboBox::showPopup();
        auto *popup = view()->window();
        if (!popup->isVisible() || popup == window()) return;
        const auto available = screen()->availableGeometry();
        const auto origin = mapToGlobal(QPoint{});
        const int below = origin.y() + height() + 2;
        const int above = origin.y() - popup->height() - 2;
        const int x = origin.x() + (isRightToLeft() ? width() - popup->width() : 0);
        const int y = below + popup->height() <= available.y() + available.height() ? below : above;
        popup->move(std::clamp(x, available.x(), std::max(available.x(), available.right() + 1 - popup->width())),
                    std::max(available.y(), y));
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto rtl = isRightToLeft();
#ifdef Q_OS_MACOS
        const qreal x = rtl ? 10.0 : width() - 10.0;
        const qreal y = height() / 2.0;
        QPainterPath arrows;
        for (const int side : {-1, 1}) {
            arrows.moveTo(x - 2.8, y + side * 1.6);
            arrows.lineTo(x, y + side * 4.4);
            arrows.lineTo(x + 2.8, y + side * 1.6);
        }
        painter.setPen(QPen(palette().color(QPalette::Mid), 1.2, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.drawPath(arrows);
        const auto text_rect = rect().adjusted(rtl ? 20 : 4, 0, rtl ? -4 : -20, 0);
        painter.setPen(palette().color(QPalette::Text));
#else
        const auto arrow_x = rtl ? 13.0 : width() - 13.0;
        QPainterPath arrow;
        arrow.moveTo(arrow_x - 5.837, height() / 2.0 - 2.9185);
        arrow.lineTo(arrow_x + 5.837, height() / 2.0 - 2.9185);
        arrow.lineTo(arrow_x, height() / 2.0 + 2.9185);
        arrow.closeSubpath();
        painter.fillPath(arrow, palette().color(QPalette::ButtonText));
        painter.setPen(palette().color(QPalette::Text));
        const auto text_rect = rect().adjusted(rtl ? 26 : 9, 0, rtl ? -9 : -26, 0);
#endif
        painter.drawText(
            text_rect, static_cast<int>(Qt::AlignVCenter | (rtl ? Qt::AlignRight : Qt::AlignLeft)),
            fontMetrics().elidedText(currentText(), Qt::ElideRight, text_rect.width()));
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            painter.setPen(QPen(palette().color(QPalette::Text), 1, Qt::DotLine));
            painter.drawLine(text_rect.bottomLeft() - QPoint(0, 4),
                             text_rect.bottomRight() - QPoint(0, 4));
        }
    }
};

class DirectionButton final : public QToolButton {
  public:
    explicit DirectionButton(QWidget *parent) : QToolButton(parent) {
        setCheckable(true); // Checked means descending; no second menu.
        setFocusPolicy(Qt::StrongFocus);
        setFixedWidth(26);
        setStyleSheet(QStringLiteral("QToolButton { border: 0; padding: 0; }"));
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(width() / 2.0, height() / 2.0);
#ifdef Q_OS_MACOS
        const auto color = palette().color(QPalette::Mid);
        painter.setPen(QPen(color, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.scale(isRightToLeft() ? -1 : 1, isChecked() ? -1 : 1);
        QPainterPath arrow;
        arrow.moveTo(-7, -3);
        arrow.lineTo(-4, -6);
        arrow.lineTo(-1, -3);
        arrow.moveTo(-4, -6);
        arrow.lineTo(-4, 6);
        for (int i = 0; i < 3; ++i) {
            arrow.moveTo(-1, i * 3);
            arrow.lineTo(2 + i * 2, i * 3);
        }
        painter.drawPath(arrow);
#else
        if (!isChecked()) {
            painter.rotate(180);
        }
        QPainterPath arrow;
        arrow.moveTo(5.837, -5.0995);
        arrow.lineTo(-5.837, -5.0995);
        arrow.lineTo(-1.475, -0.7375);
        arrow.lineTo(-5.837, -0.7375);
        arrow.lineTo(0, 5.0995);
        arrow.lineTo(5.837, -0.7375);
        arrow.lineTo(1.475, -0.7375);
        arrow.closeSubpath();
        const auto color = palette().color(QPalette::ButtonText);
        painter.fillPath(arrow, color);
#endif
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            painter.setPen(QPen(color, 1, Qt::DotLine));
            painter.drawRect(QRectF(-9, -9, 18, 18));
        }
    }
};

class SortGroup final : public QWidget {
  public:
    using QWidget::QWidget;

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Base));
#ifdef Q_OS_MACOS
        painter.drawRoundedRect(QRectF(rect()), 7, 7);
        draw_frame(painter, rect(), palette().color(QPalette::Mid));
        const qreal x = isRightToLeft() ? width() - 26.5 : 26.5;
        painter.drawLine(QPointF(x, 5), QPointF(x, height() - 5));
#else
        painter.drawRoundedRect(QRectF(rect()), 4, 4);
        const auto border = palette().color(QPalette::Mid);
        draw_frame(painter, rect(), border);
        const auto x = isRightToLeft() ? 26.0 : width() - 26.0;
        painter.drawLine(QPointF(x, 1), QPointF(x, height() - 1));
#endif
    }
};

} // namespace

ToolbarTextField::ToolbarTextField(QWidget *parent) : QLineEdit(parent) {
    setContextMenuPolicy(Qt::PreventContextMenu);
#ifdef Q_OS_MACOS
    setFrame(false);
    setAttribute(Qt::WA_MacShowFocusRect, false);
#endif
}

AddressField::AddressField(QWidget *parent) : ToolbarTextField(parent) {
    setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: 0; "
                                 "padding: 1px 5px; min-height: 20px; }"));
}

void AddressField::set_theme(const AppTheme theme) {
    theme_ = theme;
    update();
}

void AddressField::paintEvent(QPaintEvent *event) {
    const auto &colors = inks.at(static_cast<std::size_t>(theme_));
#ifdef Q_OS_MACOS
    if (!hasFocus()) {
        const auto location = property("committedLocation");
        if (location.isValid() || text().startsWith(QLatin1Char('/'))) {
            QPainter painter(this);
            draw_breadcrumbs(painter, *this, colors, location.isValid() ? location.toString() : text());
            return;
        }
    }
    QLineEdit::paintEvent(event);
    if (hasFocus()) {
        QPainter painter(this);
        draw_frame(painter, rect(), QColor(active_border));
    }
#else
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(colors.background));
        painter.drawRoundedRect(QRectF(rect()), 4, 4);
    }
    QLineEdit::paintEvent(event);
    QPainter painter(this);
    draw_frame(painter, rect(), QColor(hasFocus() ? active_border : colors.border));
#endif
}

SearchField::SearchField(QWidget *parent) : ToolbarTextField(parent) {
#ifdef Q_OS_MACOS
    update_symbol_margins();
#else
    setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: 0; "
                                 "padding: 1px 8px; min-height: 0; }"));
#endif
    clear_ = addAction(QIcon{}, QLineEdit::TrailingPosition);
    clear_->setObjectName(QStringLiteral("searchClearAction"));
    clear_->setVisible(false);
    clear_connection_ = connect(clear_, &QAction::triggered, this, &QLineEdit::clear);
    connect(this, &QLineEdit::textChanged, this, [this] {
        clear_->setVisible(!text().isEmpty());
        update();
    });
    set_theme(static_cast<AppTheme>(2));
}

void SearchField::set_clear_action_handler(const QObject *context, std::function<void()> handler) {
    disconnect(clear_connection_);
    clear_connection_ = connect(clear_, &QAction::triggered, context, std::move(handler));
}

void SearchField::set_theme(const AppTheme theme) {
    theme_ = theme;
    clear_->setIcon(QIcon(new ClearIcon(inks.at(static_cast<std::size_t>(theme_)).clear)));
    apply_colors();
}

void SearchField::fit_placeholder() {
#ifdef Q_OS_MACOS
    const bool compact = window()->property("macCompact").toBool();
    setMinimumWidth(92);
    setMaximumWidth(compact ? 128 : 140);
    setFixedHeight(field_height(*this, compact));
#else
    // Reserve the clear affordance even while hidden: typing cannot stretch the toolbar.
    const auto ideal_width = fontMetrics().horizontalAdvance(placeholderText()) + 38;
    setMinimumWidth(std::min(ideal_width, fontMetrics().horizontalAdvance(QStringLiteral("MMM")) + 38));
    setMaximumWidth(ideal_width);
    setFixedHeight(std::max(24, fontMetrics().height() + 6));
#endif
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    resize(sizeHint());
    clear_->setText(QCoreApplication::translate("QLineEdit", "Clear"));
}

QSize SearchField::sizeHint() const { return {maximumWidth(), minimumHeight()}; }

QSize SearchField::minimumSizeHint() const { return {minimumWidth(), minimumHeight()}; }

#ifdef Q_OS_MACOS
void SearchField::update_symbol_margins() {
    // The style sheet already provides 8 points on both sides.
    setTextMargins(isRightToLeft() ? 0 : 22, 0, isRightToLeft() ? 22 : 0, 0);
}

void SearchField::changeEvent(QEvent *event) {
    QLineEdit::changeEvent(event);
    if (event->type() == QEvent::LayoutDirectionChange) update_symbol_margins();
}
#endif

void SearchField::apply_colors() {
    const auto &colors = inks.at(static_cast<std::size_t>(theme_));
    setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: 0; "
                                 "padding: 1px 8px; min-height: 0; color: %1; "
                                 "placeholder-text-color: %2; }")
                      .arg(QColor(colors.input).name(),
                           QColor(hasFocus() ? colors.input : colors.placeholder).name()));
    update();
}

void SearchField::focusInEvent(QFocusEvent *event) {
    QLineEdit::focusInEvent(event);
    apply_colors();
}

void SearchField::focusOutEvent(QFocusEvent *event) {
    QLineEdit::focusOutEvent(event);
    apply_colors();
}

void SearchField::paintEvent(QPaintEvent *event) {
    const auto &colors = inks.at(static_cast<std::size_t>(theme_));
    // Navigation also clears queries under QSignalBlocker. Paint from the actual text, not a flag.
    clear_->setVisible(!text().isEmpty());
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(colors.background));
#ifdef Q_OS_MACOS
        painter.drawRoundedRect(QRectF(rect()), 7, 7);
        draw_search_symbol(painter, *this, QColor(colors.placeholder));
#else
        painter.drawRoundedRect(QRectF(rect()), 4, 4);
#endif
    }
    QLineEdit::paintEvent(event);
    QPainter painter(this);
    draw_frame(painter, rect(),
               QColor(hasFocus() || !text().isEmpty() ? active_border : colors.border));
}

SortControls create_sort_controls(QWidget *parent) {
    auto *widget = new SortGroup(parent);
    widget->setObjectName(QStringLiteral("sortControls"));
    auto *layout = new QHBoxLayout(widget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *field = new SortField(widget);
    auto *direction = new DirectionButton(widget);
#ifdef Q_OS_MACOS
    layout->addWidget(direction);
    layout->addWidget(field);
#else
    layout->addWidget(field);
    layout->addWidget(direction);
#endif
    return {widget, field, direction};
}

void apply_sort_controls_theme(const SortControls &controls, const AppTheme theme) {
    const auto &colors = inks.at(static_cast<std::size_t>(theme));
    const QColor background(colors.background);
    const QColor accent = static_cast<std::size_t>(theme) < 2 ? QColor(91, 169, 179)
                                                            : QColor(active_border);
    const auto blend = [](const int base, const int tint) { return (base * 86 + tint * 14) / 100; };
    const QColor hover(blend(background.red(), accent.red()),
                       blend(background.green(), accent.green()),
                       blend(background.blue(), accent.blue()));
    auto palette = controls.widget->palette();
    palette.setColor(QPalette::Base, QColor(colors.background));
    palette.setColor(QPalette::Mid, QColor(colors.border));
    palette.setColor(QPalette::Text, QColor(colors.sort));
    controls.widget->setPalette(palette);
    controls.field->setStyleSheet(QStringLiteral("QComboBox { background: transparent; border: 0; "
                                                 "padding: 0; min-height: 0; color: %1; combobox-popup: 0; }")
                                      .arg(QColor(colors.sort).name()));
    palette.setColor(QPalette::ButtonText, QColor(colors.arrow));
#ifdef Q_OS_MACOS
    // Keep the glyph ink independent of the shell's QSS button text color.
    palette.setColor(QPalette::Mid, QColor(colors.arrow));
#endif
    controls.field->setPalette(palette);
    controls.field->view()->setStyleSheet(
        QStringLiteral("QAbstractItemView { background: %1; color: %2; "
                       "selection-background-color: %3; selection-color: %2; "
                       "border: 1px solid %4; outline: 0; }"
                       "QAbstractItemView::item { padding: 3px 7px; }"
                       "QAbstractItemView::item:selected { "
                       "background: %3; color: %2; }")
            .arg(background.name(), QColor(colors.sort).name(), hover.name(),
                 QColor(colors.border).name()));
    palette.setColor(QPalette::ButtonText, QColor(colors.direction));
#ifdef Q_OS_MACOS
    palette.setColor(QPalette::Mid, QColor(colors.direction));
#endif
    controls.direction->setPalette(palette);
    controls.widget->update();
}

void fit_sort_controls(const SortControls &controls) {
    int width{};
    for (int index = 0; index < controls.field->count(); ++index) {
        width = std::max(width, controls.field->fontMetrics().horizontalAdvance(
                                    controls.field->itemText(index)));
    }
#ifdef Q_OS_MACOS
    const bool compact = controls.widget->window()->property("macCompact").toBool();
    const auto height = field_height(*controls.field, compact);
    controls.field->view()->setMinimumWidth(width + 24);
    controls.field->setFixedSize(std::max(width, 44) + 24, height);
#else
    const auto height = std::max(24, controls.field->fontMetrics().height() + 6);
    controls.field->setFixedSize(width + 36, height);
#endif
    controls.direction->setFixedHeight(height);
    controls.widget->setFixedSize(controls.field->width() + controls.direction->width(), height);
}

} // namespace vove::ui
