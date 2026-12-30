// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "SettingsSets.h"
#include "UtilsJson.h"
#include "DisplayConfig.h"
#include "Window.h"
#include "InternalCommands.h"
#include "Secrets.h"
#include "SftpUi.h"
#include "ToolbarBuilder.h"
#include "ZipReader.h"
#include "ZipWriter.h"
#include "FindPanel.h"
#include "FindResults.h"
#include "Icons.h"
#include "Layouts.h"
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

namespace SettingsSets {
namespace {

const QString kDefault = QStringLiteral("Default");

// The "display" keys of setup.json each display group owns; keys of no group go to "general".
const QHash<QString, QStringList>& displayKeys()
{
    static const QHash<QString, QStringList> k{
        {"filedisplay", {"columns", "resultsColumns", "sort", "foldersFirst", "view", "recursive", "filterBar", "showHidden", "drag", "rename", "servers"}},
        {"mouse", {"mouse", "fileTypes", "selectBy", "selectFolderLeft"}},
        {"tabs", {"tabs", "pathColors"}},
        {"windows", {"windowTitle", "statusBar", "jobs", "undo", "findResults", "openMenusOnHover", "lockToolbars", "driveLabelChars"}},
        {"aliases", {"aliases"}},
        {"general", {"language", "icons", "archives"}},
    };
    return k;
}

bool isDisplayGroup(const QString& g) { return displayKeys().contains(g); }

QString groupOfKey(const QString& key)
{
    for (auto it = displayKeys().cbegin(); it != displayKeys().cend(); ++it)
        if (it.value().contains(key)) return it.key();
    return QStringLiteral("general");
}

QString configDir() { return ToolbarBuilder::configDir(); }
QString serversFile() { return configDir() + QStringLiteral("/servers.json"); }
QString scriptsDir() { return configDir() + QStringLiteral("/scripts"); }

bool copyFile(const QString& from, const QString& to)
{
    QDir().mkpath(QFileInfo(to).absolutePath());
    QFile::remove(to);
    return QFile::copy(from, to);
}

bool copyDir(const QString& from, const QString& to)
{
    QDir(to).removeRecursively();
    QDir().mkpath(to);
    bool ok = true;
    QDirIterator it(from, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        ok = copyFile(f, to + '/' + QDir(from).relativeFilePath(f)) && ok;
    }
    return ok;
}

QJsonObject activeMap() { return UtilsJson::read(setsDir() + QStringLiteral("/active.json")); }

// live -> folder
bool capture(const QString& group, const QString& dir)
{
    QDir().mkpath(dir);
    if (group == "toolbars") {
        const QJsonObject cfg = ToolbarBuilder::loadConfig();
        // with the version, so a set saved by an older Directory Maestro gets the later menu changes when it comes back
        return UtilsJson::write(dir + "/settings.json", QJsonObject{{"toolbars", cfg.value("toolbars")}, {"contextMenus", cfg.value("contextMenus")},
                                                     {"hotkeys", cfg.value("hotkeys")}, {"configVersion", cfg.value("configVersion")}});
    }
    if (isDisplayGroup(group)) {
        const QJsonObject display = ToolbarBuilder::loadConfig().value("display").toObject();
        QJsonObject mine;
        for (auto it = display.begin(); it != display.end(); ++it)
            if (groupOfKey(it.key()) == group) mine[it.key()] = it.value();
        return UtilsJson::write(dir + "/settings.json", QJsonObject{{"display", mine}});
    }
    if (group == "sftp") {
        const QString live = serversFile();
        const QString name = QFileInfo(live).fileName();
        QFile::remove(dir + '/' + name);
        return !QFileInfo::exists(live) || copyFile(live, dir + '/' + name);
    }
    if (group == "scripts") return copyDir(scriptsDir(), dir + "/scripts");
    return false;
}

// folder -> live (a missing file means the built-in defaults)
bool restore(const QString& group, const QString& dir, bool defaults)
{
    if (group == "toolbars") {
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        const QJsonObject set = defaults ? QJsonObject() : UtilsJson::read(dir + "/settings.json");
        cfg["toolbars"] = set.contains("toolbars") ? set.value("toolbars") : ToolbarBuilder::defaultConfig().value("toolbars");
        cfg["contextMenus"] = set.contains("contextMenus") ? set.value("contextMenus") : ToolbarBuilder::defaultConfig().value("contextMenus");
        cfg["hotkeys"] = (set.contains("hotkeys") ? set.value("hotkeys") : ToolbarBuilder::defaultConfig().value("hotkeys")).toArray();
        if (set.contains("toolbars") && set.value("configVersion").toInt() > 0
            && set.value("configVersion").toInt() < cfg.value("configVersion").toInt())
            cfg["configVersion"] = set.value("configVersion");
        if (!ToolbarBuilder::saveUserConfig(cfg)) return false;
        ToolbarBuilder::loadConfig();   // migrates an older set once and saves it
        return true;
    }
    if (isDisplayGroup(group)) {
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        QJsonObject display = cfg.value("display").toObject();
        for (const QString& k : display.keys())
            if (groupOfKey(k) == group) display.remove(k);
        const QJsonObject set = defaults ? QJsonObject() : UtilsJson::read(dir + "/settings.json").value("display").toObject();
        for (auto it = set.begin(); it != set.end(); ++it)
            if (groupOfKey(it.key()) == group) display[it.key()] = it.value();
        // keys left out take the built-in defaults: written in full, so the file says what is used
        const QJsonObject full = DisplayConfig::fromJson(display).toJson();
        cfg["display"] = full;
        return ToolbarBuilder::saveUserConfig(cfg);
    }
    if (group == "sftp") {
        const QString live = serversFile();
        const QString saved = dir + '/' + QFileInfo(live).fileName();
        QFile::remove(live);
        return defaults || !QFileInfo::exists(saved) || copyFile(saved, live);
    }
    if (group == "scripts") {
        if (defaults || !QFileInfo::exists(dir + "/scripts")) return QDir(scriptsDir()).removeRecursively() || true;
        return copyDir(dir + "/scripts", scriptsDir());
    }
    return false;
}

void setActive(const QString& group, const QString& set)
{
    QJsonObject m = activeMap();
    m[group] = set;
    UtilsJson::write(setsDir() + QStringLiteral("/active.json"), m);
}

bool known(const QString& group)
{
    for (const Group& g : groups()) if (g.id == group) return true;
    return false;
}
} // namespace

QList<Group> groups()
{
    return {
        {"toolbars", QCoreApplication::translate("SettingsSets", "Toolbars and menus")},
        {"filedisplay", QCoreApplication::translate("SettingsSets", "File displays (columns, views, filter, drag, rename)")},
        {"mouse", QCoreApplication::translate("SettingsSets", "Mouse and file types")},
        {"tabs", QCoreApplication::translate("SettingsSets", "Tabs and dual pane colours")},
        {"windows", QCoreApplication::translate("SettingsSets", "Windows (title, status bar, jobs, undo)")},
        {"aliases", QCoreApplication::translate("SettingsSets", "Path aliases")},
        {"sftp", QCoreApplication::translate("SettingsSets", "SFTP bookmarks")},
        {"scripts", QCoreApplication::translate("SettingsSets", "Scripts")},
        {"general", QCoreApplication::translate("SettingsSets", "Language, icons and archives")},
    };
}

QString titleOf(const QString& group)
{
    for (const Group& g : groups()) if (g.id == group) return g.title;
    return group;
}

QString setsDir() { return configDir() + QStringLiteral("/sets"); }
QStringList displayKeysOf(const QString& group) { return displayKeys().value(group); }
QString folderOf(const QString& group, const QString& set) { return setsDir() + '/' + group + '/' + set; }

bool isValidName(const QString& name)
{
    static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|]"));
    const QString n = name.trimmed();
    return !n.isEmpty() && n.size() <= 60 && !n.contains(bad) && n != "." && n != "..";
}

QString active(const QString& group)
{
    const QString a = activeMap().value(group).toString();
    return isValidName(a) ? a : kDefault;
}

QStringList sets(const QString& group)
{
    QStringList out = QDir(setsDir() + '/' + group).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase);
    const QString a = active(group);
    if (!out.contains(a, Qt::CaseInsensitive)) out.prepend(a);
    return out;
}

bool saveActive(const QString& group)
{
    return known(group) && capture(group, folderOf(group, active(group)));
}

bool switchTo(const QString& group, const QString& set, QString* error)
{
    if (!known(group) || !isValidName(set)) { if (error) *error = QCoreApplication::translate("SettingsSets", "Not a valid name"); return false; }
    const QString cur = active(group);
    if (!saveActive(group)) { if (error) *error = QCoreApplication::translate("SettingsSets", "The active set could not be saved"); return false; }
    if (set.compare(cur, Qt::CaseInsensitive) == 0) return true;
    const QString dir = folderOf(group, set);
    if (!QFileInfo(dir).isDir()) copyDir(folderOf(group, cur), dir);   // new: a copy of the active one
    if (!restore(group, dir, false)) { if (error) *error = QCoreApplication::translate("SettingsSets", "The set could not be put in place"); return false; }
    setActive(group, set);
    applyToRunning();
    return true;
}

bool create(const QString& group, const QString& set, bool fromDefaults, QString* error)
{
    if (!known(group) || !isValidName(set)) { if (error) *error = QCoreApplication::translate("SettingsSets", "Not a valid name"); return false; }
    for (const QString& s : sets(group))
        if (s.compare(set, Qt::CaseInsensitive) == 0) { if (error) *error = QCoreApplication::translate("SettingsSets", "A set of that name exists already"); return false; }
    saveActive(group);
    const QString dir = folderOf(group, set);
    if (fromDefaults) {
        QDir().mkpath(dir);
        // the defaults of this group: put them in place for a moment and keep a copy
        const QString cur = folderOf(group, active(group));
        restore(group, QString(), true);
        capture(group, dir);
        restore(group, cur, false);
        return true;
    }
    return copyDir(folderOf(group, active(group)), dir);
}

bool rename(const QString& group, const QString& from, const QString& to, QString* error)
{
    if (!known(group) || !isValidName(to)) { if (error) *error = QCoreApplication::translate("SettingsSets", "Not a valid name"); return false; }
    for (const QString& s : sets(group))
        if (s.compare(to, Qt::CaseInsensitive) == 0 && s.compare(from, Qt::CaseInsensitive) != 0) {
            if (error) *error = QCoreApplication::translate("SettingsSets", "A set of that name exists already");
            return false;
        }
    const bool isActive = active(group) == from;
    if (isActive) saveActive(group);
    QDir().mkpath(setsDir() + '/' + group);
    const QString a = folderOf(group, from), b = folderOf(group, to);
    if (QFileInfo(a).isDir() && !QDir().rename(a, b)) {
        // only the case differs on a case-insensitive file system: through a temporary name
        const QString tmp = a + QStringLiteral(".renaming");
        if (!(QDir().rename(a, tmp) && QDir().rename(tmp, b))) {
            if (error) *error = QCoreApplication::translate("SettingsSets", "Could not rename the folder");
            return false;
        }
    }
    if (isActive) setActive(group, to);
    return true;
}

bool remove(const QString& group, const QString& set, QString* error)
{
    if (active(group) == set) { if (error) *error = QCoreApplication::translate("SettingsSets", "The active set cannot be deleted: switch to another one first"); return false; }
    return QDir(folderOf(group, set)).removeRecursively();
}

bool resetToDefaults(const QString& group)
{
    if (!known(group)) return false;
    const bool ok = restore(group, QString(), true) && capture(group, folderOf(group, active(group)));
    applyToRunning();
    return ok;
}

bool exportSet(const QString& group, const QString& set, const QString& zipFile, QString* error)
{
    if (active(group) == set) saveActive(group);
    ZipWriter z(zipFile);
    if (!z.isOpen()) { if (error) *error = z.errorString(); return false; }
    const bool ok = z.addFolder(folderOf(group, set), group + '/' + set + '/') && z.close();
    if (!ok && error) *error = z.errorString();
    return ok;
}

QString defaultBackupPath()
{
    QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (docs.isEmpty()) docs = QDir::homePath();
    return docs + QStringLiteral("/DirectoryMaestro-settings-%1.zip").arg(QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"));
}

namespace {
/// The word for each part of a reset, as commands and tests write it (resetPartsOf).
const QList<QPair<int, QString>>& partWords()
{
    static const QList<QPair<int, QString>> w{
        {ResetLayout, "layout"}, {ResetOtherLayouts, "otherLayouts"}, {ResetSets, "sets"}, {ResetSession, "session"},
        {ResetState, "state"}, {ResetFileLog, "fileLog"}, {ResetIcons, "icons"}, {ResetScripts, "scripts"},
        {ResetSftpBookmarks, "sftpBookmarks"}, {ResetSftpPasswords, "sftpPasswords"}};
    return w;
}

/// Removes the saved sets of settings group `group` and forgets which of them was active.
bool dropSetGroup(const QString& group)
{
    const QString dir = setsDir() + '/' + group;
    const bool ok = !QFileInfo::exists(dir) || QDir(dir).removeRecursively();
    QJsonObject m = activeMap();
    if (m.contains(group)) {
        m.remove(group);
        UtilsJson::write(setsDir() + QStringLiteral("/active.json"), m);
    }
    return ok;
}
} // namespace

/// Every part Reset Configuration can reset, in the order the dialog lists them, with a title and a line on
/// what it holds. The current layout's name and the folders are filled in. Used by ResetConfigDialog.
QList<ResetItem> resetItems()
{
    return {
        {ResetLayout, QCoreApplication::translate("SettingsSets", "The layout in use: %1").arg(Layouts::current()),
         QCoreApplication::translate("SettingsSets", "Its settings (all of Preferences), toolbars, menus, context menus and keys, and its window arrangement. "
           "It gets the built-in settings.")},
        {ResetOtherLayouts, QCoreApplication::translate("SettingsSets", "All other layouts"),
         QCoreApplication::translate("SettingsSets", "Every other saved layout (Settings > Load Layout) is deleted.")},
        {ResetSets, QCoreApplication::translate("SettingsSets", "Settings sets"),
         QCoreApplication::translate("SettingsSets", "The saved settings sets (Preferences > General > Settings Sets), except those of SFTP bookmarks and scripts.")},
        {ResetSession, QCoreApplication::translate("SettingsSets", "Last session"),
         QCoreApplication::translate("SettingsSets", "The windows and tabs that open at the next start, the fields of Find and the kept find results.")},
        {ResetState, QCoreApplication::translate("SettingsSets", "Remembered state"),
         QCoreApplication::translate("SettingsSets", "Window positions, recent folders, the undo steps and other things Directory Maestro remembers.")},
        {ResetFileLog, QCoreApplication::translate("SettingsSets", "File action log"),
         QCoreApplication::translate("SettingsSets", "The list of copied, moved, renamed and deleted files (Tools > Log).")},
        {ResetIcons, QCoreApplication::translate("SettingsSets", "Own icon themes"),
         QCoreApplication::translate("SettingsSets", "Icon themes you added in %1.").arg(QDir::toNativeSeparators(Icons::userFolder()))},
        {ResetScripts, QCoreApplication::translate("SettingsSets", "Scripts"),
         QCoreApplication::translate("SettingsSets", "Your scripts in %1 and their settings sets. Not part of the configuration: kept unless chosen.")
             .arg(QDir::toNativeSeparators(scriptsDir()))},
        {ResetSftpBookmarks, QCoreApplication::translate("SettingsSets", "SFTP bookmarks"),
         QCoreApplication::translate("SettingsSets", "The saved servers and their settings sets. Not part of the configuration: kept unless chosen.")},
        {ResetSftpPasswords, QCoreApplication::translate("SettingsSets", "Saved SFTP passwords"),
         QCoreApplication::translate("SettingsSets", "Passwords and key passphrases of the SFTP bookmarks in %1. Kept unless chosen.").arg(Secrets::storeName())},
    };
}

/// The parts named in `words` (blank- or comma-separated): "configuration" (kResetConfiguration), "everything"
/// (kResetEverything), or part names such as "layout", "session", "scripts" (see partWords). Unknown words are
/// left out. Example: resetPartsOf("layout session") == (ResetLayout | ResetSession)
int resetPartsOf(const QString& words)
{
    int parts = 0;
    static const QRegularExpression sep(QStringLiteral("[,\\s]+"));
    for (const QString& w : words.split(sep, Qt::SkipEmptyParts)) {
        if (w.compare(QLatin1String("configuration"), Qt::CaseInsensitive) == 0) parts |= kResetConfiguration;
        else if (w.compare(QLatin1String("everything"), Qt::CaseInsensitive) == 0) parts |= kResetEverything;
        else
            for (const auto& [part, word] : partWords())
                if (w.compare(word, Qt::CaseInsensitive) == 0) parts |= part;
    }
    return parts;
}

bool backupAll(const QString& zipFile, QString* error)
{
    for (const Group& g : groups()) saveActive(g.id);
    ZipWriter z(zipFile);
    if (!z.isOpen()) { if (error) *error = z.errorString(); return false; }
    bool ok = z.addFolder(configDir(), QStringLiteral("Directory Maestro/"));
    // the remembered state (QSettings) as a readable list
    QSettings s;
    QJsonObject state;
    for (const QString& k : s.allKeys()) {
        const QVariant v = s.value(k);
        state[k] = v.typeId() == QMetaType::QByteArray   // restoreBackup turns them back into bytes
                       ? QJsonValue(QJsonObject{{"base64", QString::fromLatin1(v.toByteArray().toBase64())}})
                       : QJsonValue::fromVariant(v);
    }
    ok = z.addFile(QStringLiteral("state.json"), QJsonDocument(state).toJson()) && ok;
    ok = z.close() && ok;
    if (!ok && error) *error = z.errorString();
    return ok;
}

/// Resets the chosen `parts` (ResetPart flags). The layout in use gets the built-in settings (a layout other than
/// Default gets them written, so it does not borrow Default's); with every part kept there (kResetConfigFolder),
/// the whole configuration folder goes, as at a fresh install. Settings of the running program are not reloaded: Reset Configuration restarts or
/// quits afterwards. Returns false, with the paths in *error, when something could not be removed.
/// Example: reset(kResetConfiguration) keeps scripts, SFTP bookmarks and passwords
bool reset(int parts, QString* error)
{
    QStringList failed;
    const auto gone = [&](const QString& path) {   // a file or folder; one that is not there is fine
        const QFileInfo fi(path);
        if (!fi.exists() && !fi.isSymLink()) return;
        if (!(fi.isDir() && !fi.isSymLink() ? QDir(path).removeRecursively() : QFile::remove(path)))
            failed << QDir::toNativeSeparators(path);
    };
    if (parts & ResetSftpPasswords) {   // of every bookmark, also in sets that are not active
        QSet<QString> ids;
        QStringList files{serversFile()};
        QDirIterator it(setsDir() + "/sftp", {QStringLiteral("servers.json")}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) files << it.next();
        for (const QString& f : files)
            for (const QJsonValue& v : UtilsJson::read(f).value("servers").toArray()) {
                const QJsonObject o = v.toObject();
                ids.insert(o.value("id").toString().isEmpty() ? o.value("url").toString() : o.value("id").toString());
            }
        for (const QString& id : std::as_const(ids)) {
            Secrets::remove(QStringLiteral("sftp/%1/password").arg(id));
            Secrets::remove(QStringLiteral("sftp/%1/passphrase").arg(id));
        }
    }
    if (parts & ResetState) {
        QSettings().clear();
        QSettings().sync();
        RecentFolders::clear();
        Undo::clear();
    }
    if (parts & ResetFileLog) {
        const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (!data.isEmpty() && data != configDir()) gone(data + QStringLiteral("/file_actions.log"));
    }
    if ((parts & kResetConfigFolder) == kResetConfigFolder) {
        gone(configDir());
    } else {
        const QString current = Layouts::current();
        if (parts & ResetOtherLayouts) {
            for (const QString& name : Layouts::names())
                if (name != current) gone(Layouts::folderOf(name));
            gone(Layouts::legacyFile());
        }
        if (parts & ResetLayout) {
            const QString dir = Layouts::folderOf(current);
            gone(dir);
            if (current != QLatin1String("Default")) {   // a layout without files would take Default's
                QDir().mkpath(dir);
                if (!ToolbarBuilder::saveUserConfig(ToolbarBuilder::defaultConfig())) failed << QDir::toNativeSeparators(dir);
            }
        }
        if (parts & ResetSets)
            for (const Group& g : groups())
                if (g.id != QLatin1String("sftp") && g.id != QLatin1String("scripts") && !dropSetGroup(g.id))
                    failed << QDir::toNativeSeparators(setsDir() + '/' + g.id);
        if (parts & ResetSession) {
            gone(Layouts::sessionFile());
            gone(FindPanel::stateFile());
            gone(FindResults::folder());
        }
        if (parts & ResetIcons) gone(Icons::userFolder());
        if (parts & ResetScripts) {
            gone(scriptsDir());
            if (!dropSetGroup(QStringLiteral("scripts"))) failed << QDir::toNativeSeparators(setsDir() + "/scripts");
        }
        if (parts & ResetSftpBookmarks) {
            gone(serversFile());
            if (!dropSetGroup(QStringLiteral("sftp"))) failed << QDir::toNativeSeparators(setsDir() + "/sftp");
        }
    }
    if (!failed.isEmpty() && error)
        *error = QCoreApplication::translate("SettingsSets", "Some files could not be removed: %1").arg(failed.join(QStringLiteral(", ")));
    return failed.isEmpty();
}

/// Brings back a backup of backupAll (Settings > Restore Configuration...): the configuration folder becomes the
/// backup's "Directory Maestro/" folder, and the remembered state is that of its state.json. Saved SFTP
/// passwords and the file action log stay as they are (the backup has neither). Every entry is read and checked
/// first: a file that is no such backup, or a damaged one, changes nothing. As after reset, the running program
/// is not reloaded: Restore Configuration restarts afterwards.
/// Example: if (!restoreBackup("C:/Users/me/Documents/DirectoryMaestro-settings-2026-12-29.zip", &err)) ...
bool restoreBackup(const QString& zipFile, QString* error)
{
    const auto fail = [error](const QString& text) { if (error) *error = text; return false; };
    const ZipReader zip(zipFile);
    if (!zip.isOpen()) return fail(zip.errorString());
    const QString prefix = QStringLiteral("Directory Maestro/");
    QList<QPair<QString, QByteArray>> files;
    for (const QString& name : zip.names()) {
        if (!name.startsWith(prefix)) continue;
        const QString rel = name.mid(prefix.size());
        if (rel.isEmpty() || rel.contains(u'\\') || rel.contains(u':') || rel.startsWith(u'/')
            || rel.split(u'/').contains(QStringLiteral("..")))
            return fail(QCoreApplication::translate("SettingsSets", "The backup has a file outside the configuration folder: %1").arg(name));
        bool ok = false;
        files.append({rel, zip.read(name, &ok)});
        if (!ok) return fail(QCoreApplication::translate("SettingsSets", "The backup is damaged: %1").arg(name));
    }
    if (files.isEmpty())
        return fail(QCoreApplication::translate("SettingsSets", "This is no backup of Directory Maestro's configuration"));
    bool stateOk = false;
    const QByteArray stateJson = zip.names().contains(QStringLiteral("state.json")) ? zip.read(QStringLiteral("state.json"), &stateOk) : QByteArray();
    const QJsonObject state = QJsonDocument::fromJson(stateJson).object();

    QString err;
    if (!reset(kResetConfigFolder | ResetState, &err)) return fail(err);
    QStringList failed;
    for (const auto& [rel, data] : std::as_const(files)) {
        const QString path = configDir() + u'/' + rel;
        QDir().mkpath(QFileInfo(path).path());
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size()) failed << QDir::toNativeSeparators(path);
    }
    if (stateOk) {
        QSettings settings;
        for (auto it = state.begin(); it != state.end(); ++it) {
            const QJsonValue v = it.value();
            settings.setValue(it.key(), v.isObject() && v.toObject().contains("base64")
                                            ? QVariant(QByteArray::fromBase64(v.toObject().value("base64").toString().toLatin1()))
                                            : v.toVariant());
        }
        settings.sync();
    }
    if (!failed.isEmpty())
        return fail(QCoreApplication::translate("SettingsSets", "Some files could not be written: %1").arg(failed.join(QStringLiteral(", "))));
    return true;
}

/// Everything, as at a fresh install (--reset-config): reset(kResetEverything).
bool resetAll(QString* error)
{
    return reset(kResetEverything, error);
}

/// Screenshot mode (main, `--screenshot`, before anything reads a setting): copies the settings folders
/// (AppConfigLocation: layouts, session, scripts, icons; AppDataLocation: the file action log) and the
/// remembered state (QSettings: the registry on Windows) into Qt's test-mode folders and switches test mode
/// on. Every path the program uses then points into that copy: whatever it writes, moves or deletes there
/// (a migration, a repair, the session, a command run with `--command`) leaves your own settings as they
/// are. The copy is made fresh at each start. Returns the sandbox's config folder.
QString enterSandbox()
{
    using SP = QStandardPaths;
    const QList<SP::StandardLocation> kinds{SP::AppConfigLocation, SP::AppDataLocation};
    QStringList real;
    for (SP::StandardLocation k : kinds) real << SP::writableLocation(k);
    QVariantMap state;   // read with the native format, before it is switched
    {
        const QSettings native;
        for (const QString& key : native.allKeys()) state.insert(key, native.value(key));
    }
    SP::setTestModeEnabled(true);
    for (int i = 0; i < kinds.size(); ++i) {
        const QString box = SP::writableLocation(kinds[i]);
        if (box != real[i] && !real[i].isEmpty()) copyDir(real[i], box);   // copyDir empties box first; never the real one
    }
    // the remembered state: an INI file in the sandbox from now on (QSettings() uses the default format)
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, SP::writableLocation(SP::GenericConfigLocation));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings box;
    box.clear();
    for (auto it = state.cbegin(); it != state.cend(); ++it) box.setValue(it.key(), it.value());
    box.sync();
    return SP::writableLocation(SP::AppConfigLocation);
}

void applyToRunning()
{
    const DisplayConfig c = DisplayConfig::load();
    c.applyGlobal();
    Window::applyDisplayToAll(c);
    Window::reloadAllToolbars();
}
} // namespace SettingsSets
