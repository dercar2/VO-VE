#include "places_header_button.hpp"

#include <QPainter>
#include <array>

namespace vove::ui {
namespace {

constexpr int fade_ms = 460;
constexpr int hover_return_ms = 120;

} // namespace

PlacesHeaderButton::PlacesHeaderButton(const Glyph glyph, QWidget *parent)
    : QToolButton(parent), glyph_(glyph), feedback_(this) {
    const bool add_favorite = glyph == Glyph::add_favorite;
    setFixedSize(add_favorite ? 31 : 24, 24);
    setAutoRaise(true);
    setFocusPolicy(add_favorite ? Qt::NoFocus : Qt::StrongFocus);
    setAttribute(Qt::WA_Hover);
    feedback_.setDuration(fade_ms + hover_return_ms);
    feedback_.setStartValue(0);
    feedback_.setEndValue(feedback_.duration());
    connect(&feedback_, &QVariantAnimation::valueChanged, this, [this] { update(); });
    connect(this, &QToolButton::pressed, &feedback_, &QVariantAnimation::stop);
    connect(this, &QToolButton::clicked, this, [this] { feedback_.start(); update(); });
}

void PlacesHeaderButton::set_theme(AppTheme theme) {
    theme_ = theme;
    update();
}

void PlacesHeaderButton::paintEvent(QPaintEvent *) {
    // AddFolder.ai, Copy.ai and NewWindow.ai, in AppTheme order.
    struct Inks { QRgb idle, hover, arrow_flash; };
    static constexpr std::array inks{
        Inks{0xB2B2B2, 0x5B5B5B, 0x043F61}, Inks{0xBAAF91, 0x8EB3C1, 0x043F61},
        Inks{0x526A70, 0x8EB3C1, 0x5DA5B5}, Inks{0x5B5B5B, 0xB2B2B2, 0x5DA5B5}};
    const auto &colors = inks.at(static_cast<std::size_t>(theme_));
    const auto keyboard_focus = hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange);
    const bool hover = isEnabled() && (underMouse() || keyboard_focus);
    // Hover must not change the destination color partway through the flash.
    const int elapsed = feedback_.state() == QAbstractAnimation::Running
                            ? feedback_.currentTime() : feedback_.duration();
    const auto ink_for = [&](QRgb flash) {
        QColor ink(colors.idle);
        if (!isEnabled()) {
            ink.setAlpha(96);
            return ink;
        }
        const bool fading = elapsed < fade_ms;
        const QColor accent(fading ? flash : colors.hover);
        const qreal amount = fading ? 1.0 - qreal(elapsed) / fade_ms
                                    : hover ? qreal(elapsed - fade_ms) / hover_return_ms : 0.0;
        const auto blend = [amount](int base, int tint) { return qRound(base + (tint - base) * amount); };
        return QColor(blend(ink.red(), accent.red()), blend(ink.green(), accent.green()),
                      blend(ink.blue(), accent.blue()), blend(ink.alpha(), accent.alpha()));
    };
    const auto ink = ink_for(0xFF7F00);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(QRectF(rect()).center());

    if (glyph_ == Glyph::add_favorite) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRect(QRectF(-7.75, -0.7, 15.5, 1.4));
        painter.drawRect(QRectF(-0.7, -7.75, 1.4, 15.5));
    } else if (glyph_ == Glyph::copy_address) {
        painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(-7.0, -3.0, 10, 10));
        painter.drawRect(QRectF(-3.0, -7.0, 10, 10));
    } else {
        painter.setPen(QPen(ink, 1.45, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(-6.85, -6.85, 13.7, 13.7));
        static constexpr QPointF arrow[]{
            {-2.99, -3.86}, {-4.44, -2.41}, {1.39, -2.41}, {-7.55, 6.54}, {-7.57, 7.57},
            {-6.55, 7.54}, {2.40, -1.41}, {2.40, 4.43}, {3.85, 2.98}, {3.85, -3.86}};
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink_for(colors.arrow_flash));
        painter.drawPolygon(arrow, static_cast<int>(std::size(arrow)));
    }
}

} // namespace vove::ui
