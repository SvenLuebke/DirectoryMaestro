// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
class QMenu;
class QToolButton;

// The menus of Directory Maestro are toolbar buttons with drop-downs (no QMenuBar). This makes them behave like
// a menu bar: while one menu is open, moving the mouse onto another menu title opens that one
// (Preferences > Toolbars > Customize, "openMenusOnHover" in setup.json), and Left / Right
// go to the neighbouring menu.
namespace MenuHover {
void attach(QToolButton* button, QMenu* menu);
void setEnabled(bool on);   // mouse switching; the arrow keys always work
bool enabled();
}
