// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "MenuHover.h"

#include <QAction>
#include <QEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <algorithm>

namespace MenuHover {

static bool s_enabled = true;
void setEnabled(bool on) { s_enabled = on; }
bool enabled() { return s_enabled; }

// The menu buttons of the same bar, left to right (as laid out, so moved items count as they look).
static QList<QToolButton*> siblings(QToolButton* b)
{
    QList<QToolButton*> out;
    QWidget* bar = b->parentWidget();
    if (!bar) return out;
    for (QToolButton* t : bar->findChildren<QToolButton*>(Qt::FindDirectChildrenOnly))
        if (t->menu() && t->popupMode() == QToolButton::InstantPopup && t->isVisible()) out << t;
    const bool vertical = qobject_cast<QToolBar*>(bar) && static_cast<QToolBar*>(bar)->orientation() == Qt::Vertical;
    std::sort(out.begin(), out.end(), [vertical](QToolButton* x, QToolButton* y) {
        return vertical ? x->y() < y->y() : x->x() < y->x();
    });
    return out;
}

class Switcher : public QObject
{
public:
    Switcher(QToolButton* b, QMenu* m) : QObject(m), m_button(b), m_menu(m) { m->installEventFilter(this); }

    static void openOther(QMenu* current, QToolButton* target, bool selectFirst)
    {
        current->hide();   // ends the old button's popup loop
        QPointer<QToolButton> t(target);
        QTimer::singleShot(0, target, [t, selectFirst] {
            if (!t || !t->menu()) return;
            if (selectFirst) {   // keyboard: the first entry is highlighted, like a menu bar
                QPointer<QMenu> m(t->menu());
                QTimer::singleShot(0, m, [m] {
                    if (!m) return;
                    for (QAction* a : m->actions())
                        if (a->isVisible() && a->isEnabled() && !a->isSeparator()) { m->setActiveAction(a); break; }
                });
            }
            t->showMenu();
        });
    }

protected:
    bool eventFilter(QObject*, QEvent* ev) override
    {
        if (!m_button) return false;
        if (ev->type() == QEvent::MouseMove && s_enabled) {
            const QPoint g = static_cast<QMouseEvent*>(ev)->globalPosition().toPoint();
            if (m_menu->rect().contains(m_menu->mapFromGlobal(g))) return false;
            for (QToolButton* t : siblings(m_button)) {
                if (t == m_button) continue;
                if (t->rect().contains(t->mapFromGlobal(g))) { openOther(m_menu, t, false); return true; }
            }
        } else if (ev->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent*>(ev)->key();
            if (key != Qt::Key_Left && key != Qt::Key_Right) return false;
            QAction* active = m_menu->activeAction();
            if (key == Qt::Key_Right && active && active->menu()) return false;   // opens the submenu
            const QList<QToolButton*> list = siblings(m_button);
            const int i = int(list.indexOf(m_button.data()));
            if (i < 0 || list.size() < 2) return false;
            const int next = (i + (key == Qt::Key_Right ? 1 : int(list.size()) - 1)) % int(list.size());
            openOther(m_menu, list.at(next), true);
            return true;
        }
        return false;
    }

private:
    QPointer<QToolButton> m_button;
    QMenu* m_menu;
};

void attach(QToolButton* button, QMenu* menu)
{
    new Switcher(button, menu);
}

} // namespace MenuHover
