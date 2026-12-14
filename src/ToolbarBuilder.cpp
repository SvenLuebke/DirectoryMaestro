#include "ContextMenu.h"
#include "Messages.h"
#include "SftpUi.h"
#include <QPointer>
#include "ToolbarBuilder.h"
#include <QCoreApplication>
#include "BarMenu.h"
#include "CommandRegistry.h"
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
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStyle>
#include <QToolBar>
#include <QToolButton>
#include <QColor>
#include <QRegularExpression>
#include <QSettings>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include <QFileIconProvider>
#endif

namespace ToolbarBuilder {

QString configDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
}

QString layoutsDir() { return configDir() + QStringLiteral("/layout"); }
QString defaultLayoutDir() { return layoutsDir() + QStringLiteral("/Default"); }
QString currentLayoutFile() { return configDir() + QStringLiteral("/current_layout.json"); }

static bool validLayoutName(const QString& n)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|]"));
    return !n.isEmpty() && n.size() <= 60 && !n.contains(bad) && !n.startsWith('.') && n == n.trimmed();
}

QString currentLayout()
{
    QFile f(currentLayoutFile());
    if (f.open(QIODevice::ReadOnly)) {
        const QString n = QJsonDocument::fromJson(f.readAll()).object().value("layout").toString();
        if (validLayoutName(n) && QFileInfo(layoutsDir() + '/' + n).isDir()) return n;
    }
    return QStringLiteral("Default");
}

QString settingsDir() { return layoutsDir() + '/' + currentLayout(); }
QString userConfigPath() { return settingsDir() + "/setup.json"; }

static bool readJsonFile(const QString& file, QJsonObject* out)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QJsonParseError err;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !d.isObject()) {
        // e.g. a comma too many after editing by hand: shown at once (Tools > Log, Output)
        Messages::report(QObject::tr("%1 cannot be read (at character %2): %3")
                             .arg(QDir::toNativeSeparators(file)).arg(err.offset).arg(err.errorString()));
        return false;
    }
    *out = d.object();
    return true;
}

static bool writeJsonFile(const QString& path, const QJsonObject& o)
{
    QSaveFile f(path);   // atomic: never leaves a half-written file behind
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

// Only a plain file name inside the config folder: a setup file can never point anywhere else.
static QString safeName(const QString& file) { return QFileInfo(file).fileName(); }

bool setCurrentLayout(const QString& name)
{
    if (!validLayoutName(name)) return false;
    QDir().mkpath(configDir());
    return writeJsonFile(currentLayoutFile(), QJsonObject{{"layout", name}});
}

// A file a layout folder does not have comes from the Default layout, then from the built-in defaults
static bool readWithFallback(const QString& dir, const QString& file, QJsonObject* out, bool fallback, bool* borrowed)
{
    if (QFile::exists(dir + '/' + file) && readJsonFile(dir + '/' + file, out)) return true;
    if (!fallback) return false;
    *borrowed = true;
    if (QDir(dir) != QDir(defaultLayoutDir()) && readJsonFile(defaultLayoutDir() + '/' + file, out)) return true;
    return file != QLatin1String("setup.json") && QFile::exists(":/defaults/" + file)
           && readJsonFile(":/defaults/" + file, out);
}

// setup.json + the toolbar files it lists -> the in-memory config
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

QJsonObject defaultConfig()
{
    QJsonObject o;
    assemble(":/defaults", &o, false);
    return o;
}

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

bool saveUserConfig(const QJsonObject& config) { return saveConfigTo(settingsDir(), config); }

bool readConfigFrom(const QString& dir, QJsonObject* out) { return assemble(dir, out); }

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

QString proposedFileName(const QString& title)
{
    QString clean;
    for (const QChar c : title.trimmed()) clean += (c.isLetterOrNumber() || c == '_' || c == '-') ? c : QChar('_');
    while (clean.contains(QStringLiteral("__"))) clean.replace(QStringLiteral("__"), QStringLiteral("_"));
    return QStringLiteral("toolbar_%1.json").arg(clean.isEmpty() ? QStringLiteral("bar") : clean);
}

bool saveConfigTo(const QString& dir, const QJsonObject& config)
{
    QDir().mkpath(dir);
    // the toolbar files the folder's setup lists now: one no longer used afterwards (renamed, deleted) goes
    QStringList before;
    {
        QFile f(dir + QStringLiteral("/setup.json"));
        if (f.open(QIODevice::ReadOnly))
            for (const QJsonValue& e : QJsonDocument::fromJson(f.readAll()).object().value("toolbars").toArray())
                if (const QString n = safeName(e.toObject().value("file").toString()); !n.isEmpty()) before << n;
    }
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
        ok = writeJsonFile(dir + '/' + file, bar) && ok;
    }
    QJsonObject setup = config;
    setup["toolbars"] = entries;
    if (setup.contains("contextMenus")) {
        ok = writeJsonFile(dir + '/' + contextMenusFile(), setup.value("contextMenus").toObject()) && ok;
        setup.remove("contextMenus");
    }
    if (setup.contains("hotkeys")) {
        ok = writeJsonFile(dir + '/' + hotkeysFile(), QJsonObject{{"hotkeys", setup.value("hotkeys").toArray()}}) && ok;
        setup.remove("hotkeys");
    }
    const bool written = writeJsonFile(dir + "/setup.json", setup) && ok;   // written last: it only refers to files that exist
    if (written)
        for (const QString& old : std::as_const(before))
            if (!used.contains(old, Qt::CaseInsensitive) && old.compare(QStringLiteral("setup.json"), Qt::CaseInsensitive) != 0)
                QFile::remove(dir + '/' + old);
    return written;
}

QString ensureUserConfig()
{
    if (!QFile::exists(userConfigPath()) && !saveUserConfig(loadConfig())) return {};
    return settingsDir();
}

static constexpr int kConfigVersion = 39;      // raised for each change that saved configurations need too
static constexpr int kMinConfigVersion = 35;   // older ones get the default toolbars (no step-by-step upgrade)

static bool hasCommand(const QJsonArray& items, const QString& cmd)
{
    for (const QJsonValue& v : items) {
        const QJsonObject o = v.toObject();
        if (o.value("command").toString() == cmd) return true;
        if (hasCommand(o.value("items").toArray(), cmd)) return true;
    }
    return false;
}

// Inserts {"command": cmd} into the top-level menu called `menuLabel` of the "menus" bar, after `after`
// (or at the start), unless the command is in that menu already. The user's own arrangement is kept.
// The menu is found by its label, or (renamed/translated menus) by a command it is known to contain.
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
            if (menu.value("type").toString() != "menu") continue;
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

// Drops separators at the start, at the end and next to each other.
[[maybe_unused]] static void tidySeparators(QJsonArray& items)   // for migration steps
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

// Visits every item of every bar (menus included) until fn returns true.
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

// Gives the first item running `cmd` the key `key`, unless some item uses that key already (then the
// user has decided otherwise). Nothing is added when no item runs `cmd`.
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

// Every entry that can carry a key, in the order the window claims keys: the bars' buttons and menu
// entries, the keys without a button, the context menus' entries. fn returns true to stop.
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

// The key of the first entry running `cmd` that has one (switched-off entries and keys do not count)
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

// The key goes to the entry whose key commandShortcut reports (a button, a key without a button or a
// context menu entry); without one, to the first button or menu entry running `cmd` (added to the File
// menu if there is none). Any other entry that had that key loses it, so the key means only this
// command. An empty key removes it (a key without a button goes as a whole).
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

// Step 36: a Help menu at the end of the menu bar (Help, About), unless About is somewhere already.
// Version 37: the default path aliases point to "shell:" folders (looked up when used, so they follow a
// folder moved in Windows). An alias whose fixed path still is where its default leads now becomes the
// "shell:" one; the new default aliases (photos, music, videos, appdata, ...) are added where their name
// is free. Aliases the person pointed elsewhere stay. No "aliases" at all: the defaults apply anyway.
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

// Version 39: a right-click on the empty space of the list opens the folder's menu (it did nothing). A
// saved configuration has "nothing" written out (the old default), so it gets the new one; a command the
// person chose stays.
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

// 38: Ctrl+N makes a new folder (F7 still does, as a key of its own), Ctrl+Shift+N opens a new window.
// Only when New Window still has Ctrl+N and Ctrl+Shift+N is free: other keys were chosen on purpose.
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

// The configuration files carry "configVersion". A change to the shipped toolbars or menus that a saved
// configuration should get too raises kConfigVersion and adds a step here, e.g.
//     if (version < 39) addToMenu(cfg, "Window", "layout.dual", "view.something", "view.preview");
// (helpers above: addToMenu, setShortcutIfFree, setCommandShortcut, forEachItem, tidySeparators).
// The steps up to version 34 were removed (December 2026; 35 renamed the old "lister" names): a configuration older than
// kMinConfigVersion gets the default toolbars instead; loadConfig() keeps its files as .bak.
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
    cfg["configVersion"] = kConfigVersion;
    return true;
}

// The files of a configuration that is replaced: kept as "<name>.v<version>.bak" next to them.
static void backupConfigFiles(const QString& dir, int version)
{
    const QStringList files = QDir(dir).entryList({QStringLiteral("*.json")}, QDir::Files);
    for (const QString& f : files) {
        const QString bak = dir + '/' + f + QStringLiteral(".v%1.bak").arg(version);
        QFile::remove(bak);
        QFile::copy(dir + '/' + f, bak);
    }
}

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

void applyVisibility(Window* l)
{
    for (QToolBar* tb : l->findChildren<QToolBar*>())
        if (tb->property("cfgVisible").isValid())
            tb->setVisible(tb->property("cfgVisible").toBool()
                           && !(tb->property("onlyDrives").toBool() && tb->property("driveCount").toInt() == 0));
}

// Items and toolbars may carry  "platform": "windows" | "linux" | "macos" | "unix"  (comma separated);
// they are skipped on other systems. Lets one config serve Linux and Windows.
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

bool isEnabled(const QJsonObject& o) { return !o.value(kDisabled).toBool(); }
bool isKeyEnabled(const QJsonObject& o) { return !o.value(kKeyDisabled).toBool(); }
bool isActive(const QJsonObject& o) { return isEnabled(o) && platformMatches(o); }

void setEnabled(QJsonObject& o, bool on)
{
    if (on) o.remove(kDisabled); else o[kDisabled] = true;
}

void setKeyEnabled(QJsonObject& o, bool on)
{
    if (on) o.remove(kKeyDisabled); else o[kKeyDisabled] = true;
}

// Labels of the built-in bars are translated (see ToolbarTexts.cpp); your own stay as typed.
static QString uiText(const QString& s)
{
    return s.isEmpty() ? s : QCoreApplication::translate("Toolbars", s.toUtf8().constData());
}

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

// Every entry remembers where it came from (bar id + index path), for the Alt+right-click edit menu.
// entryStyle of a menu: "" = icon and text, "text" = text only, "icon" = icon only (text as tooltip)
static void styleEntry(QAction* a, const QString& style)
{
    if (style == QLatin1String("text")) a->setIconVisibleInMenu(false);
    else if (style == QLatin1String("icon") && !a->icon().isNull()) {
        if (a->toolTip().isEmpty() || a->toolTip() == a->text()) a->setToolTip(a->text());
        a->setText(QString());
    }
}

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

static Qt::ToolButtonStyle styleFromString(const QString& s)
{
    if (s == "text") return Qt::ToolButtonTextOnly;
    if (s == "textBesideIcon") return Qt::ToolButtonTextBesideIcon;
    if (s == "textUnderIcon") return Qt::ToolButtonTextUnderIcon;
    return Qt::ToolButtonIconOnly;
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
            // per-button label on/off, overriding the bar's button style
            if (o.contains("showLabel")) {
                if (auto* b = qobject_cast<QToolButton*>(tb->widgetForAction(a))) {
                    const Qt::ToolButtonStyle bar = tb->toolButtonStyle();
                    if (o.value("showLabel").toBool())
                        b->setToolButtonStyle(bar == Qt::ToolButtonIconOnly ? Qt::ToolButtonTextBesideIcon : bar);
                    else
                        b->setToolButtonStyle(a->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
                }
            }
        }
        BarMenu::tag(a, barId, path);
    }
}

void build(Window* l)
{
    const QJsonObject cfg = loadConfig();
    const bool locked = cfg.value("display").toObject().value("lockToolbars").toBool(true);
    for (const QJsonValue& v : cfg.value("toolbars").toArray()) {
        const QJsonObject o = v.toObject();
        if (!platformMatches(o)) continue;
        const QString id = o.value("id").toString();
        auto* tb = new QToolBar(uiText(o.value("title").toString(id)), l);
        tb->setObjectName(id);            // needed so saveState()/restoreState() can place it
        tb->setMovable(!locked);          // locked: no grip, no dragging, no undocking
        tb->setFloatable(!locked);
        tb->setToolButtonStyle(styleFromString(o.value("style").toString("icon")));
        const int sz = o.value("iconSize").toInt(22);
        tb->setIconSize(QSize(sz, sz));
        // an own background colour ("background"); button texts in black or white, whichever reads better on it
        if (const QColor bg(o.value("background").toString()); bg.isValid()) {
            const QColor text = bg.lightnessF() < 0.55 ? QColor(Qt::white) : QColor(Qt::black);
            tb->setStyleSheet(QStringLiteral("QToolBar { background: %1; } QToolBar > QToolButton { color: %2; }")
                                  .arg(bg.name(), text.name()));
        }

        const QString area = o.value("area").toString("top");
        const Qt::ToolBarArea a = area == "left" ? Qt::LeftToolBarArea
                                : area == "right" ? Qt::RightToolBarArea
                                : area == "bottom" ? Qt::BottomToolBarArea
                                : Qt::TopToolBarArea;
        if (o.value("break").toBool()) l->addToolBarBreak(a);
        l->addToolBar(a, tb);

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
    // keys without a button (Customize Toolbars > Shortcuts): actions of the window's own; when a button
    // has the same key, the button wins (it was claimed first)
    for (const QJsonValue& v : cfg.value("hotkeys").toArray()) {
        const QJsonObject o = v.toObject();
        if (!isActive(o) || o.value("shortcut").toString().isEmpty() || o.value("command").toString().isEmpty()) continue;
        makeAction(o, l);
    }
    ContextMenu::registerKeys(l);   // the keys of the context menu entries (after the toolbars: theirs win)
}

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

void fillDrives(QToolBar* tb, Window* l)
{
    // The list comes from MountWatcher (scanned off the GUI thread); this only builds actions.
    const QList<VolumeInfo> vols = MountWatcher::instance().volumes();
    QStringList sig;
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
            auto* act = new QAction(driveIcon(v), v.label, tb);
            const QString where = QDir::toNativeSeparators(root);
            act->setToolTip(v.source.isEmpty() ? where
                            : QCoreApplication::translate("ToolbarBuilder", "%1  (network drive: %2)").arg(where, v.source));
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
