// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>

// Settings groups with named sets (Preferences > General > Settings Sets). Every group of settings
// (toolbars, file displays, mouse, tabs, windows, path aliases, SFTP bookmarks, scripts,
// language/icons/archives) has a folder of its own, <config>/sets/<group>/<set>/, holding named sets
// such as "Default", "Work" or "Minimal". One set per group is active; switching saves the active one
// (so it is up to date in its folder) and puts the chosen one in place. Each group can be reset to the
// built-in defaults without touching the others. SFTP passwords stay in the system's credential store.
namespace SettingsSets {

struct Group { QString id, title; };
QList<Group> groups();
QString titleOf(const QString& group);

QString setsDir();                                  // <config>/sets
QString folderOf(const QString& group, const QString& set);
QStringList sets(const QString& group);             // at least the active one
QString active(const QString& group);               // "Default" until another one is chosen

// The live settings of a group into the active set's folder (also done before switching / copying)
bool saveActive(const QString& group);
// Puts `set` in place for the group and applies it to every window. A set that does not exist yet
// starts as a copy of the active one.
bool switchTo(const QString& group, const QString& set, QString* error = nullptr);
bool create(const QString& group, const QString& set, bool fromDefaults, QString* error = nullptr);
bool rename(const QString& group, const QString& from, const QString& to, QString* error = nullptr);
bool remove(const QString& group, const QString& set, QString* error = nullptr);   // not the active one
bool resetToDefaults(const QString& group);         // the active set gets the built-in settings
bool exportSet(const QString& group, const QString& set, const QString& zipFile, QString* error = nullptr);
bool isValidName(const QString& name);
// the keys of setup.json's "display" that a group owns (empty for the file groups)
QStringList displayKeysOf(const QString& group);

// Reset Configuration (Settings menu, --reset-config): the parts that can be reset, each on its own
enum ResetPart {
    ResetLayout = 0x1,          // the layout in use: its settings, toolbars, menus, keys and window arrangement
    ResetOtherLayouts = 0x2,    // every other saved layout
    ResetSets = 0x4,            // the saved settings sets (not those of SFTP bookmarks and scripts)
    ResetSession = 0x8,         // the windows, tabs, find fields and kept find results of the last session
    ResetState = 0x10,          // window positions, recent folders, undo steps and other remembered state
    ResetFileLog = 0x20,        // the file action log
    ResetIcons = 0x40,          // own icon themes (<config>/icons)
    ResetScripts = 0x80,        // the scripts folder and its sets
    ResetSftpBookmarks = 0x100, // SFTP bookmarks and their sets
    ResetSftpPasswords = 0x200  // saved SFTP passwords and key passphrases
};
constexpr int kResetConfiguration = ResetLayout | ResetOtherLayouts | ResetSets | ResetSession | ResetState | ResetFileLog;
constexpr int kResetEverything = 0x3ff;   // like a fresh install
// every part kept in the configuration folder: with all of them, the whole folder goes
constexpr int kResetConfigFolder = kResetEverything & ~(ResetState | ResetFileLog | ResetSftpPasswords);
struct ResetItem { int part; QString title, text; };
QList<ResetItem> resetItems();                      // every part with its title and explanation, for the dialog
int resetPartsOf(const QString& words);             // "layout", "configuration", "everything" or part names
bool backupAll(const QString& zipFile, QString* error = nullptr);
bool reset(int parts, QString* error = nullptr);
bool resetAll(QString* error = nullptr);            // reset(kResetEverything)
bool restoreBackup(const QString& zipFile, QString* error = nullptr);   // what backupAll wrote
QString defaultBackupPath();

// Applies the (now changed) settings to the running program
void applyToRunning();

// Screenshot mode (--screenshot): your settings are copied into a sandbox and only that copy is used,
// read, changed and deleted from then on. Your own settings stay exactly as they are.
QString enterSandbox();
}
