// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QJsonObject>

class Window;
class QAction;
class QMenu;
class QPoint;
class QRect;
class QToolBar;
class QWidget;

// Right-clicks on the bars around the file display:
//  - plain right-click: the Explorer menu on a drive button, nothing anywhere else
//  - Alt+right-click on a toolbar button, a menu entry or a drive button: an edit menu for that
//    entry (edit, Add > Button / Menu / Spacer / Separator after it, delete, hide the bar, customize)
//  - Alt+right-click on a bar's free space: Add (at the end of the bar), the list of bars to
//    show/hide, Customize Toolbars
//  - Alt+left-click on a button or menu entry: the small editor for it (ButtonEditDialog)
//  - Alt+left-click on a bar's free space: the same menu as Alt+right-click there (with Background Colour)
//  - Shift+Alt+left-click on a button or menu entry: a popup with its settings (showInfo)
//  - Alt held over a button or menu entry (no click): the same as a tooltip
//  - Alt+drag of a toolbar button: moves it to where it is dropped, in its bar or onto another bar (a line
//    shows where); Ctrl+Alt+drag puts a copy there (without the key: two buttons cannot share one).
//    Drive buttons and the entries of drop-down menus are not dragged.
namespace BarMenu {

// Remembers where an entry came from: bar id + index path in the config ("3", "2/0").
void tag(QAction* a, const QString& barId, const QString& path);
// Called for right-clicks that reach the window window. Returns true if the click was on a bar.
bool contextMenu(Window* l, const QPoint& globalPos, bool alt);
// Alt+right-click inside a toolbar's drop-down menu.
void watchMenu(QMenu* m, Window* l);
// The edit menu for one entry (not shown; tests and contextMenu() use it).
QMenu* editMenu(Window* l, const QString& barId, const QString& path, QWidget* parent);

// Config edits (saved at once; every window rebuilds its bars). Return false if the entry is gone.
bool removeItem(const QString& barId, const QString& path);
bool insertAfter(const QString& barId, const QString& path, const QString& type);   // "separator", "spacer"
bool insertAfter(const QString& barId, const QString& path, const QJsonObject& entry);
// At the end of the bar; returns the new entry's path ("" if the bar is not in the config)
QString appendItem(const QString& barId, const QJsonObject& entry);
QString itemType(const QString& barId, const QString& path);   // "", "menu", "separator", "spacer", "drives"; null if missing
QJsonObject item(const QString& barId, const QString& path);   // empty if missing
// A bar's background colour ("background" in its config, "#rrggbb"; "" = as the style draws it)
QString barBackground(const QString& barId);
bool setBarBackground(const QString& barId, const QString& color);   // saved at once, every window rebuilds
void chooseBarBackground(Window* l, const QString& barId);          // a colour dialog for it
bool replaceItem(const QString& barId, const QString& path, const QJsonObject& entry);
// The top-level entry fromPath of fromBar moved (or copied) to position toIndex of toBar (0 = first;
// past the end = last). Saved at once; every window rebuilds. False if an entry or bar is missing.
bool moveItem(const QString& fromBar, const QString& fromPath, const QString& toBar, int toIndex, bool copy = false);
// Where a drop at pos (the bar's coordinates) puts an entry: the index in the bar's config, and the line
// to show there (*line, the bar's coordinates)
int dropIndex(QToolBar* tb, const QPoint& pos, QRect* line = nullptr);
inline constexpr char kItemMime[] = "application/x-dirmaestro-toolbar-item";   // {"bar", "path"} of a dragged button
// The small editor for one button (ButtonEditDialog); menus, separators and drive buttons: Customize Toolbars
void editButton(Window* l, const QString& barId, const QString& path, const QString& removeOnCancel = QString());
// Alt+left-click on a toolbar button opens editButton() instead of running it (installed once, app-wide)
void installAltClick();
// Shift+Alt+click on a button or menu entry: a popup with what it is (label, command, key, icon, ...)
QString describe(const QString& barId, const QString& path);   // that text (HTML); empty if missing
QWidget* showInfo(const QString& barId, const QString& path, const QPoint& globalPos);

}
