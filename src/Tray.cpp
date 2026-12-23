// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Layouts.h"
#include "Tray.h"
#include "Window.h"

#include <QApplication>
#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <QSystemTrayIcon>

namespace Tray {

static QPointer<QSystemTrayIcon> g_icon;
static QMenu* g_menu = nullptr;
static bool g_keepRunning = false;

bool available() { return QSystemTrayIcon::isSystemTrayAvailable(); }
QSystemTrayIcon* icon() { return g_icon; }
bool keepsRunning() { return g_icon && g_keepRunning; }

// A window window with two panes: a dark frame, a title strip, two light panes with a few "rows"
static QPixmap drawIcon(int s)
{
    QPixmap pm(s, s);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal m = s / 16.0;                    // one "pixel" of the 16 px design
    const QRectF frame(0.5 * m, 1.5 * m, 15 * m, 13 * m);
    QPainterPath outer;
    outer.addRoundedRect(frame, 1.6 * m, 1.6 * m);
    p.fillPath(outer, QColor(0x1f, 0x5f, 0xa8));
    const QRectF left(1.6 * m, 4.2 * m, 6.1 * m, 9.2 * m), right(8.3 * m, 4.2 * m, 6.1 * m, 9.2 * m);
    p.fillRect(left, QColor(0xf4, 0xf7, 0xfb));
    p.fillRect(right, QColor(0xf4, 0xf7, 0xfb));
    p.fillRect(QRectF(1.6 * m, 2.5 * m, 1.4 * m, 1.0 * m), QColor(0xff, 0xc1, 0x3b));   // a folder tab in the title
    if (s >= 24) {   // rows, only where there is room for them
        const QColor row(0x9a, 0xb4, 0xd4);
        for (int i = 0; i < 4; ++i) {
            const qreal y = left.top() + (1.2 + i * 2.0) * m;
            p.fillRect(QRectF(left.left() + 0.9 * m, y, (i % 2 ? 3.4 : 4.3) * m, 0.8 * m), row);
            p.fillRect(QRectF(right.left() + 0.9 * m, y, (i % 2 ? 4.3 : 3.0) * m, 0.8 * m), row);
        }
        p.fillRect(QRectF(left.left(), left.top() + 2.8 * m, left.width(), 1.6 * m), QColor(0xcf, 0xe0, 0xf5));   // selection
    }
    return pm;
}

QIcon appIcon()
{
    static QIcon icon;
    if (icon.isNull())
        for (int s : {16, 20, 24, 32, 40, 48, 64, 128, 256}) icon.addPixmap(drawIcon(s));
    return icon;
}

static Window* lastWindow()
{
    const QList<Window*> all = Window::all();
    if (QWidget* w = QApplication::activeWindow())
        for (Window* l : all) if (l == w->window()) return l;
    for (auto it = all.crbegin(); it != all.crend(); ++it)
        if ((*it)->isVisible()) return *it;
    return nullptr;
}

static void bringToFront(Window* l)
{
    if (l->isMinimized()) l->showNormal();
    else l->show();
    l->raise();
    l->activateWindow();
}

static bool g_sessionPending = false;   // openSessionOnFirstWindow

/// After a start in the notification area only (main, --tray): the first window the icon opens (a click, New
/// Window, a window from its menu) comes back with the last session, as a normal start would show it.
void openSessionOnFirstWindow() { g_sessionPending = true; }

static Window* openWindow()
{
    if (g_sessionPending) {
        g_sessionPending = false;
        return Layouts::openLastSession();
    }
    // the folder of the window closed last, else the home folder
    const QString last = QSettings().value("window/lastFolder").toString();
    return Window::openNew(!last.isEmpty() && QDir(last).exists() ? last : QDir::homePath());
}

void activate()
{
    if (Window* l = lastWindow()) bringToFront(l);
    else bringToFront(openWindow());
}

void quit()
{
    // the session is the window in use (closing the others one by one would leave the last one closed)
    Window* active = qobject_cast<Window*>(QApplication::activeWindow());
    if (!active && !Window::all().isEmpty()) active = Window::all().first();
    if (active && !qApp->property("maestroNoStateSave").toBool()) Layouts::saveSession(active);
    qApp->setProperty("maestroSessionSaved", true);
    QApplication::closeAllWindows();
    qApp->setProperty("maestroSessionSaved", false);   // a window stayed open: closing it later saves again
    for (Window* l : Window::all())
        if (l->isVisible()) return;   // one stayed open (running jobs, unsaved text): no quitting
    QApplication::quit();
}

static void fill(QMenu* m)
{
    m->clear();
    QAction* open = m->addAction(QApplication::translate("Tray", "New Window"));
    open->setObjectName("trayNewWindow");
    QObject::connect(open, &QAction::triggered, m, [] { bringToFront(openWindow()); });
    const QList<Window*> all = Window::all();
    bool any = false;
    for (Window* l : all) {
        if (!l->isVisible() && !l->isMinimized()) continue;
        if (!any) { m->addSeparator(); any = true; }
        QString title = l->windowTitle();
        if (title.size() > 60) title = title.left(57) + QStringLiteral("...");
        QAction* a = m->addAction(title.replace(u'&', QStringLiteral("&&")));
        a->setObjectName(QStringLiteral("trayWindow"));
        QPointer<Window> guard(l);
        QObject::connect(a, &QAction::triggered, m, [guard] { if (guard) bringToFront(guard); });
    }
    m->addSeparator();
    QAction* prefs = m->addAction(QApplication::translate("Tray", "Preferences..."));
    prefs->setObjectName("trayPreferences");
    QObject::connect(prefs, &QAction::triggered, m, [] {
        Window* l = lastWindow();
        if (!l) l = openWindow();
        bringToFront(l);
        l->openPreferences(QStringLiteral("tray"));
    });
    QAction* q = m->addAction(QApplication::translate("Tray", "Quit Directory Maestro"));
    q->setObjectName("trayQuit");
    QObject::connect(q, &QAction::triggered, m, [] { quit(); });
}

QMenu* buildMenu(QWidget* parent)
{
    auto* m = new QMenu(parent);
    m->setObjectName("trayMenu");
    fill(m);
    return m;
}

/// Shows or removes the icon and sets whether Directory Maestro keeps running without a window (only with the
/// icon). In Qt's test mode (tests, --screenshot) there is no icon: Windows remembers every program file that
/// showed one as an entry of its own in the taskbar settings, so a copy in the build folder would add one.
/// Called by DisplayConfig::applyGlobal.
void apply(bool show, bool keepRunning)
{
    g_keepRunning = keepRunning;
    if (show && available() && !QStandardPaths::isTestModeEnabled()) {
        if (!g_icon) {
            g_icon = new QSystemTrayIcon(appIcon(), qApp);
            g_icon->setObjectName("trayIcon");
            g_icon->setToolTip(QStringLiteral("Directory Maestro"));
            g_menu = new QMenu;   // a tray menu has no parent widget; deleted with the icon
            QObject::connect(g_menu, &QMenu::aboutToShow, g_menu, [] { fill(g_menu); });
            QObject::connect(g_icon, &QObject::destroyed, [] { delete g_menu; g_menu = nullptr; });
            g_icon->setContextMenu(g_menu);
            QObject::connect(g_icon, &QSystemTrayIcon::activated, g_icon, [](QSystemTrayIcon::ActivationReason r) {
                if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) activate();
            });
            g_icon->show();
        }
    } else if (g_icon) {
        delete g_icon;
    }
    // without the icon there would be no way back to a Directory Maestro that keeps running
    QApplication::setQuitOnLastWindowClosed(!keepsRunning());
}

}
