// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJsonObject>
#include <QStringList>
#include <functional>

class FolderTab;
class Window;
class QMenu;
class QWidget;

// Right-click menus. On Windows the Explorer menu (ShellMenu) is shown, with Directory Maestro's own entries
// added to it; elsewhere, for remote folders or with args {"native": false}, Directory Maestro's own menu.
//
// Every menu is a list in context_menus.json (Customize Toolbars > Context Menus), in memory the
// config's "contextMenus": {"<menu id>": {"items": [...], ...}}. Items are written like toolbar items
// ("command", "args", "label", "icon", "type": "separator" | "menu" with "items", "platform") plus
//   "when": ["file" | "folder" | "anyFolder" | "single" | "multiple" | "clipboard" | "local" | "remote"
//            | "results"]   all must hold, else the entry is left out ("results": the list shows find results)
//   "patterns": "*.txt;*.md"   only when every item's name matches one
//   "id": the entry's object name (default: the command)
//   "disabled": true   the entry is left out (kept in the file; the editor's check box)
//   "locked": true     deleted and its command changed only in Expert mode (a lock in the editor; ToolbarBuilder::isLocked)
// "{target}" / "{targets}" in an argument stand for the item(s) the menu is for (the folder for the
// empty space, the drive's root for a drive button); "{targetDir}" for the folder {target} is in.
// The own menus ("files", "background", "drive") may say "explorer": false to never show the Explorer
// menu; the Windows additions ("windowsFiles", ...) say "position": "top" | "bottom".
namespace ContextMenu {

QStringList menuIds();                       // files, background, drive, folderTree, tab, windowsFiles, ... windowsFolderTree
QString menuTitle(const QString& id);        // for the editor
bool isWindowsAddition(const QString& id);   // windowsFiles, ...: entries added to Explorer's menu
QJsonObject definition(const QString& id);   // from the configuration (the built-in one if it has none)

QMenu* build(Window* l, const QStringList& paths, bool background, QWidget* parent);   // Directory Maestro's own menu
QMenu* buildMenu(Window* l, const QString& id, const QStringList& targets, QWidget* parent);
QMenu* buildForTab(Window* l, FolderTab* t, QWidget* parent);
void showForSelection(Window* l, bool native = true);   // command item.contextMenu
void showForFolder(Window* l, bool native = true);      // command folder.contextMenu (empty space)
void showForDrive(Window* l, const QString& root, bool native = true);   // right-click on a drive button
// Right-click on a folder in the Folder Tree: the Explorer menu for it (with "windowsFolderTree" added), else
// the "folderTree" menu; its entries get the folder as {target}. A drive's root gets the drive menu.
void showForTreeFolder(Window* l, const QString& path, bool native = true);
QMenu* buildForDrive(Window* l, const QString& root, QWidget* parent);  // Directory Maestro's own drive menu
// The entries' keys ("shortcut", as in toolbar items) as actions of the window: the key runs the entry for
// what the menu would be for now (Files: the selection; Tab: the current tab; the others: the current
// folder), only when its "when" holds. A toolbar or menu entry with the same key wins.
void registerKeys(Window* l);
void exec(QMenu* m);    // shows the menu at the cursor (or hands it to the test hook), then deletes it

// Tests: receives the menu instead of it being shown (QMenu::exec would block).
void setTestHook(std::function<void(QMenu*)> hook);

}
