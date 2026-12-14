#pragma once
#include <QJsonObject>
#include <QString>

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
namespace ToolbarBuilder {
QString configDir();
// Settings files live in the selected layout's folder, <config>/layout/<name>/ ("Default" unless
// another one is selected; the selection is in <config>/current_layout.json). A file missing there
// comes from the Default layout, then from the built-in defaults.
QString layoutsDir();         // <config>/layout
QString defaultLayoutDir();   // <config>/layout/Default
QString currentLayoutFile();  // <config>/current_layout.json
QString currentLayout();      // "Default" if none (or a missing one) is selected
bool setCurrentLayout(const QString& name);
QString settingsDir();        // the selected layout's folder
QString userConfigPath();     // <settingsDir>/setup.json
QString ensureUserConfig();   // writes the settings there if missing; returns settingsDir() ("" on failure)
QJsonObject loadConfig();      // user files if valid, else built-in default; migrates toolbars.json once
QJsonObject defaultConfig();   // built-in default
bool saveUserConfig(const QJsonObject& config);   // writes setup.json and one file per toolbar
bool saveConfigTo(const QString& dir, const QJsonObject& config);   // the same files into another folder (layouts)
// A toolbar file name as typed, made safe: no folders or characters Windows refuses, ".json" added;
// "" when nothing usable is left or it would be setup.json.
QString toolbarFileName(const QString& typed);
// The file a toolbar gets when none was given: from its title ("Projects" -> toolbar_Projects.json)
QString proposedFileName(const QString& title);
bool readConfigFrom(const QString& dir, QJsonObject* out);          // setup.json + its toolbar files of a folder, unmigrated
void setToolbarVisible(const QString& id, bool visible);   // remembered in setup.json
// Brings a config written by an older version up to date (new menu entries, keys; one older than the
// oldest supported version gets the default toolbars). Returns true if it changed anything.
bool migrateConfig(QJsonObject& config);
// The key of the first menu/toolbar item running `cmd` ("" if none), and setting it (Preferences > Tabs)
QString commandShortcut(const QJsonObject& config, const QString& cmd);
void setCommandShortcut(QJsonObject& config, const QString& cmd, const QString& key);
void applyVisibility(Window* window);   // shows/hides the bars as configured (after restoreState)
void build(Window* window);
// "platform": "windows" | "linux" | "macos" | "unix" (comma separated) of an item or bar; none = everywhere
bool platformMatches(const QJsonObject& o);
// Switching entries off without deleting them (toolbar and menu entries, keys without a button, context
// menu entries): "disabled": true leaves the entry out; "keyDisabled": true keeps a button but its key
// does nothing. Absent = on, so older files read as before.
bool isEnabled(const QJsonObject& o);              // not "disabled"
void setEnabled(QJsonObject& o, bool on);
bool isKeyEnabled(const QJsonObject& o);           // not "keyDisabled" (the entry itself may still be off)
void setKeyEnabled(QJsonObject& o, bool on);
bool isActive(const QJsonObject& o);               // built at all: on, and for this platform
// The context menus (ContextMenu.h) are kept in this file of the layout folder, as "contextMenus" in memory
inline QString contextMenusFile() { return QStringLiteral("context_menus.json"); }
// Keys without a button: {"hotkeys": [ {"command", "args", "shortcut", "label"}, ... ]} -> cfg["hotkeys"]
inline QString hotkeysFile() { return QStringLiteral("hotkeys.json"); }
void fillDrives(QToolBar* tb, Window* window);
}
