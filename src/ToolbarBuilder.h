// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJsonObject>
#include <QString>
#include <QtCore/qnamespace.h>

class Window;
class QToolBar;

// Builds all toolbars of a window from a JSON description, so the "menu bar",
// the button bars and the drive bar are all the same kind of object.
// Configuration files (in the user config folder, e.g. ~/.config/SvenLuebke/Directory Maestro):
//   setup.json     which toolbars a window has (file, position, shown or hidden) + display settings
//   toolbar_menus.json    one file per toolbar: its title, style and items
//   toolbar_buttons.json
//   toolbar_drive.json
// In memory everything is one object, {"toolbars": [bar...], "display": {...}}, where each bar also
// carries "file", "area", "break" and "visible" from setup.json.
// Each function is described at its definition in ToolbarBuilder.cpp.
namespace ToolbarBuilder {

// ---- folders and files
// Settings files live in the selected layout's folder, <config>/layout/<name>/ ("Default" unless
// another one is selected; the selection is in <config>/current_layout.json). A file missing there
// comes from the Default layout, then from the built-in defaults.

QString configDir();
QString layoutsDir();
QString defaultLayoutDir();
QString currentLayoutFile();
QString currentLayout();
bool setCurrentLayout(const QString& name);
QString settingsDir();
QString userConfigPath();
QString ensureUserConfig();

// ---- reading and writing the configuration
QJsonObject loadConfig();
QJsonObject defaultConfig();
bool saveUserConfig(const QJsonObject& config);
bool saveConfigTo(const QString& dir, const QJsonObject& config);
bool readConfigFrom(const QString& dir, QJsonObject* out);
bool migrateConfig(QJsonObject& config);

// ---- toolbar files
QString toolbarFileName(const QString& typed);
QString proposedFileName(const QString& title);
/// The context menus (ContextMenu.h) are kept in this file of the layout folder, as "contextMenus" in memory.
inline QString contextMenusFile() { return QStringLiteral("context_menus.json"); }
/// Keys without a button: {"hotkeys": [ {"command", "args", "shortcut", "label"}, ... ]} -> cfg["hotkeys"].
inline QString hotkeysFile() { return QStringLiteral("hotkeys.json"); }

// ---- keys
QString commandShortcut(const QJsonObject& config, const QString& cmd);
void setCommandShortcut(QJsonObject& config, const QString& cmd, const QString& key);

// ---- building the bars of a window
void build(Window* window);
QString barPlacement(const QJsonObject& config);
void placeBars(Window* window, const QJsonObject& config);
QToolBar* pathBar(const QJsonObject& bar, Window* window, QWidget* parent);
void applyVisibility(Window* window);
void setToolbarVisible(const QString& id, bool visible);
void fillDrives(QToolBar* tb, Window* window);
void setDriveLabelChars(int chars);
QString driveLabel(const QString& label, int chars);

// ---- properties of an item (toolbar button, menu entry, key, context-menu entry)
bool platformMatches(const QJsonObject& o);
bool isMenu(const QJsonObject& o);
QString actionName(const QJsonObject& o);
// A click button: {"type": "clicks", "items": [...]}, one button on the bar whose entries are actions for the
// left, right and middle mouse button ("click": "left", "right", "middle"; absent = left).
bool isClickButton(const QJsonObject& o);
bool hasEntries(const QJsonObject& o);
QJsonObject withoutKeys(QJsonObject o);
Qt::MouseButton clickOf(const QJsonObject& o);
QString clickText(Qt::MouseButton button, const QString& what);
// Switching entries off without deleting them: "disabled": true leaves the entry out; "keyDisabled": true
// keeps a button but its key does nothing. Absent = on, so older files read as before.

bool isEnabled(const QJsonObject& o);
void setEnabled(QJsonObject& o, bool on);
bool isKeyEnabled(const QJsonObject& o);
QString keyText(const QJsonObject& o);
void setKeyEnabled(QJsonObject& o, bool on);
bool isActive(const QJsonObject& o);
// "locked": true: the action can be deleted, and its command changed, only in Expert mode (the shipped
// Open Location, ...). A menu is locked when it holds a locked action; a bar when one of its actions is.

bool isLocked(const QJsonObject& o);
bool anyLocked(const QJsonArray& items);
bool mayDelete(const QJsonObject& o);
QString lockedMessage();
}
