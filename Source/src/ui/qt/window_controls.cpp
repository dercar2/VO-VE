#include "window_controls.hpp"

#include "ui_text.hpp"

#include <QCoreApplication>
#include <QColor>
#include <QEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#ifdef Q_OS_MACOS
#include "macos_artwork.hpp"
#import <AppKit/NSWindow.h>
#import <AppKit/NSView.h>
#import <QuartzCore/CALayer.h>
#include <QGuiApplication>
#include <QShortcut>
#endif

#include <array>

namespace vove::ui {
namespace {

enum class Symbol { minimize, maximize, close };

constexpr auto captionInkProperty = "voveCaptionInk";

#ifdef Q_OS_MACOS
void update_window_corners(QWidget &widget) {
    if (!widget.internalWinId() || QGuiApplication::platformName() != QStringLiteral("cocoa") ||
        !widget.windowFlags().testFlag(Qt::FramelessWindowHint)) return;
    auto *view = reinterpret_cast<NSView *>(widget.internalWinId());
    NSWindow *window = view.window;
    if (!window) return;
    // Clip the native backing layer, not a pixel mask rebuilt on every resize.
    const bool rounded = !widget.isFullScreen() && !widget.isMaximized();
    view.wantsLayer = YES;
    view.layer.cornerRadius = rounded ? 9.0 : 0.0;
    view.layer.masksToBounds = rounded;
    [window invalidateShadow];
}
#endif

#ifndef Q_OS_MACOS
// Filled vector outlines and inks from design/window-controls.ai.
QPainterPath square(const QRectF &rect) {
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    path.addRect(rect);
    path.addRect(rect.adjusted(1.417, 1.417, -1.417, -1.417));
    return path;
}
#endif

class CaptionButton final : public QToolButton {
  public:
    CaptionButton(const Symbol symbol, QWidget *parent) : QToolButton(parent), symbol_(symbol) {
#ifdef Q_OS_MACOS
        setFixedSize(27, 30);
#else
        setFixedSize(30, 28);
#endif
        setAutoRaise(true);
        setFocusPolicy(Qt::StrongFocus);
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
#ifdef Q_OS_MACOS
        auto ink = palette().color(QPalette::Active, QPalette::Link);
        const bool active = isEnabled() &&
            (underMouse() || isDown() || (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)));
        if (active) {
            const bool light = palette().color(QPalette::Window).lightness() > 127;
            switch (symbol_) {
            case Symbol::close: ink = QColor(light ? "#C86862" : "#ED9087"); break;
            case Symbol::minimize: ink = QColor(light ? "#B2862D" : "#E8C06E"); break;
            case Symbol::maximize: ink = QColor(light ? "#529268" : "#82C89B"); break;
            }
        } else {
            ink.setAlpha(isEnabled() && window()->isActiveWindow() ? mac::quiet_ink_alpha : 108);
        }
        painter.translate(width() / 2.0, height() / 2.0);
        painter.setPen(QPen(ink, 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawEllipse(QPointF{}, 7.5, 7.5);
        if (symbol_ == Symbol::minimize) {
            painter.drawLine(-4, 0, 4, 0);
        } else if (symbol_ == Symbol::close) {
            painter.drawLine(-3, -3, 3, 3);
            painter.drawLine(-3, 3, 3, -3);
        } else {
            painter.drawLine(-3, 3, 3, -3);
            for (int i = 0; i < 2; ++i) {
                if (property("windowRestores").toBool())
                    painter.drawPolyline(QPolygonF{{1, -4}, {1, -1}, {4, -1}});
                else
                    painter.drawPolyline(QPolygonF{{0, -3}, {3, -3}, {3, 0}});
                painter.rotate(180);
            }
        }
#else
        auto ink = property(captionInkProperty).value<QColor>();
        if (!ink.isValid()) {
            ink = palette().color(QPalette::ButtonText);
        }
        if (underMouse() || isDown()) {
            auto hover = ink;
            hover.setAlpha(isDown() ? 70 : 30);
            painter.fillRect(rect(), hover);
        }
        painter.translate(width() / 2.0, height() / 2.0);
        if (symbol_ == Symbol::minimize) {
            painter.fillRect(QRectF(-6.059, 4.642, 12.118, 1.417), ink);
        } else if (symbol_ == Symbol::maximize) {
            if (property("windowRestores").toBool()) {
                const QRectF front(-6.059, -2.941, 9, 9);
                QPainterPath front_area;
                front_area.addRect(front);
                painter.fillPath(square(QRectF(-2.941, -6.059, 9, 9)).subtracted(front_area), ink);
                painter.fillPath(square(front), ink);
            } else {
                painter.fillPath(square(QRectF(-6.059, -6.059, 12.118, 12.118)), ink);
            }
        } else {
            QPainterPath cross;
            cross.setFillRule(Qt::WindingFill);
            cross.moveTo(-4.973, 5.9755);
            cross.lineTo(-5.975, 4.9735);
            cross.lineTo(4.973, -5.9755);
            cross.lineTo(5.975, -4.9735);
            cross.closeSubpath();
            cross.moveTo(4.973, 5.9755);
            cross.lineTo(-5.975, -4.9735);
            cross.lineTo(-4.973, -5.9755);
            cross.lineTo(5.975, 4.9735);
            cross.closeSubpath();
            painter.fillPath(cross, ink);
        }
#endif
        if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange)) {
            painter.setPen(QPen(palette().color(QPalette::Text), 1, Qt::DotLine));
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(QRectF(-12, -11, 24, 22));
        }
    }

  private:
    Symbol symbol_;
};

} // namespace

WindowControls::WindowControls(QWidget *window, QWidget *parent)
    : QWidget(parent), window_(window), minimize_(new CaptionButton(Symbol::minimize, this)),
      maximize_(new CaptionButton(Symbol::maximize, this)),
      close_(new CaptionButton(Symbol::close, this)) {
    setObjectName(QStringLiteral("windowControls"));
#ifdef Q_OS_MACOS
    // Request an alpha backing store before Qt creates the native Cocoa window.
    if (QGuiApplication::platformName() == QStringLiteral("cocoa"))
        window_->setAttribute(Qt::WA_TranslucentBackground);
    setFixedWidth(3 * 27);
#endif
    setLayoutDirection(Qt::LeftToRight);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    minimize_->setObjectName(QStringLiteral("windowMinimize"));
    maximize_->setObjectName(QStringLiteral("windowMaximize"));
    close_->setObjectName(QStringLiteral("windowClose"));
#ifdef Q_OS_MACOS
    for (auto *button : {close_, minimize_, maximize_}) {
#else
    for (auto *button : {minimize_, maximize_, close_}) {
#endif
        layout->addWidget(button);
    }
    connect(minimize_, &QToolButton::clicked, window_, &QWidget::showMinimized);
#ifdef Q_OS_MACOS
    // Double-clicking the title area still zooms within the workspace.
    const auto toggle_full_screen = [this] {
        if (QGuiApplication::platformName() == QStringLiteral("cocoa")) {
            // Let AppKit restore the previous zoom after the Dock returns.
            // Reapplying showMaximized() mid-transition can cover the Dock.
            auto *view = reinterpret_cast<NSView *>(window_->winId());
            [view.window toggleFullScreen:nil];
            return;
        }
        window_->setWindowState(window_->windowState() ^ Qt::WindowFullScreen);
    };
    auto *full_screen = new QShortcut(QKeySequence::FullScreen, this);
    full_screen->setAutoRepeat(false);
    connect(full_screen, &QShortcut::activated, this, toggle_full_screen);
    connect(maximize_, &QToolButton::clicked, this, toggle_full_screen);
#else
    connect(maximize_, &QToolButton::clicked, window_, [this] {
        if (window_->isMaximized() || window_->isFullScreen()) {
            window_->showNormal();
        } else {
            window_->showMaximized();
        }
    });
#endif
    connect(close_, &QToolButton::clicked, window_, &QWidget::close);
    window_->installEventFilter(this);
    update_state();
}

void WindowControls::set_theme(const AppTheme theme) {
    const std::array inks{qRgb(178, 178, 178), qRgb(91, 169, 179), qRgb(91, 169, 179),
                          qRgb(91, 91, 91)};
    for (auto *button : {minimize_, maximize_, close_}) {
        button->setProperty(captionInkProperty,
                            QColor(inks.at(static_cast<std::size_t>(theme))));
        button->update();
    }
}

QToolButton *WindowControls::maximize_button() const noexcept {
    return maximize_;
}

void WindowControls::update_state() {
#ifdef Q_OS_MACOS
    const auto restores = window_->isFullScreen();
    const auto toggle_label = restores
        ? QCoreApplication::translate("WindowControls", "Exit Full Screen")
        : QCoreApplication::translate("WindowControls", "Enter Full Screen");
#else
    const auto restores = window_->isMaximized() || window_->isFullScreen();
    const auto toggle_label = restores ? QCoreApplication::translate("WindowControls", "Restore")
                                       : QCoreApplication::translate("WindowControls", "Maximize");
#endif
    maximize_->setProperty("windowRestores", restores);
    const std::array labels{QCoreApplication::translate("WindowControls", "Minimize"),
                            toggle_label, ui_text(UiTextId::close)};
    std::size_t index{};
    for (auto *button : {minimize_, maximize_, close_}) {
        button->setToolTip(labels[index]);
        button->setAccessibleName(labels[index++]);
        button->update();
    }
}

bool WindowControls::eventFilter(QObject *watched, QEvent *event) {
#ifdef Q_OS_MACOS
    if (watched == window_ && (event->type() == QEvent::Show ||
                              event->type() == QEvent::WindowStateChange))
        update_window_corners(*window_);
#endif
    if (watched == window_ && event->type() == QEvent::WindowStateChange) {
        update_state();
    }
    return QWidget::eventFilter(watched, event);
}

void WindowControls::changeEvent(QEvent *event) {
    if (event->type() == QEvent::LanguageChange) {
        update_state();
    }
    QWidget::changeEvent(event);
}

} // namespace vove::ui
