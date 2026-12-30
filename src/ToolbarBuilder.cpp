// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ContextMenu.h"
#include "UtilsJson.h"
#include "Messages.h"
#include "SftpUi.h"
#include <QPointer>
#include "ToolbarBuilder.h"
#include <QCoreApplication>
#include "BarMenu.h"
#include "CommandRegistry.h"
#include "DisplayConfig.h"
#include "FilePane.h"
#include "Icons.h"
#include "Window.h"
#include "MountWatcher.h"
#include "PathEdit.h"
#include "Platform.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QKeySequence>
#include <functional>
#include <algorithm>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include "MenuHover.h"
#include <QSet>
#include <QStandardPaths>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QContextMenuEvent>
#include <QHash>
#include <QMouseEvent>
#include <QTimer>
#include <QColor>
#include <QRegularExpression>
#include <QSettings>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <QFileIconProvider>
#endif

namespace ToolbarBuilder {

/// The program's own config folder (Qt's AppConfigLocation). Returns e.g. "C:/Users/me/AppData/Local/SvenLuebke/Directory Maestro".
QString configDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

/// `<config>/layout`: the folder holding one folder per layout.
QString layoutsDir() { return configDir() + QStringLiteral("/layout"); }
/// `<config>/layout/Default`: the layout used when none is selected, and the fallback for missing files.
QString defaultLayoutDir() { return layoutsDir() + QStringLiteral("/Default"); }
/// `<config>/current_layout.json`: which layout is selected (`{"layout": "<name>"}`).
QString currentLayoutFile() { return configDir() + QStringLiteral("/current_layout.json"); }

/// Whether n can be a layout's folder name: not empty, at most 60 characters, no \ / : * ? " < > |, no
/// leading dot or blanks. Used by currentLayout and setCurrentLayout. Example: validLayoutName("Work") is true
static bool validLayoutName(const QString& n)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|]"));
    return !n.isEmpty() && n.size() <= 60 && !n.contains(bad) && !n.startsWith('.') && n == n.trimmed();
}

/// The selected layout's name; "Default" when none is selected or the selected one's folder is missing.
QString currentLayout()
{
    const QString n = UtilsJson::read(currentLayoutFile()).value("layout").toString();
    if (validLayoutName(n) && QFileInfo(layoutsDir() + '/' + n).isDir()) return n;
    return QStringLiteral("Default");
}

/// The selected layout's folder, where the settings are read and written.
QString settingsDir() { return layoutsDir() + '/' + currentLayout(); }
/// `<settingsDir>/setup.json`: the main settings file.
QString userConfigPath() { return settingsDir() + "/setup.json"; }

/// The file name part only, so a setup.json can never point outside its folder.
/// Example: safeName("../x/toolbar_a.json") == "toolbar_a.json"
static QString safeName(const QString& file) { return QFileInfo(file).fileName(); }

/// Selects a layout (written to current_layout.json). Expects a plain name (no \ / : * ? " < > |, at most 60 characters);
/// returns false for an unusable name or when the file can't be written. Example: setCurrentLayout("Work")
bool setCurrentLayout(const QString& name)
{
    if (!validLayoutName(name)) return false;
    QDir().mkpath(configDir());
    return UtilsJson::write(currentLayoutFile(), QJsonObject{{"layout", name}});
}

/// Reads file of layout folder dir into *out. Missing or broken there and fallback: from the Default layout,
/// then from the built-in defaults (not setup.json), and *borrowed is set. False when none could be read.
/// Used by assemble only.
static bool readWithFallback(const QString& dir, const QString& file, QJsonObject* out, bool fallback, bool* borrowed)
{
    if (QFile::exists(dir + '/' + file) && UtilsJson::read(dir + '/' + file, out)) return true;
    if (!fallback) return false;
    *borrowed = true;
    if (QDir(dir) != QDir(defaultLayoutDir()) && UtilsJson::read(defaultLayoutDir() + '/' + file, out)) return true;
    return file != QLatin1String("setup.json") && QFile::exists(":/defaults/" + file)
           && UtilsJson::read(":/defaults/" + file, out);
}

/// Builds the in-memory config from folder dir: setup.json, the toolbar files it lists (each gets "file",
/// "area", "break", "visible"), context_menus.json, hotkeys.json. fallback: missing files are borrowed
/// (readWithFallback), and *incomplete tells that one was. A toolbar file that can't be read is skipped
/// with a warning. False without a setup.json. Used by loadConfig, defaultConfig and readConfigFrom.
static bool assemble(const QString& dir, QJsonObject* out, bool fallback = true, bool* incomplete = nullptr)
{
    bool borrowed = false;
    if (!incomplete) incomplete = &borrowed;
    QJsonObject setup;
    if (!readWithFallback(dir, QStringLiteral("setup.json"), &setup, fallback, incomplete)) return false;
    QJsonArray bars;
    for (const QJsonValue& v : setup.value("toolbars").toArray()) {
        const QJsonObject e = v.toObject();
        const QString file = safeName(e.value("file").toString());
        QJsonObject bar;
        if (file.isEmpty() || !readWithFallback(dir, file, &bar, fallback, incomplete)) {
            Messages::add(QObject::tr("setup.json: the toolbar file \"%1\" is missing or invalid and was skipped").arg(file), Messages::Level::Warning);
            continue;
        }
        bar["file"] = file;
        bar["area"] = e.value("area").toString("top");
        if (e.value("break").toBool()) bar["break"] = true; else bar.remove("break");
        bar["visible"] = e.value("visible").toBool(true);
        if (e.contains("platform")) bar["platform"] = e.value("platform");
        bars << bar;
    }
    QJsonObject cfg = setup;
    cfg["toolbars"] = bars;
    // the context menus (ContextMenu.h): a file of their own, borrowed like the toolbar files when missing
    QJsonObject menus;
    if (readWithFallback(dir, contextMenusFile(), &menus, fallback, incomplete)) cfg["contextMenus"] = menus;
    else cfg.remove("contextMenus");
    QJsonObject keys;   // the keys without a button, the same way
    if (readWithFallback(dir, hotkeysFile(), &keys, fallback, incomplete)) cfg["hotkeys"] = keys.value("hotkeys").toArray();
    else cfg.remove("hotkeys");
    *out = cfg;
    return true;
}

/// The built-in configuration (the shipped resources/*.json), as loadConfig() returns it.
QJsonObject defaultConfig()
{
    QJsonObject o;
    assemble(":/defaults", &o, false);
    return o;
}

/// The file a toolbar is saved to: its "file", else one from its id (the shipped bars keep their old names).
/// Example: fileForBar({{"id", "my bar"}}) == "toolbar_my_bar.json". Used by saveConfigTo.
static QString fileForBar(const QJsonObject& bar)
{
    const QString f = safeName(bar.value("file").toString());
    if (!f.isEmpty()) return f;
    const QString id = bar.value("id").toString();
    if (id == "drives") return QStringLiteral("toolbar_drive.json");
    if (id == "netdrives") return QStringLiteral("toolbar_netdrive.json");
    if (id == "fileops") return QStringLiteral("toolbar_fileops.json");
    QString clean;
    for (const QChar c : id) clean += (c.isLetterOrNumber() || c == '_' || c == '-') ? c : QChar('_');
    return QStringLiteral("toolbar_%1.json").arg(clean.isEmpty() ? QStringLiteral("bar") : clean);
}

/// Writes config into the selected layout's folder (saveConfigTo(settingsDir(), config)).
bool saveUserConfig(const QJsonObject& config) { return saveConfigTo(settingsDir(), config); }

/// setup.json and the files it lists, from dir (missing ones from Default, then built in), not migrated.
/// Returns false when no setup.json can be read. Example: QJsonObject c; if (readConfigFrom(dir, &c)) ...
bool readConfigFrom(const QString& dir, QJsonObject* out) { return assemble(dir, out); }

/// A toolbar file name as typed, made safe: no folders or characters Windows refuses, ".json" added;
/// "" when nothing usable is left or it would be setup.json. Example: toolbarFileName("my/bar") == "my_bar.json"
QString toolbarFileName(const QString& typed)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]"));
    QString f = typed.trimmed();
    f.replace(bad, QStringLiteral("_"));
    while (f.startsWith(u'.')) f.remove(0, 1);   // no hidden files, no ".."
    if (f.isEmpty() || f.compare(QStringLiteral(".json"), Qt::CaseInsensitive) == 0) return {};
    if (!f.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) f += QStringLiteral(".json");
    if (f.compare(QStringLiteral("setup.json"), Qt::CaseInsensitive) == 0) return {};
    if (f.compare(contextMenusFile(), Qt::CaseInsensitive) == 0) return {};
    if (f.compare(hotkeysFile(), Qt::CaseInsensitive) == 0) return {};
    return f;
}

/// The file a toolbar gets when none was given, from its title. Example: proposedFileName("Projects") == "toolbar_Projects.json"
QString proposedFileName(const QString& title)
{
    QString clean;
    for (const QChar c : title.trimmed()) clean += (c.isLetterOrNumber() || c == '_' || c == '-') ? c : QChar('_');
    while (clean.contains(QStringLiteral("__"))) clean.replace(QStringLiteral("__"), QStringLiteral("_"));
    return QStringLiteral("toolbar_%1.json").arg(clean.isEmpty() ? QStringLiteral("bar") : clean);
}

/// Writes config into dir: setup.json, one file per toolbar, context_menus.json, hotkeys.json; a toolbar
/// file setup.json no longer lists is removed. Returns false if any file could not be written.
/// Example: saveConfigTo(layoutsDir() + "/Work", loadConfig())
bool saveConfigTo(const QString& dir, const QJsonObject& config)
{
    QDir().mkpath(dir);
    // the toolbar files the folder's setup lists now: one no longer used afterwards (renamed, deleted) goes
    QStringList before;
    for (const QJsonValue& e : UtilsJson::read(dir + QStringLiteral("/setup.json")).value("toolbars").toArray())
        if (const QString n = safeName(e.toObject().value("file").toString()); !n.isEmpty()) before << n;
    QJsonArray entries;
    QStringList used;
    used << contextMenusFile();   // never a toolbar's file
    used << hotkeysFile();
    bool ok = true;
    for (const QJsonValue& v : config.value("toolbars").toArray()) {
        QJsonObject bar = v.toObject();
        QString file = fileForBar(bar);
        for (int n = 2; used.contains(file, Qt::CaseInsensitive); ++n)   // two bars never share a file
            file = QFileInfo(fileForBar(bar)).completeBaseName() + QStringLiteral("_%1.json").arg(n);
        used << file;
        QJsonObject e{{"file", file}, {"area", bar.value("area").toString("top")}, {"visible", bar.value("visible").toBool(true)}};
        if (bar.value("break").toBool()) e["break"] = true;
        if (bar.contains("platform")) e["platform"] = bar.value("platform");
        entries << e;
        for (const char* k : {"file", "area", "break", "visible", "platform"}) bar.remove(QLatin1String(k));
        ok = UtilsJson::write(dir + '/' + file, bar) && ok;
    }
    QJsonObject setup = config;
    setup["toolbars"] = entries;
    if (setup.contains("contextMenus")) {
        ok = UtilsJson::write(dir + '/' + contextMenusFile(), setup.value("contextMenus").toObject()) && ok;
        setup.remove("contextMenus");
    }
    if (setup.contains("hotkeys")) {
        ok = UtilsJson::write(dir + '/' + hotkeysFile(), QJsonObject{{"hotkeys", setup.value("hotkeys").toArray()}}) && ok;
        setup.remove("hotkeys");
    }
    const bool written = UtilsJson::write(dir + "/setup.json", setup) && ok;   // written last: it only refers to files that exist
    if (written)
        for (const QString& old : std::as_const(before))
            if (!used.contains(old, Qt::CaseInsensitive) && old.compare(QStringLiteral("setup.json"), Qt::CaseInsensitive) != 0)
                QFile::remove(dir + '/' + old);
    return written;
}

/// Writes the settings files into settingsDir() if setup.json is not there yet (first start).
/// Returns settingsDir(), or "" when they could not be written.
QString ensureUserConfig()
{
    if (!QFile::exists(userConfigPath()) && !saveUserConfig(loadConfig())) return {};
    return settingsDir();
}

static constexpr int kConfigVersion = 51;      // raised for each change that saved configurations need too
static constexpr int kMinConfigVersion = 35;   // older ones get the default toolbars (no step-by-step upgrade)

/// Whether items, or a menu inside them, has an entry running cmd. Used by the migration steps.
static bool hasCommand(const QJsonArray& items, const QString& cmd)
{
    for (const QJsonValue& v : items) {
        const QJsonObject o = v.toObject();
        if (o.value("command").toString() == cmd) return true;
        if (hasCommand(o.value("items").toArray(), cmd)) return true;
    }
    return false;
}

/// Inserts {"command": cmd} into the top-level menu called `menuLabel` of the "menus" bar, after `after`
/// (or at the start), unless the command is in that menu already. The user's own arrangement is kept.
/// The menu is found by its label, or (renamed/translated menus) by a command it is known to contain.
/// Used by migration steps and setCommandShortcut. Example: addToMenu(cfg, "File", Cmd::FileCopy, cmd, QString())
static void addToMenu(QJsonObject& cfg, const QString& menuLabel, const QString& anchorCmd,
                      const QString& cmd, const QString& after)
{
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (int pass = 0; pass < 2; ++pass)
    for (int b = 0; b < bars.size(); ++b) {
        QJsonObject bar = bars[b].toObject();
        QJsonArray items = bar.value("items").toArray();
        for (int m = 0; m < items.size(); ++m) {
            QJsonObject menu = items[m].toObject();
            if (!isMenu(menu)) continue;
            const bool hit = pass == 0 ? (bar.value("id").toString() == "menus" && menu.value("label").toString() == menuLabel)
                                       : hasCommand(menu.value("items").toArray(), anchorCmd);
            if (!hit) continue;
            QJsonArray entries = menu.value("items").toArray();
            if (hasCommand(entries, cmd)) return;
            int at = 0;
            for (int i = 0; i < entries.size(); ++i)
                if (!after.isEmpty() && entries[i].toObject().value("command").toString() == after) at = i + 1;
            entries.insert(at, QJsonObject{{"command", cmd}});
            menu["items"] = entries;
            items[m] = menu;
            bar["items"] = items;
            bars[b] = bar;
            cfg["toolbars"] = bars;
            return;
        }
    }
}

/// Drops separators at the start, at the end and next to each other, in items itself. For migration steps
/// (none uses it at the moment).
[[maybe_unused]] static void tidySeparators(QJsonArray& items)
{
    QJsonArray out;
    for (const QJsonValue& v : std::as_const(items)) {
        const bool sep = v.toObject().value("type").toString() == "separator";
        if (sep && (out.isEmpty() || out.last().toObject().value("type").toString() == "separator")) continue;
        out.append(v);
    }
    while (!out.isEmpty() && out.last().toObject().value("type").toString() == "separator") out.removeLast();
    items = out;
}

/// Calls fn for each item of items and, inside menus, their items, depth first; fn may change the item.
/// Stops when fn returns true, and returns true then. Example: forEachItem(items, [](QJsonObject& o) { o.remove("shortcut"); return false; })
static bool forEachItem(QJsonArray& items, const std::function<bool(QJsonObject&)>& fn)
{
    for (int i = 0; i < items.size(); ++i) {
        QJsonObject o = items[i].toObject();
        bool done = fn(o);
        if (!done && o.contains("items")) {
            QJsonArray sub = o.value("items").toArray();
            done = forEachItem(sub, fn);
            o["items"] = sub;
        }
        items[i] = o;
        if (done) return true;
    }
    return false;
}

/// The same for every bar of cfg (cfg is changed in place).
static bool forEachItem(QJsonObject& cfg, const std::function<bool(QJsonObject&)>& fn)
{
    QJsonArray bars = cfg.value("toolbars").toArray();
    bool done = false;
    for (int b = 0; b < bars.size() && !done; ++b) {
        QJsonObject bar = bars[b].toObject();
        QJsonArray items = bar.value("items").toArray();
        done = forEachItem(items, fn);
        bar["items"] = items;
        bars[b] = bar;
    }
    cfg["toolbars"] = bars;
    return done;
}

/// Gives the first item running `cmd` the key `key`, unless some item uses that key already (then the
/// user has decided otherwise). Nothing is added when no item runs `cmd`. Used by migration steps.
/// Example: setShortcutIfFree(cfg, Cmd::Help, "F1")
static void setShortcutIfFree(QJsonObject& cfg, const QString& cmd, const QString& key)
{
    const QKeySequence want(key);
    if (forEachItem(cfg, [&](QJsonObject& o) { return QKeySequence(o.value("shortcut").toString()) == want; })) return;
    forEachItem(cfg, [&](QJsonObject& o) {
        if (o.value("command").toString() != cmd) return false;
        o["shortcut"] = key;
        return true;
    });
}

/// Every entry that can carry a key, in the order the window claims keys: the bars' buttons and menu
/// entries, the keys without a button, the context menus' entries. fn may change an entry; returns true to
/// stop. Used by commandShortcut and setCommandShortcut.
static void forEachKeyed(QJsonObject& cfg, const std::function<bool(QJsonObject&)>& fn)
{
    if (forEachItem(cfg, fn)) return;
    QJsonArray keys = cfg.value("hotkeys").toArray();
    bool done = false;
    for (int i = 0; i < keys.size() && !done; ++i) {
        QJsonObject o = keys[i].toObject();
        done = fn(o);
        keys[i] = o;
    }
    if (cfg.contains("hotkeys")) cfg["hotkeys"] = keys;
    if (done || !cfg.contains("contextMenus")) return;
    QJsonObject menus = cfg.value("contextMenus").toObject();
    for (const QString& id : ContextMenu::menuIds()) {
        if (done || !menus.contains(id)) continue;
        QJsonObject m = menus.value(id).toObject();
        QJsonArray items = m.value("items").toArray();
        done = forEachItem(items, fn);
        m["items"] = items;
        menus[id] = m;
    }
    cfg["contextMenus"] = menus;
}

/// The key of the first entry running cmd that has one (button, menu entry, key without a button,
/// context-menu entry; switched-off entries and keys don't count); "" if none. Example: commandShortcut(cfg, "file.rename") == "F2"
QString commandShortcut(const QJsonObject& config, const QString& cmd)
{
    QJsonObject cfg = config;
    QString key;
    forEachKeyed(cfg, [&](QJsonObject& o) {
        if (o.value("command").toString() != cmd || o.value("shortcut").toString().isEmpty()) return false;
        if (!isActive(o) || !isKeyEnabled(o)) return false;
        key = o.value("shortcut").toString();
        return true;
    });
    return key;
}

/// Gives cmd the key: to the entry whose key commandShortcut reports (a button, a key without a button or a
/// context menu entry); without one, to the first button or menu entry running `cmd` (added to the File
/// menu if there is none). Any other entry that had that key loses it, so the key means only this
/// command. An empty key removes it (a key without a button goes as a whole). Changes cfg only (not saved).
/// Used by Preferences > Tabs. Example: setCommandShortcut(cfg, "tab.new", "Ctrl+T")
void setCommandShortcut(QJsonObject& cfg, const QString& cmd, const QString& key)
{
    const QKeySequence want(key);
    bool placed = false;
    if (commandShortcut(cfg, cmd).isEmpty() && !key.isEmpty())   // no key yet: the first button or menu entry
        forEachItem(cfg, [&](QJsonObject& o) {
            if (o.value("command").toString() != cmd || o.contains("type")) return false;
            o["shortcut"] = key;
            o.remove("keyDisabled");
            placed = true;
            return true;
        });
    const bool hasKey = !placed;
    forEachKeyed(cfg, [&](QJsonObject& o) {
        const bool mine = o.value("command").toString() == cmd;
        const bool owner = mine && hasKey && !placed && !o.value("shortcut").toString().isEmpty() && isActive(o)
                           && isKeyEnabled(o);
        if (mine && !hasKey) return false;   // the one just given the key
        if (owner) {
            placed = true;
            if (key.isEmpty()) { o.remove("shortcut"); o.remove("keyDisabled"); }
            else o["shortcut"] = key;
        } else if (!key.isEmpty() && o.contains("shortcut") && QKeySequence(o.value("shortcut").toString()) == want) {
            o.remove("shortcut");
        }
        return false;
    });
    // a key without a button that lost its key is nothing any more
    QJsonArray keys = cfg.value("hotkeys").toArray();
    for (int i = int(keys.size()) - 1; i >= 0; --i)
        if (keys[i].toObject().value("shortcut").toString().isEmpty()) keys.removeAt(i);
    if (cfg.contains("hotkeys")) cfg["hotkeys"] = keys;
    if (!placed && !key.isEmpty()) {
        addToMenu(cfg, "File", Cmd::FileCopy, cmd, QString());
        setShortcutIfFree(cfg, cmd, key);
    }
}

/// Version 37: the default path aliases point to "shell:" folders (looked up when used, so they follow a
/// folder moved in Windows). An alias whose fixed path still is where its default leads now becomes the
/// "shell:" one; the new default aliases (photos, music, videos, appdata, ...) are added where their name
/// is free. Aliases the person pointed elsewhere stay. No "aliases" at all: the defaults apply anyway.
static void shellAliases(QJsonObject& cfg)
{
    QJsonObject display = cfg.value("display").toObject();
    if (!display.contains("aliases")) return;
    const QList<PathAliases::Alias> defs = PathAliases::defaults();
    auto same = [](const QString& a, const QString& b) {
        return Platform::pathsEqual(QDir::cleanPath(QDir::fromNativeSeparators(PathAliases::expandTarget(a))),
                                    QDir::cleanPath(QDir::fromNativeSeparators(PathAliases::expandTarget(b))));
    };
    QJsonArray list = display.value("aliases").toArray();
    QSet<QString> names;
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject a = list.at(i).toObject();
        const QString name = a.value("name").toString().trimmed();
        names.insert(name.toLower());
        const QString path = a.value("path").toString();
        if (path.isEmpty() || PathAliases::isShellTarget(path)) continue;
        for (const PathAliases::Alias& d : defs)
            if (d.name.compare(name, Qt::CaseInsensitive) == 0 && PathAliases::isShellTarget(d.path) && same(path, d.path)) {
                a["path"] = d.path;
                list[i] = a;
            }
    }
    for (const PathAliases::Alias& d : defs)
        if (!names.contains(d.name.toLower())) list.append(QJsonObject{{"name", d.name}, {"path", d.path}});
    display["aliases"] = list;
    cfg["display"] = display;
}

/// Version 36: a Help menu at the end of the menu bar (Help, About; F1 where free), unless About is somewhere already.
static void addHelpMenu(QJsonObject& cfg)
{
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (const QJsonValue& b : std::as_const(bars))
        if (hasCommand(b.toObject().value("items").toArray(), Cmd::HelpAbout)) return;
    for (int b = 0; b < bars.size(); ++b) {
        QJsonObject bar = bars[b].toObject();
        if (bar.value("id").toString() != "menus") continue;
        QJsonArray items = bar.value("items").toArray();
        const bool hasHelp = hasCommand(items, Cmd::Help);
        QJsonArray entries;
        if (!hasHelp) entries << QJsonObject{{"command", Cmd::Help}} << QJsonObject{{"type", "separator"}};
        entries << QJsonObject{{"command", Cmd::HelpAbout}};
        items << QJsonObject{{"type", "menu"}, {"label", "Help"}, {"items", entries}};
        bar["items"] = items;
        bars[b] = bar;
        cfg["toolbars"] = bars;
        if (!hasHelp) setShortcutIfFree(cfg, Cmd::Help, "F1");
        return;
    }
}

/// Version 39: a right-click on the empty space of the list opens the folder's menu (it did nothing). A
/// saved configuration has "nothing" written out (the old default), so it gets the new one; a command the
/// person chose stays.
static void emptyRightMenu(QJsonObject& cfg)
{
    QJsonObject display = cfg.value("display").toObject();
    QJsonObject mouse = display.value("mouse").toObject();
    if (!mouse.contains("empty")) return;   // not written: the defaults apply anyway
    QJsonObject empty = mouse.value("empty").toObject();
    if (!empty.value("right").toObject().value("command").toString().isEmpty()) return;
    empty["right"] = QJsonObject{{"command", QString(Cmd::FolderContextMenu)}};
    mouse["empty"] = empty;
    display["mouse"] = mouse;
    cfg["display"] = display;
}

/// 38: Ctrl+N makes a new folder (F7 still does, as a key of its own), Ctrl+Shift+N opens a new window.
/// Only when New Window still has Ctrl+N and Ctrl+Shift+N is free: other keys were chosen on purpose.
static void newFolderKeys(QJsonObject& cfg)
{
    const QKeySequence ctrlN(QStringLiteral("Ctrl+N")), ctrlShiftN(QStringLiteral("Ctrl+Shift+N")), f7(QStringLiteral("F7"));
    QJsonArray hotkeys = cfg.value("hotkeys").toArray();
    auto hotkeyUses = [&](const QKeySequence& k) {
        for (const QJsonValue& v : hotkeys) if (QKeySequence(v.toObject().value("shortcut").toString()) == k) return true;
        return false;
    };
    if (QKeySequence(commandShortcut(cfg, Cmd::WindowNew)) != ctrlN || hotkeyUses(ctrlShiftN)
        || forEachItem(cfg, [&](QJsonObject& o) { return QKeySequence(o.value("shortcut").toString()) == ctrlShiftN; }))
        return;
    forEachItem(cfg, [&](QJsonObject& o) {
        if (o.value("command").toString() != QLatin1String(Cmd::WindowNew) || QKeySequence(o.value("shortcut").toString()) != ctrlN) return false;
        o["shortcut"] = QStringLiteral("Ctrl+Shift+N");
        return true;
    });
    if (hotkeyUses(ctrlN)) return;
    bool hadF7 = false;
    const bool inMenu = forEachItem(cfg, [&](QJsonObject& o) {
        if (o.value("command").toString() != QLatin1String(Cmd::FileNewFolder)) return false;
        const QKeySequence old(o.value("shortcut").toString());
        if (!old.isEmpty() && old != f7) return true;   // a key of the user's own: it stays
        hadF7 = old == f7;
        o["shortcut"] = QStringLiteral("Ctrl+N");
        return true;
    });
    if (!inMenu) hotkeys.append(QJsonObject{{"command", Cmd::FileNewFolder}, {"shortcut", "Ctrl+N"}});
    if (hadF7 && !hotkeyUses(f7)) hotkeys.append(QJsonObject{{"command", Cmd::FileNewFolder}, {"shortcut", "F7"}});
    cfg["hotkeys"] = hotkeys;
}

/// The entry with the id entryId in the shipped context menu menuId ("files", "background", ...); {} if it has
/// none. Used by migration steps that give saved menus a new entry. Example: defaultMenuEntry("tab", "disconnect")
static QJsonObject defaultMenuEntry(const QString& menuId, const QString& entryId)
{
    const QJsonObject def = defaultConfig().value("contextMenus").toObject();
    for (const QJsonValue& v : def.value(menuId).toObject().value("items").toArray())
        if (v.toObject().value("id").toString() == entryId) return v.toObject();
    return {};
}

/// Version 41: "Open Location" for find results (nav.goto {targetDir} SELECT={target}) in the files'
/// menus, the own one after the Open entries, the Explorer additions at the top, locked. A saved menu
/// that has no entry with that id gets it, one that has it gets it locked (version 40 added it without
/// the lock); menus not saved come from the defaults anyway.
static void openLocation(QJsonObject& cfg)
{
    if (!cfg.contains("contextMenus")) return;
    QJsonObject menus = cfg.value("contextMenus").toObject();
    for (const QString& id : {QStringLiteral("files"), QStringLiteral("windowsFiles")}) {
        if (!menus.contains(id)) continue;
        const QJsonObject entry = defaultMenuEntry(id, QStringLiteral("openLocation"));
        if (entry.isEmpty()) continue;
        QJsonObject m = menus.value(id).toObject();
        QJsonArray items = m.value("items").toArray();
        int at = 0;
        bool has = false;
        for (int i = 0; i < items.size(); ++i) {
            QJsonObject o = items[i].toObject();
            if (o.value("id").toString() == QLatin1String("openLocation")) {
                has = true;
                o["locked"] = true;
                items[i] = o;
            }
            const QString c = o.value("command").toString();
            if (id == QLatin1String("files") && (c == QLatin1String(Cmd::ItemOpen) || c == QLatin1String(Cmd::ItemOpenInNewTab)
                                                 || c == QLatin1String(Cmd::ItemOpenInNewWindow) || c == QLatin1String(Cmd::ItemOpenInDest)))
                at = i + 1;
        }
        if (!has) items.insert(at, entry);
        m["items"] = items;
        menus[id] = m;
    }
    cfg["contextMenus"] = menus;
}

/// Version 42: the built-in icon theme "Maestro" is the default. A saved configuration with no theme
/// chosen ("" = system icons, the default until then) gets it too; one with a theme of its own keeps that.
static void maestroIcons(QJsonObject& cfg)
{
    if (!cfg.contains("display")) return;   // not saved: the defaults have it
    QJsonObject display = cfg.value("display").toObject();
    QJsonObject icons = display.value("icons").toObject();
    if (!icons.value("theme").toString().isEmpty()) return;
    icons["theme"] = QStringLiteral("Maestro");
    display["icons"] = icons;
    cfg["display"] = display;
}

/// Version 43: Edit > Paste Clipboard as File, after Paste Files, locked (deleted only in Expert mode),
/// with Ctrl+Shift+V unless that key is in use. Not twice; one already there keeps its key and gets the lock.
static void pasteAsFile(QJsonObject& cfg)
{
    addToMenu(cfg, QStringLiteral("Edit"), QLatin1String(Cmd::EditPaste), QLatin1String(Cmd::EditPasteAsFile),
              QLatin1String(Cmd::EditPaste));
    forEachItem(cfg, [](QJsonObject& o) {
        if (o.value("command").toString() != QLatin1String(Cmd::EditPasteAsFile)) return false;
        o["locked"] = true;
        return false;   // every one
    });
    setShortcutIfFree(cfg, QLatin1String(Cmd::EditPasteAsFile), QStringLiteral("Ctrl+Shift+V"));
}

/// Inserts item into the bar `barId` right after its first button running `after`, unless the bar has a
/// button running item's command already. Nothing happens without such a bar or button (the person has
/// arranged it differently). Used by migration steps. Example: addToBar(cfg, "buttons", Cmd::LayoutToggleDual, item)
static void addToBar(QJsonObject& cfg, const QString& barId, const QString& after, const QJsonObject& item)
{
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (int b = 0; b < bars.size(); ++b) {
        QJsonObject bar = bars[b].toObject();
        if (bar.value("id").toString() != barId) continue;
        QJsonArray items = bar.value("items").toArray();
        int at = -1;
        for (int i = 0; i < items.size(); ++i) {
            const QString cmd = items[i].toObject().value("command").toString();
            if (cmd == item.value("command").toString()) return;
            if (at < 0 && cmd == after) at = i + 1;
        }
        if (at < 0) return;
        items.insert(at, item);
        bar["items"] = items;
        bars[b] = bar;
        cfg["toolbars"] = bars;
        return;
    }
}

/// Version 44: Window > Same Folder in the Other Pane, Swap Panes and Synchronized Navigation, after Dual Pane
/// (each only once; the user's own arrangement is kept).
static void paneActions(QJsonObject& cfg)
{
    QString after = QLatin1String(Cmd::LayoutDual);
    for (const char* id : {Cmd::LayoutFolderToOther, Cmd::LayoutSwapPanes, Cmd::LayoutSyncNavigation}) {
        addToMenu(cfg, QStringLiteral("Window"), QLatin1String(Cmd::LayoutDual), QLatin1String(id), after);
        after = QLatin1String(id);
    }
}

/// Version 45: Synchronized Navigation on the button bar, after Toggle Dual Pane (a bar without that button
/// is left alone).
static void syncButton(QJsonObject& cfg)
{
    addToBar(cfg, QStringLiteral("buttons"), QLatin1String(Cmd::LayoutToggleDual),
             QJsonObject{{"command", QLatin1String(Cmd::LayoutSyncNavigation)}, {"showLabel", false}});
}

/// Puts `bar` where the shipped setup.json has the bar with its id: its "area" and "break" (one place for where
/// a bar goes, also for the migration steps that add a bar). A bar setup.json does not list goes to the top.
static void placeAsShipped(QJsonObject& bar)
{
    bar["area"] = QStringLiteral("top");
    bar.remove("break");
    for (const QJsonValue& v : defaultConfig().value("toolbars").toArray())
        if (v.toObject().value("id") == bar.value("id")) {
            bar["area"] = v.toObject().value("area").toString(QStringLiteral("top"));
            if (v.toObject().value("break").toBool()) bar["break"] = true;
        }
}

/// Version 46: the bar beside the path fields ("area": "path"), as shipped (toolbar_path.json), unless the
/// configuration has a path bar already.
static void pathToolbar(QJsonObject& cfg)
{
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (const QJsonValue& v : std::as_const(bars))
        if (v.toObject().value("area").toString() == QLatin1String("path") || v.toObject().value("id").toString() == QLatin1String("path"))
            return;
    QJsonObject bar = UtilsJson::read(QStringLiteral(":/defaults/toolbar_path.json"));
    if (bar.isEmpty()) return;
    placeAsShipped(bar);
    bar["visible"] = true;
    bars << bar;
    cfg["toolbars"] = bars;
}

/// Version 47: Home, Back, Forward, Up and Refresh move from the button bar to a bar of their own, "Navigation"
/// (toolbar_navigation.json, where the shipped setup.json has it: on the left, below the drive bars). Only when the button bar still starts with them
/// as shipped (back, forward, up, home, refresh, separator) and no other bar has Back: a bar the user arranged
/// stays as it is. The buttons keep their keys and settings; the new bar is shown when the button bar is.
static void navigationBar(QJsonObject& cfg)
{
    static const char* const kNav[] = {Cmd::NavBack, Cmd::NavForward, Cmd::NavUp, Cmd::NavHome, Cmd::NavRefresh};
    QJsonArray bars = cfg.value("toolbars").toArray();
    int at = -1;
    for (int i = 0; i < bars.size(); ++i) {
        const QJsonObject b = bars.at(i).toObject();
        if (b.value("id").toString() == QLatin1String("navigation")) return;
        if (b.value("id").toString() == QLatin1String("buttons")) { at = i; continue; }
        for (const QJsonValue& it : b.value("items").toArray())
            if (it.toObject().value("command").toString() == QLatin1String(Cmd::NavBack)) return;
    }
    if (at < 0) return;
    QJsonObject buttons = bars.at(at).toObject();
    QJsonArray items = buttons.value("items").toArray();
    if (items.size() < 5) return;
    QHash<QString, QJsonObject> moved;
    for (int i = 0; i < 5; ++i) {
        const QJsonObject it = items.at(i).toObject();
        if (it.value("command").toString() != QLatin1String(kNav[i]) || it.contains("type")) return;
        moved.insert(it.value("command").toString(), it);
    }
    QJsonObject bar = UtilsJson::read(QStringLiteral(":/defaults/toolbar_navigation.json"));
    if (bar.isEmpty()) return;
    for (int i = 0; i < 5; ++i) items.removeFirst();
    if (!items.isEmpty() && items.first().toObject().value("type").toString() == QLatin1String("separator")) items.removeFirst();
    buttons["items"] = items;
    bars[at] = buttons;
    QJsonArray navItems;   // the shipped order, each button as the user had it
    for (const QJsonValue& it : bar.value("items").toArray()) navItems << moved.value(it.toObject().value("command").toString(), it.toObject());
    bar["items"] = navItems;
    placeAsShipped(bar);
    bar["visible"] = buttons.value("visible").toBool(true);
    bars << bar;
    cfg["toolbars"] = bars;
}

/// Version 49: Disconnect (nav.disconnect, shown only while the server has an open connection) at the end of the
/// saved menus for files, empty space and tabs, after a separator. A menu that runs it somewhere already keeps
/// it as it is; menus not saved come from the defaults anyway.
static void disconnectEntry(QJsonObject& cfg)
{
    if (!cfg.contains("contextMenus")) return;
    QJsonObject menus = cfg.value("contextMenus").toObject();
    for (const QString& id : {QStringLiteral("files"), QStringLiteral("background"), QStringLiteral("tab")}) {
        if (!menus.contains(id)) continue;
        const QJsonObject entry = defaultMenuEntry(id, QStringLiteral("disconnect"));
        if (entry.isEmpty()) continue;
        QJsonObject m = menus.value(id).toObject();
        QJsonArray items = m.value("items").toArray();
        bool has = false;
        for (const QJsonValue& v : std::as_const(items))
            has = has || v.toObject().value("command").toString() == QLatin1String(Cmd::NavDisconnect);
        if (has) continue;
        if (!items.isEmpty() && items.last().toObject().value("type").toString() != QLatin1String("separator"))
            items << QJsonObject{{"type", "separator"}};
        items << entry;
        m["items"] = items;
        menus[id] = m;
    }
    cfg["contextMenus"] = menus;
}

/// Brings a config written by an older version up to date (new menu entries, keys; one older than the
/// oldest supported version gets the default toolbars). Returns true if it changed anything.
/// Used by loadConfig.
/// The configuration files carry "configVersion". A change to the shipped toolbars or menus that a saved
/// configuration should get too raises kConfigVersion and adds a step here, e.g.
///     if (version < 39) addToMenu(cfg, "Window", "layout.dual", "view.something", "view.preview");
/// (helpers above: addToMenu, setShortcutIfFree, setCommandShortcut, forEachItem, tidySeparators).
/// The steps up to version 34 were removed (December 2026; 35 renamed the old "lister" names): a configuration older than
/// kMinConfigVersion gets the default toolbars instead; loadConfig() keeps its files as .bak.
bool migrateConfig(QJsonObject& cfg)
{
    const int version = cfg.value("configVersion").toInt(1);
    if (version >= kConfigVersion) return false;
    if (version < kMinConfigVersion) {
        Messages::add(QObject::tr("The toolbar configuration (version %1) is too old: the default toolbars are used").arg(version), Messages::Level::Warning);
        cfg["toolbars"] = defaultConfig().value("toolbars");
    }
    // the steps for versions from 35 on go here
    if (version < 36) addHelpMenu(cfg);   // Help > Help (F1 where free), About Directory Maestro
    if (version < 37) shellAliases(cfg);  // path aliases to "shell:" folders (follow a moved Downloads); more of them
    if (version < 38) newFolderKeys(cfg);  // Ctrl+N: new folder (F7 too), Ctrl+Shift+N: new window
    if (version < 39) emptyRightMenu(cfg);  // right-click on empty space: the folder's menu
    if (version < 41) openLocation(cfg);    // find results: Open Location in the files' menus, locked
    if (version < 42) maestroIcons(cfg);    // the built-in icon theme "Maestro" instead of the system icons
    if (version < 43) pasteAsFile(cfg);     // Edit > Paste Clipboard as File (Ctrl+Shift+V), locked
    if (version < 44) paneActions(cfg);     // Window > Same Folder in the Other Pane, Swap Panes, Synchronized Navigation
    if (version < 45) syncButton(cfg);      // Synchronized Navigation on the button bar
    if (version < 46) pathToolbar(cfg);     // the bar beside the path fields
    if (version < 47) navigationBar(cfg);   // Back, Forward, Up, Home, Refresh: a bar of their own
    if (version < 48) addToMenu(cfg, QStringLiteral("Settings"), QLatin1String(Cmd::SettingsReloadScripts),
                                QLatin1String(Cmd::ScriptStop), QLatin1String(Cmd::SettingsReloadScripts));   // Settings > Stop Scripts
    if (version < 49) disconnectEntry(cfg);  // Disconnect in the right-click menus of SFTP folders and tabs
    if (version < 50) addToMenu(cfg, QStringLiteral("Tools"), QLatin1String(Cmd::FileFind),
                                QLatin1String(Cmd::FileCompareFolders), QLatin1String(Cmd::FileFind));   // Tools > Compare Folders
    if (version < 51) addToMenu(cfg, QStringLiteral("Settings"), QLatin1String(Cmd::SettingsResetAll),
                                QLatin1String(Cmd::SettingsRestoreBackup), QLatin1String(Cmd::SettingsResetAll));   // Settings > Restore Configuration
    cfg["configVersion"] = kConfigVersion;
    return true;
}

/// Keeps every .json file of dir as "<name>.v<version>.bak" next to it (an older one of that name is replaced),
/// before a too old configuration is replaced by the defaults. Used by loadConfig.
static void backupConfigFiles(const QString& dir, int version)
{
    const QStringList files = QDir(dir).entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString& f : files) {
        const QString bak = dir + '/' + f + QStringLiteral(".v%1.bak").arg(version);
        QFile::remove(bak);
        QFile::copy(dir + '/' + f, bak);
    }
}

/// The whole configuration of the selected layout: its files (missing ones from Default, then built in),
/// brought up to date by migrateConfig and then saved once. Nothing there yet (first start): the built-in
/// files are written. A broken file is reported. Example: loadConfig().value("toolbars").toArray()
QJsonObject loadConfig()
{
    QJsonObject o;
    bool incomplete = false;
    if (assemble(settingsDir(), &o, true, &incomplete)) {
        if (o.value("toolbars").toArray().isEmpty()) {
            // not one toolbar file could be read (deleted, damaged): the default ones are written again
            Messages::add(QObject::tr("setup.json: no toolbar file could be loaded, the default toolbars were created"), Messages::Level::Warning);
            const QJsonObject def = defaultConfig();
            o["toolbars"] = def.value("toolbars");
            o["configVersion"] = def.value("configVersion");
            saveUserConfig(o);
            return o;
        }
        // the Default layout lacked files (deleted, damaged): the built-in ones are written again;
        // another layout simply keeps using Default's until it is changed
        const bool heal = incomplete && QDir(settingsDir()) == QDir(defaultLayoutDir());
        const int version = o.value("configVersion").toInt(1);
        if (version < kMinConfigVersion) backupConfigFiles(settingsDir(), version);   // replaced by the defaults
        if (migrateConfig(o) || heal) saveUserConfig(o);   // once: the editor then shows the new entries too
        return o;
    }
    // nothing there yet (first start, or after Reset Configuration): the default files are created,
    // so they can be found, edited and shared right away
    o = defaultConfig();
    saveUserConfig(o);
    return o;
}

/// Shows or hides the toolbar with that id in every new window, remembered in setup.json (saved at once).
/// Example: setToolbarVisible("drives", false)
void setToolbarVisible(const QString& id, bool visible)
{
    QJsonObject cfg = loadConfig();
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (int i = 0; i < bars.size(); ++i) {
        QJsonObject b = bars[i].toObject();
        if (b.value("id").toString() != id || b.value("visible").toBool(true) == visible) continue;
        b["visible"] = visible;
        bars[i] = b;
        cfg["toolbars"] = bars;
        saveUserConfig(cfg);
        return;
    }
}

/// Shows or hides the window's bars as configured ("visible"; a drive bar without drives stays hidden).
/// Call after restoreState(), which would show them all.
void applyVisibility(Window* l)
{
    for (QToolBar* tb : l->findChildren<QToolBar*>())
        if (tb->property("cfgVisible").isValid())
            tb->setVisible(tb->property("cfgVisible").toBool()
                           && !(tb->property("onlyDrives").toBool() && tb->property("driveCount").toInt() == 0));
}

/// "platform": "windows" | "linux" | "macos" | "unix" (comma separated) of an item or bar; none = everywhere.
/// Returns whether it is for this system ("unix" = Linux and macOS); lets one config serve all systems.
/// Example: platformMatches({{"platform", "windows"}}) is true on Windows only
bool platformMatches(const QJsonObject& o)
{
    const QString spec = o.value("platform").toString();
    if (spec.isEmpty()) return true;
    for (const QString& tok : spec.split(',', Qt::SkipEmptyParts)) {
        const QString t = tok.trimmed().toLower();
#if defined(Q_OS_WIN)
        if (t == "windows") return true;
#elif defined(Q_OS_MACOS)
        if (t == "macos" || t == "unix") return true;
#else
        if (t == "linux" || t == "unix") return true;
#endif
    }
    return false;
}

static const QString kDisabled = QStringLiteral("disabled");
static const QString kKeyDisabled = QStringLiteral("keyDisabled");

/// Whether a toolbar or context menu entry is a menu (a drop-down button, a menu bar entry, a submenu):
/// {"type": "menu", "items": [...]}. Example: if (ToolbarBuilder::isMenu(o)) walk(o.value("items").toArray())
bool isMenu(const QJsonObject& o) { return o.value("type").toString() == QLatin1String("menu"); }

/// The name of an entry as lists show it (the Shortcuts tab, a button's tooltip): its label, else its
/// command's name (or the first line of a program), without "&". Example: actionName({{"command", "nav.up"}})
QString actionName(const QJsonObject& o)
{
    const QString id = o.value("command").toString();
    QString action = o.value("label").toString();
    if (action.isEmpty()) {
        const Command* c = CommandRegistry::leadCommand(id);
        action = c && c->id != QLatin1String(Cmd::ItemExec) ? c->text : id.section(u'\n', 0, 0).trimmed();
    }
    action.remove(u'&');
    return action;
}

/// Whether o is a click button: one button on the bar with an action per mouse button in its "items".
bool isClickButton(const QJsonObject& o) { return o.value("type").toString() == QLatin1String("clicks"); }

/// Whether o holds entries of its own in "items": a menu or a click button.
bool hasEntries(const QJsonObject& o) { return isMenu(o) || isClickButton(o); }

/// o without its keys ("shortcut"), also those of the entries inside it: a copy must not take a key along, a
/// key belongs to one entry. Used when a button is copied on a bar (Ctrl+drop) and in Customize Toolbars.
QJsonObject withoutKeys(QJsonObject o)
{
    o.remove("shortcut");
    if (o.contains("items")) {
        QJsonArray items = o.value("items").toArray();
        for (int i = 0; i < items.size(); ++i) items[i] = withoutKeys(items.at(i).toObject());
        o["items"] = items;
    }
    return o;
}

/// The mouse button an entry of a click button is for: "right", "middle", else (also absent) the left one.
Qt::MouseButton clickOf(const QJsonObject& o)
{
    const QString c = o.value("click").toString();
    return c == QLatin1String("right") ? Qt::RightButton : c == QLatin1String("middle") ? Qt::MiddleButton : Qt::LeftButton;
}

/// What a click with button does, for tooltips and the bar's hover info: "Right-click: Go To" (translated).
/// Example: clickText(Qt::MiddleButton, "Home") == "Middle-click: Home"
QString clickText(Qt::MouseButton button, const QString& what)
{
    const char* text = button == Qt::RightButton ? QT_TRANSLATE_NOOP("ToolbarBuilder", "Right-click: %1")
                       : button == Qt::MiddleButton ? QT_TRANSLATE_NOOP("ToolbarBuilder", "Middle-click: %1")
                                                    : QT_TRANSLATE_NOOP("ToolbarBuilder", "Left-click: %1");
    return QCoreApplication::translate("ToolbarBuilder", text).arg(what);
}

/// Whether the entry is on (not "disabled").
bool isEnabled(const QJsonObject& o) { return !o.value(kDisabled).toBool(); }
/// Whether the entry's key works (not "keyDisabled"; the entry itself may still be off).
bool isKeyEnabled(const QJsonObject& o) { return !o.value(kKeyDisabled).toBool(); }
/// The entry's key as shown in the editors' lists: "Ctrl+T", "Ctrl+T (off)" when its key is switched off,
/// "" without a key.
QString keyText(const QJsonObject& o)
{
    const QString key = QKeySequence(o.value("shortcut").toString()).toString(QKeySequence::NativeText);
    if (key.isEmpty() || isKeyEnabled(o)) return key;
    return QCoreApplication::translate("ToolbarBuilder", "%1 (off)").arg(key);
}

/// Whether the entry is built at all: on, and for this system.
bool isActive(const QJsonObject& o) { return isEnabled(o) && platformMatches(o); }

/// Switches the entry on (removes "disabled") or off ("disabled": true). Example: setEnabled(item, false)
void setEnabled(QJsonObject& o, bool on)
{
    if (on) o.remove(kDisabled); else o[kDisabled] = true;
}

/// Switches the entry's key on or off ("keyDisabled"), keeping the entry.
void setKeyEnabled(QJsonObject& o, bool on)
{
    if (on) o.remove(kKeyDisabled); else o[kKeyDisabled] = true;
}

/// Whether o is locked, or (a menu) holds a locked action.
bool isLocked(const QJsonObject& o) { return o.value("locked").toBool() || anyLocked(o.value("items").toArray()); }

/// Whether any of items is locked (a toolbar's items: may the bar be deleted?).
bool anyLocked(const QJsonArray& items)
{
    for (const QJsonValue& v : items)
        if (isLocked(v.toObject())) return true;
    return false;
}

/// Whether o may be deleted now: not locked, or Expert mode is on.
bool mayDelete(const QJsonObject& o) { return DisplayConfig::expert() || !isLocked(o); }

/// The text shown where a locked action can't be deleted or changed (tooltips, greyed buttons).
QString lockedMessage()
{
    return QCoreApplication::translate("ToolbarBuilder", "This action can't be deleted and its command can't be changed (only in Expert mode: Preferences > Appearance)");
}

/// A label or title as shown: the built-in ones translated (see ToolbarTexts.cpp), the person's own as typed.
/// Example: uiText("File") == "Datei" in German
static QString uiText(const QString& s)
{
    return s.isEmpty() ? s : QCoreApplication::translate("Toolbars", s.toUtf8().constData());
}

/// The QAction of one button, menu entry or key without a button: command, label, icon, tooltip, and its key
/// claimed for window l (unless "keyDisabled"). Used by fillMenu, fillToolbar and build.
static QAction* makeAction(const QJsonObject& item, Window* l)
{
    const QVariantMap args = item.value("args").toObject().toVariantMap();
    QAction* a = CommandRegistry::instance().createAction(
        item.value("command").toString(), args, l,
        uiText(item.value("label").toString()), item.value("icon").toString());
    if (const QString tip = item.value("tip").toString(); !tip.isEmpty()) a->setToolTip(tip);   // the button's own tooltip
    if (isKeyEnabled(item)) l->claimShortcut(a, item.value("shortcut").toString());   // "keyDisabled": the button stays, its key does nothing
    return a;
}

/// Shows a menu entry as its menu's "entryStyle" says: "" = icon and text, "text" = text only, "icon" = icon
/// only (the text as tooltip). Used by fillMenu.
static void styleEntry(QAction* a, const QString& style)
{
    if (style == QLatin1String("text")) a->setIconVisibleInMenu(false);
    else if (style == QLatin1String("icon") && !a->icon().isNull()) {
        if (a->toolTip().isEmpty() || a->toolTip() == a->text()) a->setToolTip(a->text());
        a->setText(QString());
    }
}

/// Fills menu m with items (sub-menus, separators, SFTP bookmarks, actions); switched-off entries are left out.
/// Every entry remembers where it came from (bar id + index path, prefix "2/" in a sub-menu), for the
/// Alt+right-click edit menu. Used by fillToolbar (menu buttons).
static void fillMenu(QMenu* m, const QJsonArray& items, Window* l, const QString& barId, const QString& prefix,
                     const QString& style = QString())
{
    BarMenu::watchMenu(m, l);
    if (style == QLatin1String("icon")) m->setToolTipsVisible(true);
    for (int i = 0; i < items.size(); ++i) {
        const QJsonObject o = items.at(i).toObject();
        if (!isActive(o)) continue;   // switched off, or for another system
        const QString path = prefix + QString::number(i);
        const QString type = o.value("type").toString();
        QAction* a;
        if (type == "separator") {
            a = m->addSeparator();
        } else if (type == "menu") {
            QMenu* sub = m->addMenu(uiText(o.value("label").toString()));
            const QIcon icon = Icons::get(o.value("icon").toString());
            if (!icon.isNull()) sub->setIcon(icon);
            fillMenu(sub, o.value("items").toArray(), l, barId, path + '/', o.value("entryStyle").toString());
            a = sub->menuAction();
            styleEntry(a, style);
        } else if (type == "clicks") {   // in a menu only a click is there: its left-click action
            const QJsonArray entries = o.value("items").toArray();
            int j = 0;
            while (j < entries.size() && (clickOf(entries.at(j).toObject()) != Qt::LeftButton || !isActive(entries.at(j).toObject()))) ++j;
            if (j == entries.size()) continue;
            a = makeAction(entries.at(j).toObject(), l);
            m->addAction(a);
            styleEntry(a, style);
            BarMenu::tag(a, barId, path + '/' + QString::number(j));
            continue;
        } else if (type == "serverBookmarks") {
            // the SFTP bookmarks, read again each time the menu opens
            a = new QAction(m);
            a->setVisible(false);
            m->addAction(a);
            QPointer<QAction> anchor(a);
            QObject::connect(m, &QMenu::aboutToShow, m, [m, anchor, l, style] {
                if (!anchor) return;
                for (QAction* old : m->actions())
                    if (old->property("dynamicBookmark").toBool()) { m->removeAction(old); old->deleteLater(); }
                for (QAction* b : RemoteUi::bookmarkActions(l, m)) {
                    b->setProperty("dynamicBookmark", true);
                    styleEntry(b, style);
                    m->insertAction(anchor, b);
                }
            });
        } else {
            a = makeAction(o, l);
            m->addAction(a);
            styleEntry(a, style);
        }
        BarMenu::tag(a, barId, path);
    }
}

/// A bar's "style" as Qt's button style: "text", "textBesideIcon", "textUnderIcon", anything else icon only.
static Qt::ToolButtonStyle styleFromString(const QString& s)
{
    if (s == "text") return Qt::ToolButtonTextOnly;
    if (s == "textBesideIcon") return Qt::ToolButtonTextBesideIcon;
    if (s == "textUnderIcon") return Qt::ToolButtonTextUnderIcon;
    return Qt::ToolButtonIconOnly;
}

/// Fills toolbar tb with items: buttons, separators, spacers, menu buttons, drive buttons, the bookmark button.
/// Each remembers its bar id and position (BarMenu::tag). Used by build.
namespace {
/// Runs the right- and middle-click actions of a click button. The button looks pressed while the mouse
/// button is down; the action runs when it is let go over the button. Alt+right-click still opens the bar's
/// edit menu, and a button without a right-click action keeps the toolbar menu.
class ClickActions : public QObject
{
public:
    ClickActions(QToolButton* b, const QHash<int, QAction*>& actions) : QObject(b)
    {
        for (auto it = actions.cbegin(); it != actions.cend(); ++it) m_actions.insert(it.key(), it.value());
        b->installEventFilter(this);
    }

    bool eventFilter(QObject* obj, QEvent* e) override
    {
        auto* b = static_cast<QToolButton*>(obj);
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick: {
            auto* me = static_cast<QMouseEvent*>(e);
            if (!m_actions.contains(me->button()) || (me->modifiers() & Qt::AltModifier)) return false;
            m_pressed = me->button();
            b->setDown(true);
            return true;
        }
        case QEvent::MouseButtonRelease: {
            auto* me = static_cast<QMouseEvent*>(e);
            if (m_pressed == Qt::NoButton || me->button() != m_pressed) return false;
            m_pressed = Qt::NoButton;
            b->setDown(false);
            if (b->rect().contains(me->position().toPoint())) {
                // after the event: the action may rebuild the bars and so delete this button
                const QPointer<QAction> a = m_actions.value(me->button());
                QTimer::singleShot(0, a, [a] { if (a) a->trigger(); });
            }
            return true;
        }
        case QEvent::ContextMenu: {   // a right-click action: no toolbar menu (Alt: the edit menu)
            auto* ce = static_cast<QContextMenuEvent*>(e);
            return ce->reason() == QContextMenuEvent::Mouse && m_actions.contains(Qt::RightButton)
                   && !(ce->modifiers() & Qt::AltModifier);
        }
        default:
            return false;
        }
    }

private:
    QHash<int, QPointer<QAction>> m_actions;   ///< mouse button -> its action
    Qt::MouseButton m_pressed = Qt::NoButton;
};
} // namespace

/// A button's own label setting ("showLabel" of item) against the bar's button style. Used by fillToolbar.
static void applyShowLabel(QToolBar* tb, QAction* a, const QJsonObject& item)
{
    if (!item.contains("showLabel")) return;
    auto* b = qobject_cast<QToolButton*>(tb->widgetForAction(a));
    if (!b) return;
    const Qt::ToolButtonStyle bar = tb->toolButtonStyle();
    if (item.value("showLabel").toBool()) b->setToolButtonStyle(bar == Qt::ToolButtonIconOnly ? Qt::ToolButtonTextBesideIcon : bar);
    else b->setToolButtonStyle(a->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
}

/// Puts a click button (isClickButton) on bar tb: it looks like its left-click action, and its right- and
/// middle-click actions run on those buttons (their keys work too); the tooltip names them. Every action is
/// tagged with its own entry, so Alt+click edits that one. Nothing when no entry is on. Used by fillToolbar.
static void addClickButton(QToolBar* tb, const QJsonObject& o, Window* l, const QString& barId, const QString& path)
{
    QHash<int, QAction*> actions;
    QJsonObject left;
    const QJsonArray entries = o.value("items").toArray();
    for (int j = 0; j < entries.size(); ++j) {
        const QJsonObject e = entries.at(j).toObject();
        const Qt::MouseButton button = clickOf(e);
        if (!isActive(e) || hasEntries(e) || !e.value("type").toString().isEmpty() || actions.contains(button)) continue;
        QAction* a = makeAction(e, l);
        BarMenu::tag(a, barId, path + '/' + QString::number(j));
        actions.insert(button, a);
        if (button == Qt::LeftButton) left = e;
    }
    if (actions.isEmpty()) return;
    QAction* shown = actions.value(Qt::LeftButton);
    if (!shown) {   // no left-click action: the button shows the first one, a left click does nothing
        QAction* first = actions.contains(Qt::RightButton) ? actions.value(Qt::RightButton) : actions.value(Qt::MiddleButton);
        shown = new QAction(first->icon(), first->text(), tb);
        BarMenu::tag(shown, barId, first->property("cfgPath").toString());
    }
    QStringList tip{shown->toolTip()};
    for (Qt::MouseButton b : {Qt::RightButton, Qt::MiddleButton})
        if (QAction* a = actions.value(b)) tip << clickText(b, a->text());
    shown->setToolTip(tip.join(u'\n'));
    tb->addAction(shown);
    applyShowLabel(tb, shown, left);
    actions.remove(Qt::LeftButton);
    if (auto* b = qobject_cast<QToolButton*>(tb->widgetForAction(shown)); b && !actions.isEmpty()) new ClickActions(b, actions);
}

static void fillToolbar(QToolBar* tb, const QJsonArray& items, Window* l, const QString& barId)
{
    for (int i = 0; i < items.size(); ++i) {
        const QJsonObject o = items.at(i).toObject();
        if (!isActive(o)) continue;   // switched off, or for another system
        const QString path = QString::number(i);
        const QString type = o.value("type").toString();
        QAction* a;
        if (type == "separator") {
            a = tb->addSeparator();
        } else if (type == "spacer") {
            auto* w = new QWidget(tb);
            w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            a = tb->addWidget(w);
        } else if (type == "menu") {
            // A menu is just a toolbar button with a drop-down; no QMenuBar involved.
            auto* btn = new QToolButton(tb);
            btn->setText(uiText(o.value("label").toString()));
            const QIcon icon = Icons::get(o.value("icon").toString());   // a menu with an icon of its own shows both
            btn->setIcon(icon);
            btn->setToolButtonStyle(icon.isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonTextBesideIcon);
            btn->setProperty("menuLabel", btn->text());
            btn->setPopupMode(QToolButton::InstantPopup);
            btn->setAutoRaise(true);
            // a small arrow tells menu buttons from plain ones; the menu bar's own entries go without
            const bool arrow = o.value("arrow").toBool(barId != QLatin1String("menus"));
            btn->setProperty("menuArrow", arrow);
            if (arrow) btn->setText(btn->text().isEmpty() ? QStringLiteral("\u25be") : btn->text() + QStringLiteral(" \u25be"));
            btn->setStyleSheet("QToolButton::menu-indicator{image:none;}");
            auto* menu = new QMenu(btn);
            fillMenu(menu, o.value("items").toArray(), l, barId, path + '/', o.value("entryStyle").toString());
            btn->setMenu(menu);
            MenuHover::attach(btn, menu);   // menu-bar behaviour: hover / arrow keys open the next menu
            a = tb->addWidget(btn);
        } else if (type == "clicks") {   // one button, an action per mouse button; each entry tags its own
            addClickButton(tb, o, l, barId, path);
            continue;
        } else if (type == "serverBookmarks") {   // alone on a bar: a button that opens the bookmark menu
            a = makeAction(QJsonObject{{"command", Cmd::NavServerBookmarks}}, l);
            tb->addAction(a);
        } else if (type == "drives" || type == "networkDrives") {
            // local (and removable, unless {"removable": false}) drives, or the network drives:
            // two items, so each can sit in a bar of its own with its own style
            a = new QAction(tb);
            a->setVisible(false);
            a->setProperty("drivesAnchor", true);
            a->setProperty("drivesNetwork", type == "networkDrives");
            a->setProperty("drivesRemovable", o.value("removable").toBool(true));
            BarMenu::tag(a, barId, path);   // before fillDrives: the drive buttons copy it
            tb->addAction(a);
            l->registerDriveBar(tb);
            fillDrives(tb, l);
        } else {
            a = makeAction(o, l);
            tb->addAction(a);
            applyShowLabel(tb, a, o);   // per-button label on/off, overriding the bar's button style
        }
        BarMenu::tag(a, barId, path);
    }
}

/// One bar as its configuration o says: title, name (the bar's id), button style, icon size, background
/// colour; movable (and floatable) or not. Its items come afterwards (fillToolbar). Used by build (the
/// window's bars) and pathBar (the bar beside each path field). Example: makeBar(o, window, true)
static QToolBar* makeBar(const QJsonObject& o, QWidget* parent, bool movable)
{
    const QString id = o.value("id").toString();
    auto* tb = new QToolBar(uiText(o.value("title").toString(id)), parent);
    tb->setObjectName(id);            // needed so saveState()/restoreState() can place it
    tb->setMovable(movable);          // locked: no grip, no dragging, no undocking
    tb->setFloatable(movable);
    tb->setToolButtonStyle(styleFromString(o.value("style").toString("icon")));
    const int sz = o.value("iconSize").toInt(22);
    tb->setIconSize(QSize(sz, sz));
    // an own background colour ("background"); button texts in black or white, whichever reads better on it
    if (const QColor bg(o.value("background").toString()); bg.isValid()) {
        const QColor text = bg.lightnessF() < 0.55 ? QColor(Qt::white) : QColor(Qt::black);
        tb->setStyleSheet(QStringLiteral("QToolBar { background: %1; } QToolBar > QToolButton { color: %2; }")
                              .arg(bg.name(), text.name()));
    }
    return tb;
}

/// The bar o ("area": "path") for one file display of window l, a child of parent (its pane): made like the
/// window's own bars (makeBar, fillToolbar), never movable; "cfgVisible" says whether it is to be shown, which
/// FilePane::setPathBars does (never shown before it has a parent: it would open as a window of its own for a
/// moment). Every pane gets one of its own (Window::placePathActions); the window keeps no list of them.
QToolBar* pathBar(const QJsonObject& o, Window* l, QWidget* parent)
{
    QToolBar* tb = makeBar(o, parent, false);
    tb->hide();
    fillToolbar(tb, o.value("items").toArray(), l, o.value("id").toString());
    tb->setProperty("cfgVisible", o.value("visible").toBool(true));
    return tb;
}

/// The toolbar area a bar's "area" names ("top" when it names none or another).
static Qt::ToolBarArea areaOf(const QJsonObject& bar)
{
    const QString area = bar.value("area").toString(QStringLiteral("top"));
    return area == QLatin1String("left") ? Qt::LeftToolBarArea
         : area == QLatin1String("right") ? Qt::RightToolBarArea
         : area == QLatin1String("bottom") ? Qt::BottomToolBarArea
         : Qt::TopToolBarArea;
}

/// Where config places the window's toolbars, as one text: id, area and break of each, in order (the bars
/// beside the path fields left out). Saved with a window state, so a changed placement is noticed
/// (Window::restoreWindowState). Example: "menus:top,buttons:top:break,drives:left"
QString barPlacement(const QJsonObject& config)
{
    QStringList parts;
    for (const QJsonValue& v : config.value("toolbars").toArray()) {
        const QJsonObject o = v.toObject();
        if (!platformMatches(o) || o.value("area").toString() == QLatin1String("path")) continue;
        parts << o.value("id").toString() + u':' + o.value("area").toString(QStringLiteral("top"))
                     + (o.value("break").toBool() ? QStringLiteral(":break") : QString());
    }
    return parts.join(u',');
}

/// Puts the window's toolbars where config says: each in its area, in the order of the list, a new row (or
/// column) where it has "break". Shown and hidden bars stay so. The one place bars are placed: build, and
/// Window::restoreWindowState when the configured places changed since a window state was saved.
void placeBars(Window* l, const QJsonObject& config)
{
    QHash<QString, QToolBar*> byId;
    QHash<QToolBar*, bool> hidden;
    for (QToolBar* tb : l->configBars()) {
        byId.insert(tb->objectName(), tb);
        hidden.insert(tb, tb->isHidden());
        l->removeToolBar(tb);   // also its row: the rows are made again
    }
    for (const QJsonValue& v : config.value("toolbars").toArray()) {
        const QJsonObject o = v.toObject();
        if (!platformMatches(o) || o.value("area").toString() == QLatin1String("path")) continue;
        QToolBar* tb = byId.take(o.value("id").toString());
        if (!tb) continue;
        const Qt::ToolBarArea a = areaOf(o);
        if (o.value("break").toBool()) l->addToolBarBreak(a);
        l->addToolBar(a, tb);
        tb->setHidden(hidden.value(tb));
    }
    l->setBarPlacement(barPlacement(config));
}

/// Creates the window's toolbars from loadConfig(): buttons, menus, drive buttons; keys are claimed in order.
/// Bars with "area": "path" are not the window's: it gets their configuration and puts one beside every path
/// field (Window::setPathBars).
void build(Window* l)
{
    const QJsonObject cfg = loadConfig();
    const bool locked = cfg.value("display").toObject().value("lockToolbars").toBool(true);
    QList<QJsonObject> pathBars;
    for (const QJsonValue& v : cfg.value("toolbars").toArray()) {
        const QJsonObject o = v.toObject();
        if (!platformMatches(o)) continue;
        if (o.value("area").toString() == QLatin1String("path")) { pathBars << o; continue; }
        const QString id = o.value("id").toString();
        QToolBar* tb = makeBar(o, l, !locked);   // placeBars puts it in its area, below
        fillToolbar(tb, o.value("items").toArray(), l, id);
        // a bar of nothing but automatic drive buttons hides while it has none (no network drives)
        bool onlyDrives = !o.value("items").toArray().isEmpty();
        for (const QJsonValue& it : o.value("items").toArray()) {
            const QString t = it.toObject().value("type").toString();
            if (t != "drives" && t != "networkDrives" && t != "separator") onlyDrives = false;
        }
        tb->setProperty("onlyDrives", onlyDrives);
        l->registerConfigToolbar(tb);
        tb->setProperty("cfgVisible", o.value("visible").toBool(true));
        tb->setVisible(o.value("visible").toBool(true) && !(onlyDrives && tb->property("driveCount").toInt() == 0));
        // hiding/showing a bar from the toolbar context menu is remembered in setup.json
        QObject::connect(tb->toggleViewAction(), &QAction::triggered, tb, [tb, id](bool on) {
            tb->setProperty("cfgVisible", on);
            setToolbarVisible(id, on);
        });
    }
    placeBars(l, cfg);
    l->setPathBars(pathBars);
    // keys without a button (Customize Toolbars > Shortcuts): actions of the window's own; when a button
    // has the same key, the button wins (it was claimed first)
    for (const QJsonValue& v : cfg.value("hotkeys").toArray()) {
        const QJsonObject o = v.toObject();
        if (!isActive(o) || o.value("shortcut").toString().isEmpty() || o.value("command").toString().isEmpty()) continue;
        makeAction(o, l);
    }
    ContextMenu::registerKeys(l);   // the keys of the context menu entries (after the toolbars: theirs win)
}

/// The icon of a drive button: on Windows the shell's own, elsewhere by kind (network, removable, disk).
static QIcon driveIcon(const VolumeInfo& v)
{
#ifdef Q_OS_WIN
    // the shell's own icons: network drive (connected / not), USB stick, DVD, system drive
    static QFileIconProvider provider;
    const QIcon shell = provider.icon(QFileInfo(v.rootPath));
    if (!shell.isNull()) return shell;
#endif
    QStyle* st = QApplication::style();
    switch (v.kind) {
    case VolumeInfo::Network:
        return QIcon::fromTheme("folder-remote", QIcon::fromTheme("network-server", st->standardIcon(QStyle::SP_DriveNetIcon)));
    case VolumeInfo::Removable:
        return QIcon::fromTheme("drive-removable-media", st->standardIcon(QStyle::SP_DriveFDIcon));
    default:
        return QIcon::fromTheme("drive-harddisk", st->standardIcon(QStyle::SP_DriveHDIcon));
    }
}

/// The longest label of a drive button (Preferences > Toolbars, DisplayConfig::driveLabelChars; 0: no limit).
static int s_driveLabelChars = 16;

/// Sets the longest label of a drive button; the drive bars of every window follow. Used by
/// DisplayConfig::applyGlobal.
void setDriveLabelChars(int chars)
{
    if (chars == s_driveLabelChars) return;
    s_driveLabelChars = chars;
    for (Window* w : Window::all()) w->refillDrives();
}

/// `label` cut to `chars` characters, the last one an ellipsis, when it is longer (chars 0: never cut).
/// Example: driveLabel("linux-headers-6.18", 8) == "linux-h…"
QString driveLabel(const QString& label, int chars)
{
    if (chars <= 0 || label.size() <= chars) return label;
    return label.left(chars - 1) + QChar(0x2026);
}

/// (Re)fills a drive bar with one button per drive from MountWatcher; does nothing when the drives and the
/// longest label are unchanged. A cut label is whole in the tool tip.
void fillDrives(QToolBar* tb, Window* l)
{
    // The list comes from MountWatcher (scanned off the GUI thread); this only builds actions.
    const QList<VolumeInfo> vols = MountWatcher::instance().volumes();
    QStringList sig{QString::number(s_driveLabelChars)};
    for (const VolumeInfo& v : vols) sig << v.rootPath + '|' + v.label + '|' + QString::number(v.kind) + '|' + v.source;

    if (tb->property("driveSig").isValid() && tb->property("driveSig").toStringList() == sig)
        return;   // nothing changed
    tb->setProperty("driveSig", sig);

    QList<QAction*> anchors;
    const auto acts = tb->actions();
    for (QAction* a : acts) {
        if (a->property("isDrive").toBool()) { tb->removeAction(a); a->deleteLater(); }
        else if (a->property("drivesAnchor").toBool()) anchors << a;
    }

    int count = 0;
    for (QAction* anchor : std::as_const(anchors)) {
        const bool network = anchor->property("drivesNetwork").toBool();
        const bool removable = anchor->property("drivesRemovable").toBool();
        for (const VolumeInfo& v : vols) {
            if ((v.kind == VolumeInfo::Network) != network) continue;
            if (v.kind == VolumeInfo::Removable && !removable) continue;
            const QString root = v.rootPath;
            const QString shown = driveLabel(v.label, s_driveLabelChars);
            auto* act = new QAction(driveIcon(v), shown, tb);
            const QString where = QDir::toNativeSeparators(root);
            const QString tip = v.source.isEmpty() ? where
                              : QCoreApplication::translate("ToolbarBuilder", "%1  (network drive: %2)").arg(where, v.source);
            act->setToolTip(shown == v.label ? tip : v.label + QLatin1Char('\n') + tip);
            act->setProperty("isDrive", true);
            act->setProperty("driveRoot", root);
            act->setProperty("driveKind", int(v.kind));
            BarMenu::tag(act, anchor->property("cfgBar").toString(), anchor->property("cfgPath").toString());
            QObject::connect(act, &QAction::triggered, l, [l, root] {
                if (auto* p = l->source()) p->goTo(root);
            });
            tb->insertAction(anchor, act);
            ++count;
        }
    }
    tb->setProperty("driveCount", count);
    if (tb->property("onlyDrives").toBool() && tb->property("cfgVisible").isValid())
        tb->setVisible(tb->property("cfgVisible").toBool() && count > 0);
}

} // namespace ToolbarBuilder
