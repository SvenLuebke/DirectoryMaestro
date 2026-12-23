// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "Sftp.h"

#include <QObject>
#include <QString>
#include <QStringList>

// Find results as a place a folder tab can show: "find:<n>". Each search (and each refinement)
// makes a new set, so Back in the tab returns to the previous results. A finished set is also kept in a file
// (the paths found, not the files): the newest ones (setKept) come back after a restart. Thread-safe: the
// results tab re-reads its entries on a worker thread.
// Each function is described at its definition in FindResults.cpp.
namespace FindResults {

bool isResults(const QString& path);                     // "find:<n>"
QString create(const QString& title, const QString& root); // a new, empty set; its address
bool exists(const QString& url);
QString title(const QString& url);                       // what was searched ("*.txt in D:\Projects")
QString root(const QString& url);                        // the folder searched (Up goes there)
QList<Remote::Entry> entries(const QString& url);
QStringList paths(const QString& url);
void append(const QString& url, const QList<Remote::Entry>& more);
void replace(const QString& url, const QList<Remote::Entry>& all);
void setFinished(const QString& url, bool finished);
bool isFinished(const QString& url);
QString folder();                                        // where the kept sets are
void setKept(int count);
int kept();
void unloadAll();                                        // as after a restart (tests)
// One result row: the file read now (empty name: it is gone); note = the matching line
Remote::Entry entryFor(const QString& path, const QString& note = {});
QString notAFolderMessage();   // for commands that need the folder shown
// An item was renamed: every result set that holds it (or something inside it) follows
void renamed(const QString& from, const QString& to);

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void appended(const QString& url);   // more entries arrived (a running search)
    void finished(const QString& url);   // the search is over (or was stopped)
    void changed(const QString& url);    // entries were changed in place (renamed)
};
Notifier* notifier();

} // namespace FindResults
