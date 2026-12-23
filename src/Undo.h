// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDateTime>
#include <QList>
#include <QPair>
#include <QString>

class Job;

// Undo for file operations (Edit > Undo, Ctrl+Z; Edit > Undo History...; "Undo"). A history of
// the latest steps, as many as Preferences > Windows > Undo allows:
//  - renames, new folders
//  - local copies (the copies go to the trash) and moves (moved back)
//  - deletes to the trash (the items come back from the trash)
//  - files that a copy or move overwrote, when that option is on: they go to the trash first and
//    come back from there
// Not undoable: permanent deletes (Shift+Del), anything on SFTP servers or inside archives, changes
// made by other programs in between, and overwrites while the trash option is off.
namespace Undo {
enum Kind { Rename, NewFolder, Copy, Move, Delete };
struct Step {
    Kind kind = Rename;
    QList<QPair<QString, QString>> items;     // (before, after); NewFolder: ("", folder); Delete: (path, path in trash)
    QList<QPair<QString, QString>> trashed;   // Copy / Move: targets that were overwritten -> where they are in the trash
    QDateTime when;
};
Step make(Kind kind, const QList<QPair<QString, QString>>& items);
Step stepFor(const ::Job* job);   // what a finished job did that can be taken back
void push(Step s);               // a no-op while the history size is 0
bool canUndo();
QString describe();              // the newest step: "Undo rename of "x.txt"" ("" = nothing to undo)
QString describe(const Step& s);
QList<Step> history();           // oldest first
// Takes the newest step back; message tells what happened.
bool undoLast(QString* message);
// The newest `count` steps, newest first (Undo History: "Undo to Here").
bool undoSteps(int count, QString* message);
void clear();

void setMaxSteps(int n);         // Preferences: 0 = no undo
int maxSteps();
// Preferences: a copy or move that overwrites a file moves the old one to the trash first (worker threads read it)
void setTrashOverwritten(bool on);
bool trashOverwritten();

// Puts an item that QFile::moveToTrash moved back where it was (and removes the trash's note about it).
bool restoreFromTrash(const QString& original, const QString& inTrash, QString* error = nullptr);
}
