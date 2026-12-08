#include "rename_interaction_guard.hpp"

#include "zoom_preview.hpp"

#include <QApplication>
#include <QDialog>
#include <QDropEvent>
#include <QPointer>
#include <QWheelEvent>
#include <QWindow>

#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <qt_windows.h>
#endif

namespace vove::ui {
namespace {

bool guarded_event(const QEvent &event) {
    if (event.isInputEvent()) return true;
    switch (event.type()) {
    case QEvent::Shortcut:
    case QEvent::ShortcutOverride:
    case QEvent::ContextMenu:
    case QEvent::InputMethod:
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop:
    case QEvent::ScrollPrepare:
    case QEvent::Scroll:
    case QEvent::Gesture:
    case QEvent::GestureOverride:
    case QEvent::ToolTip:
    case QEvent::WhatsThis:
    case QEvent::WhatsThisClicked:
    case QEvent::Close:
        return true;
    default:
        // Includes paint/layout, timers, focus notifications and drag-leave cleanup.
        return false;
    }
}

enum class Scope { owner, dialog, other };

class Guard final : public QObject
#ifdef Q_OS_WIN
                  , public QAbstractNativeEventFilter
#endif
{
  public:
    Guard(QDialog &dialog, ZoomPreview &canvas)
        : QObject(&dialog), dialog_(&dialog), owner_(canvas.window()), canvas_(&canvas),
          wayland_(QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        // A widget filter alone is too late for QWidgetWindow input routing and misses
        // shortcut events addressed to QAction/QShortcut rather than the focused widget.
        qApp->installEventFilter(this);
#ifdef Q_OS_WIN
        if (QGuiApplication::platformName() == QStringLiteral("windows"))
            qApp->installNativeEventFilter(this);
#endif
        connect(&dialog, &QDialog::finished, this, [this] { stop(); });
        connect(qApp, &QGuiApplication::focusWindowChanged, this, [this](QWindow *window) {
            if (active() && window && window == owner_->windowHandle() &&
                !QApplication::activePopupWidget() && !QApplication::activeModalWidget())
                dialog_->activateWindow();
        });
    }

  private:
    bool active() const { return !stopped_ && dialog_ && dialog_->isVisible() && owner_; }

    void stop() {
        if (stopped_) return;
        stopped_ = true;
        qApp->removeEventFilter(this);
#ifdef Q_OS_WIN
        qApp->removeNativeEventFilter(this);
#endif
        deleteLater();
    }

    Scope scope(const QObject *object) const {
        for (; object; object = object->parent()) {
            if (object == dialog_) return Scope::dialog;
            if (object == owner_) return Scope::owner;
            if (auto *window = qobject_cast<const QWindow *>(object)) {
                for (; window; window = window->parent(QWindow::IncludeTransients)) {
                    if (window == dialog_->windowHandle()) return Scope::dialog;
                    if (window == owner_->windowHandle()) return Scope::owner;
                    if (!window->parent() && window->type() != Qt::Popup) break;
                }
                break;
            }
            if (auto *widget = qobject_cast<const QWidget *>(object);
                widget && widget->isWindow() && widget->windowType() != Qt::Popup)
                break; // An independent top-level, even if parented to the same MainWindow.
        }
        return Scope::other;
    }

    bool wheel(QObject *watched, Scope target, QWheelEvent &event) {
        const QWidget *hit = nullptr;
        QPointF anchor;
        if (wayland_) {
            // Wayland has surface-local coordinates, not a desktop-wide hit test.
            if (target != Scope::owner) return false;
            QPointF pos = event.position();
            if (auto *widget = qobject_cast<QWidget *>(watched); widget && widget->window() == owner_)
                pos = widget->mapTo(owner_, pos);
            else if (watched != owner_->windowHandle())
                return true;
            hit = owner_->childAt(pos);
            if (canvas_) anchor = canvas_->mapFrom(owner_, pos);
        } else {
            // The platform may deliver the wheel to the focused dialog, not the hovered window.
            hit = QApplication::widgetAt(event.globalPosition().toPoint());
            if (canvas_) anchor = canvas_->mapFromGlobal(event.globalPosition());
        }
        if (canvas_ && canvas_->isEnabled() && hit &&
            (hit == canvas_ || canvas_->isAncestorOf(hit)) && !QApplication::activeModalWidget() &&
            !QApplication::activePopupWidget() && event.buttons() == Qt::NoButton) {
            (void)canvas_->zoom_from_wheel(event, anchor);
            return true; // Even an unused delta must not scroll an ancestor or acquire focus.
        }
        return target == Scope::owner || (hit && hit->window() == owner_);
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == dialog_ && event->type() == QEvent::Hide && !event->spontaneous()) {
            stop();
            return false;
        }
        if (!guarded_event(*event) || !active()) return false;
        const auto target = scope(watched);
        if (target == Scope::other) return false;

        // QPA can send grabbed popup input via the owner's QWindow. Leave the rename
        // menu and independent windows' popups alone; filter background widget replay.
        if (auto *popup = QApplication::activePopupWidget(); popup && scope(popup) != Scope::owner) {
            if (target == Scope::dialog || (watched->isWindowType() && event->isInputEvent()))
                return false;
        }
        if (event->type() == QEvent::Wheel) {
            if (!wheel(watched, target, *static_cast<QWheelEvent *>(event))) return false;
        } else if (target != Scope::owner) {
            return false;
        }
        switch (event->type()) {
        case QEvent::DragEnter:
        case QEvent::DragMove:
        case QEvent::Drop:
            static_cast<QDropEvent *>(event)->setDropAction(Qt::IgnoreAction);
            event->ignore();
            break;
        case QEvent::Close:
            // A menu that launched Rename may still be unwinding its popup grab.
            if (watched != owner_ && watched != owner_->windowHandle()) return false;
            event->ignore();
            break;
        case QEvent::ScrollPrepare:
            event->ignore();
            break;
        default:
            event->accept();
        }
        return true;
    }

#ifdef Q_OS_WIN
    bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override {
        if (type != "windows_generic_MSG" || !message || !result || !active()) return false;
        const auto *msg = static_cast<MSG *>(message);
        if (!msg->hwnd || msg->hwnd != reinterpret_cast<HWND>(owner_->internalWinId())) return false;
        // WindowFrame handles non-client clicks (including maximize) before QWidget events.
        switch (msg->message) {
        case WM_NCHITTEST:
            *result = HTCLIENT;
            return true;
        case WM_MOUSEACTIVATE:
            *result = MA_NOACTIVATE;
            return true;
        case WM_SYSCOMMAND:
            switch (msg->wParam & 0xfff0) {
            case SC_SIZE:
            case SC_MOVE:
            case SC_MINIMIZE:
            case SC_MAXIMIZE:
            case SC_RESTORE:
            case SC_CLOSE:
            case SC_KEYMENU:
            case SC_MOUSEMENU:
                *result = 0;
                return true;
            }
        }
        return false;
    }
#endif

    QPointer<QDialog> dialog_;
    QPointer<QWidget> owner_;
    QPointer<ZoomPreview> canvas_;
    bool wayland_;
    bool stopped_{};
};

} // namespace

void RenameInteractionGuard::install(QDialog &dialog, ZoomPreview &canvas) {
    new Guard(dialog, canvas);
}

} // namespace vove::ui
