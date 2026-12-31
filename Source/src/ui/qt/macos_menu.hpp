#pragma once

#include "catalog_tool_button.hpp"
#include "drag_views.hpp"
#include "navigation_button.hpp"
#include "toolbar_fields.hpp"
#include "ui_text.hpp"
#include "window_controls.hpp"
#include "window_shell.hpp"

#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QKeySequence>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QShortcut>
#include <QTextCursor>
#include <QTextEdit>
#include <QToolButton>
#include <QtAlgorithms>

#include <type_traits>
#include <utility>

namespace vove::ui {
namespace macos_menu {

// These headings have no equivalents in the shared, digest-checked translation pack.
struct Headings {
    const char *file, *edit, *view, *go, *window, *help, *interface_title, *select_all;
    const char *local, *global;
};

inline Headings headings(AppLanguage language) {
    switch (language) {
    case AppLanguage::russian:
        return {"Файл", "Правка", "Вид", "Переход", "Окно", "Справка", "Интерфейс", "Выбрать всё",
                "Локально", "Глобально"};
    case AppLanguage::chinese_simplified:
        return {"文件", "编辑", "显示", "前往", "窗口", "帮助", "界面", "全选", "本地", "全局"};
    case AppLanguage::arabic:
        return {"ملف", "تحرير", "عرض", "انتقال", "نافذة", "مساعدة", "الواجهة", "تحديد الكل", "محلي", "شامل"};
    case AppLanguage::english:
        break;
    }
    return {"File", "Edit", "View", "Go", "Window", "Help", "Interface", "Select All", "Local", "Global"};
}

inline QAction *item(QMenu *menu, const QString &text, QAction::MenuRole role = QAction::NoRole) {
    auto *action = new QAction(text, menu);
    action->setMenuRole(role);
    menu->addAction(action);
    return action;
}

// AppKit displays the equivalent, but the original widget action or QShortcut
// remains the only Qt shortcut in the viewer (including its focus restrictions).
inline void equivalent(QAction *action, const QKeySequence &keys) {
    action->setShortcutContext(Qt::WidgetShortcut);
    action->setShortcut(keys);
}

template <typename Editor>
bool edit_text(Editor *editor, QKeySequence::StandardKey key, bool execute) {
    switch (key) {
    case QKeySequence::Cut:
    case QKeySequence::Copy:
        if constexpr (std::is_same_v<Editor, QLineEdit>) {
            if (editor->echoMode() != QLineEdit::Normal || !editor->hasSelectedText()) return false;
        } else if (!editor->textCursor().hasSelection()) {
            return false;
        }
        if (key == QKeySequence::Cut && editor->isReadOnly()) return false;
        if (execute) {
            if (key == QKeySequence::Cut) editor->cut();
            else editor->copy();
        }
        return true;
    case QKeySequence::Paste:
        if (editor->isReadOnly()) return false;
        if constexpr (std::is_same_v<Editor, QLineEdit>) {
            const auto *mime = QApplication::clipboard()->mimeData();
            if (!mime || !mime->hasText()) return false;
        } else if (!editor->canPaste()) {
            return false;
        }
        if (execute) editor->paste();
        return true;
    case QKeySequence::SelectAll:
        if (execute) editor->selectAll();
        return true;
    default:
        return false;
    }
}

class MenuBar final : public QMenuBar {
  public:
    MenuBar(QMainWindow &owner, const ViewerWidgets &w) : QMenuBar(&owner), path_(w.pathEdit) {
        setNativeMenuBar(true);
        file_ = addMenu(QString());
        edit_ = addMenu(QString());
        view_ = addMenu(QString());
        go_ = addMenu(QString());
        window_ = addMenu(QString());
        help_ = addMenu(QString());

        // Cocoa merges these roles into its own application menu. Leave Services,
        // Hide, Show All and Quit (including the normal close checks) to the system.
        application_item(w.aboutAction, QAction::AboutRole);
        application_item(w.updateAction, QAction::ApplicationSpecificRole);
        application_item(w.settingsAction, QAction::PreferencesRole)
            ->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma));
        application_item(w.componentsAction, QAction::ApplicationSpecificRole);
        help_->addAction(w.donateAction);
        help_->addAction(w.reportIssueAction);

        file_->addAction(w.newWindowAction);
        file_->addAction(w.chooseFolderAction);
        file_->addAction(w.createFolderAction);
        file_->addSeparator();
        catalog_item(file_, w.renameAction, w.listView);
        catalog_item(file_, w.deleteAction, w.listView);
        file_->addSeparator();
        close_ = item(file_, {});
        close_->setShortcut(QKeySequence::Close);
        connect(close_, &QAction::triggered, &owner, &QWidget::close);

        edit_item(QKeySequence::Cut, w.cutObjectsAction, w.listView);
        edit_item(QKeySequence::Copy, w.copyObjectsAction, w.listView);
        edit_item(QKeySequence::Paste, w.pasteObjectsAction, w.listView);
        selectAll_ = edit_item(QKeySequence::SelectAll, nullptr, w.listView);
        edit_->addSeparator();
        catalog_item(edit_, w.copyPathsAction, w.listView);

        button_item(view_, w.smallerThumbnailsButton, QKeySequence::ZoomOut);
        button_item(view_, w.largerThumbnailsButton, QKeySequence::ZoomIn);
        button_item(view_, w.recursiveViewButton);
        button_item(view_, w.refreshButton);
        view_->addSeparator();
        themes_ = view_->addMenu(QString());
        auto *group = new QActionGroup(themes_);
        for (auto *button : w.themeButtons->buttons()) {
            auto *action = button_item(themes_, button);
            group->addAction(action);
            connect(button, &QAbstractButton::toggled, action, &QAction::setChecked);
        }
        languages_ = view_->addMenu(QString());
        languages_->addActions(w.languageActions->actions());
        view_->addSeparator();
        button_item(view_, w.windowControls->maximize_button(), QKeySequence::FullScreen);

        back_ = button_item(go_, w.backButton);
        forward_ = button_item(go_, w.forwardButton);
        up_ = button_item(go_, w.upButton);
        go_->addSeparator();
        go_->addMenu(w.historyMenu);

        minimize_ = item(window_, {});
        minimize_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_M));
        connect(minimize_, &QAction::triggered, &owner, &QWidget::showMinimized);
        window_->addSeparator();
        connect(window_, &QMenu::aboutToShow, this, &MenuBar::list_windows);
        retranslate(w);
    }

    void retranslate(const ViewerWidgets &w) {
        const auto *checked = w.languageActions->checkedAction();
        const auto names = headings(checked ? static_cast<AppLanguage>(checked->data().toInt())
                                            : AppLanguage::english);
        file_->setTitle(QString::fromUtf8(names.file));
        edit_->setTitle(QString::fromUtf8(names.edit));
        view_->setTitle(QString::fromUtf8(names.view));
        go_->setTitle(QString::fromUtf8(names.go));
        window_->setTitle(QString::fromUtf8(names.window));
        help_->setTitle(QString::fromUtf8(names.help));
        themes_->setTitle(QString::fromUtf8(names.interface_title));
        languages_->setTitle(w.languageMenu->title());
        w.historyMenu->setTitle(w.historyButton->accessibleName());
        // build_ui precedes connect_presentation, which creates these shortcuts.
        if (w.backShortcut) equivalent(back_, w.backShortcut->key());
        if (w.forwardShortcut) equivalent(forward_, w.forwardShortcut->key());
        if (w.upShortcut) equivalent(up_, w.upShortcut->key());
        selectAll_->setText(QString::fromUtf8(names.select_all));
        close_->setText(ui_text(UiTextId::close));
        minimize_->setText(QCoreApplication::translate("WindowControls", "Minimize"));
        for (const auto &[action, button] : buttons_) action->setText(button->accessibleName());
    }

  private:
    QAction *application_item(QAction *source, QAction::MenuRole role) {
        auto *action = item(help_, source->text(), role);
        action->setEnabled(source->isEnabled());
        connect(source, &QAction::changed, action, [source, action] {
            action->setText(source->text());
            action->setEnabled(source->isEnabled());
        });
        // A merged NSMenuItem may survive a change of key window.
        connect(action, &QAction::triggered, this, [name = source->objectName()] {
            auto *active = qobject_cast<QMainWindow *>(QApplication::activeWindow());
            if (!active || !dynamic_cast<MenuBar *>(active->menuWidget())) return;
            if (auto *target = active->findChild<QAction *>(name); target && target->isEnabled())
                target->trigger();
        });
        return action;
    }

    QAction *button_item(QMenu *menu, QAbstractButton *button, const QKeySequence &keys = {}) {
        auto *action = item(menu, button->accessibleName());
        buttons_.emplaceBack(action, button);
        equivalent(action, keys);
        action->setCheckable(button->isCheckable());
        action->setChecked(button->isChecked());
        connect(menu, &QMenu::aboutToShow, action, [action, button] {
            action->setText(button->accessibleName());
            action->setEnabled(button->isEnabled());
            action->setChecked(button->isChecked());
        });
        connect(action, &QAction::triggered, button, &QAbstractButton::click);
        return action;
    }

    static void catalog_item(QMenu *menu, QAction *source, CatalogView *grid) {
        auto *action = item(menu, source->text());
        equivalent(action, source->shortcut());
        const auto sync = [source, action, grid] {
            action->setText(source->text());
            action->setEnabled(grid->hasFocus() && source->isEnabled());
        };
        sync();
        connect(source, &QAction::changed, action, sync);
        connect(menu, &QMenu::aboutToShow, action, sync);
        connect(action, &QAction::triggered, source, [source, grid] {
            if (grid->hasFocus() && source->isEnabled()) source->trigger();
        });
    }

    QAction *edit_item(QKeySequence::StandardKey key, QAction *source, CatalogView *grid) {
        auto *action = item(edit_, source ? source->text() : QString());
        equivalent(action, key);
        if (source) connect(source, &QAction::changed, action, [source, action] {
            action->setText(source->text());
        });
        // Validate again on activation. No selection, a protected field or a
        // read-only editor must never fall back to the catalog selection.
        const auto route = [key, source, grid](bool execute) {
            auto *focus = QApplication::focusWidget();
            if (!focus || !focus->isEnabled() || focus->window() != grid->window()) return false;
            if (auto *line = qobject_cast<QLineEdit *>(focus)) return edit_text(line, key, execute);
            if (auto *text = qobject_cast<QTextEdit *>(focus)) return edit_text(text, key, execute);
            if (auto *plain = qobject_cast<QPlainTextEdit *>(focus)) return edit_text(plain, key, execute);
            if (key == QKeySequence::SelectAll) {
                if (focus != grid) return false;
                if (execute) grid->selectAll();
                return true;
            }
            // Paste is also registered on the tree and Favorites by WindowShell.
            if (!source->isEnabled() || !focus->actions().contains(source)) return false;
            if (execute) source->trigger();
            return true;
        };
        connect(edit_, &QMenu::aboutToShow, action, [action, route] { action->setEnabled(route(false)); });
        connect(action, &QAction::triggered, action, [route] { route(true); });
        return action;
    }

    void list_windows() {
        qDeleteAll(windowItems_);
        windowItems_.clear();
        for (auto *widget : QApplication::topLevelWidgets()) {
            auto *target = qobject_cast<QMainWindow *>(widget);
            if (!target || !target->isVisible()) continue;
            auto *bar = dynamic_cast<MenuBar *>(target->menuWidget());
            if (!bar) continue;
            auto title = bar->path_->property("committedLocation").toString();
            if (title.isEmpty()) title = target->windowTitle();
            auto *action = item(window_, title.replace(QLatin1Char('&'), QStringLiteral("&&")));
            windowItems_.append(action);
            action->setCheckable(true);
            action->setChecked(target->isActiveWindow());
            connect(action, &QAction::triggered, target, [target] {
                target->setWindowState(target->windowState() & ~Qt::WindowMinimized);
                target->raise();
                target->activateWindow();
            });
        }
    }

    QLineEdit *path_;
    QMenu *file_, *edit_, *view_, *go_, *window_, *help_, *themes_, *languages_;
    QAction *close_, *minimize_, *selectAll_, *back_, *forward_, *up_;
    QList<std::pair<QAction *, QAbstractButton *>> buttons_;
    QList<QAction *> windowItems_;
};

} // namespace macos_menu

inline void install_macos_menu(QMainWindow &window, const ViewerWidgets &w) {
    if (dynamic_cast<macos_menu::MenuBar *>(window.menuWidget())) return;
    auto *bar = new macos_menu::MenuBar(window, w);
    window.setMenuBar(bar);
    if (!bar->isNativeMenuBar()) bar->hide();
}

inline void retranslate_macos_menu(QMainWindow &window, const ViewerWidgets &w) {
    if (auto *bar = dynamic_cast<macos_menu::MenuBar *>(window.menuWidget())) bar->retranslate(w);
}

} // namespace vove::ui
