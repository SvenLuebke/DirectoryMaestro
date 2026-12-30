// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QIcon>

class QMenu;
class QSystemTrayIcon;
class QWidget;
class Window;

// The tray icon (notification area): a click brings the last window to the front (or opens one), its
// menu has New Window, the open windows, Preferences and Quit. Preferences > General > Start and Tray Icon;
// "keep running" leaves Directory Maestro in the tray when the last window closes (only with the icon shown).
namespace Tray {

void apply(bool show, bool keepRunning);   // DisplayConfig::applyGlobal
bool keepsRunning();                       // the icon is shown and Directory Maestro stays when the last window closes
bool available();                          // the system has a tray
QSystemTrayIcon* icon();                   // null while not shown
QMenu* buildMenu(QWidget* parent);         // what the icon's menu shows (rebuilt each time it opens)
void activate();                           // what a click on the icon does
QIcon appIcon();                           // Directory Maestro's icon, drawn (window, taskbar, tray)
void quit();                               // closes every window, then ends Directory Maestro (also when it keeps running)
void openSessionOnFirstWindow();           // started in the tray only: the first window opened brings back the session
Window* openWindow();                      // a new window as New Window opens it (the session first, after a tray-only start)
void bringToFront(Window* l);              // shown, not minimized, raised and active

}
