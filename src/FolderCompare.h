// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "FolderWalk.h"
#include <QList>
#include <QObject>
#include <QStringList>
#include <QVariant>
#include <functional>

class Job;

// Compare Folders: what differs between two folders (local, sftp:// or inside archives), and the copy jobs that
// make them the same. The panel is ComparePanel; the file lists show the result in their Compare column. Each function is described at its definition in
// FolderCompare.cpp.
namespace FolderCompare {

enum class State {
    Same,        // same size, times within 2 s (Job::isNewer)
    LeftOnly,    // only on the left (a folder: with everything in it)
    RightOnly,
    LeftNewer,
    RightNewer,
    Differ,      // same time, other size
    Kinds,       // a file on one side, a folder on the other
    Content      // same size and time, other content (only when contents are compared)
};
enum class Action { None, ToRight, ToLeft };
enum class Direction { Both, ToRight, ToLeft };

struct Side {
    bool exists = false;
    bool isDir = false;
    qint64 size = 0;
    QDateTime modified;
};

struct Row {
    QString rel;   // below both folders, "/" separated
    Side left, right;
    State state = State::Same;
    Action action = Action::None;
};

struct Result {
    QList<Row> rows;      // sorted by rel; folders on both sides get no row of their own
    QString error;        // a folder could not be read at all
    int unreadable = 0;   // folders below that could not be read
    bool cancelled = false;
};

QList<Row> match(const QList<FolderWalk::Item>& left, const QList<FolderWalk::Item>& right, bool caseless);
Result compare(const QString& left, const QString& right, bool deep, const std::function<bool()>& cancelled = {},
               bool contents = false);
bool canCompareContents(const QString& left, const QString& right);
Action defaultAction(State state, Direction direction);
bool allows(const Row& row, Action action, bool leftWritable, bool rightWritable);
bool writable(const QString& folder);
QString stateText(State state);
QString sizeText(const Side& side);
QString timeText(const Side& side);
QString pathIn(const QString& folder, const QString& rel);
QList<Job*> jobs(const QList<Row>& rows, const QString& left, const QString& right);

// ---- the comparisons on show: the Compare column of the file lists reads them, and which items they list
enum Show {               // which items of a comparison the file lists show (ComparePanel's buttons)
    ShowSame = 1,         // the same on both sides
    ShowDifferent = 2,    // differ, with the name on both sides (also when copied), or on one side and not copied
    ShowToRight = 4,      // Synchronize copies them to the right
    ShowToLeft = 8,       // ... to the left
    ShowAll = 15
};
void publish(const QObject* owner, const QString& left, const QString& right, const QList<Row>& rows, bool deep, int show);
void withdraw(const QObject* owner);
bool active();
bool covers(const QString& folder, bool* deep = nullptr);
bool passes(const QString& path);
int rowIndex(const QObject* owner, const QString& path, int* side = nullptr);
QVariant cellData(const QString& path, int column, int role);
void requestAction(const QStringList& paths, const QString& clicked);
QString counterpart(const QString& path);
void reportScroll(const QObject* source, const QStringList& paths, const QList<int>& tops);
void reportExpanded(const QObject* source, const QString& folder, bool open);
int rankOf(const QString& path);

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void changed();   // a comparison was shown, changed or closed
    // the box of `clicked` in the Copy column was clicked; `paths`: the items it is for (the selection)
    void actionRequested(const QObject* owner, const QStringList& paths, const QString& clicked);
    // the file list `source` scrolled: `paths` are its rows on show from the top, `tops` where they are (pixels)
    void scrolled(const QObject* source, const QStringList& paths, const QList<int>& tops);
    // the file list `source` opened (`open`) or closed `folder` in its tree
    void expanded(const QObject* source, const QString& folder, bool open);
};
Notifier* notifier();

} // namespace FolderCompare
