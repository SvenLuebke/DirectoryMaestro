// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
// The file action log: what copy / move / delete / rename / new folder did, one entry per item that was
// asked for (a copied folder is one entry). Kept in memory and in <app data>/file_actions.log (tab
// separated, the newest at the end), at most maxEntries() of them. Thread-safe: jobs add from workers.
#include <QDateTime>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>

namespace FileLog {

struct Entry {
    QDateTime time;
    QString action;   // "copy", "move", "delete", "trash", "rename", "newFolder", "pasteAsFile"
    QString source;
    QString dest;     // "" for delete
    QString result;   // "ok", "partial", "failed", "skipped", "cancelled"
    QString message;  // the first error, if any
};

void add(const QString& action, const QString& source, const QString& dest,
         const QString& result, const QString& message = {});
QList<Entry> entries();                 // oldest first
void clear();
void setMaxEntries(int n);              // 10..100000; older entries go
int maxEntries();
QString logFile();                      // where it is kept ("" = not kept on disk, e.g. not loaded yet)
void setLogFile(const QString& path);   // "" = memory only; loads what is there
QString actionText(const QString& action);
QString resultText(const Entry& e);

// Tells the GUI that entries came (always on the GUI thread)
class Notifier : public QObject
{
    Q_OBJECT
public:
    static Notifier* instance();
signals:
    void changed();
};

}   // namespace FileLog
