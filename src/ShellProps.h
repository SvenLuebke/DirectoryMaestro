// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>

// Windows property columns: the shell's property catalogue (System.Music.Artist, System.Image.Dimensions,
// System.Photo.FNumber, ... – what Explorer offers as columns), read with the property
// handlers that Windows and installed programs register for each file type.
//
// Reading can be slow (big videos, network drives, virus scanners, cloud files that are not on the
// disk), so it never happens on the GUI thread: value() answers from a cache and, when the value is
// missing, queues the file for two worker threads (the newest request first). When values arrive,
// changed() names the files; the views repaint those rows. The cache knows each file's modification time.
// Options (Preferences > Columns): off altogether, network drives, online-only cloud files.
// Outside Windows the catalogue is empty: no such columns.
namespace ShellProps {

struct Prop {
    QString id;          // "prop:System.Music.Artist" (what the configuration stores)
    QString canonical;   // "System.Music.Artist"
    QString title;       // "Contributing artists" (the system's language)
    QString group;       // "Music", "Photo", "Image", ... ("Other" for System.X)
    int width = 100;     // px
    bool right = false;  // numbers
};
const QList<Prop>& catalogue();   // built once, sorted by group and title
int indexOf(const QString& id);   // in catalogue(), -1 if unknown

struct Options {
    bool enabled = true;
    bool network = false;   // also on network drives / UNC paths
    bool cloud = false;     // also for online-only files (reading may download them)
};
void setOptions(const Options& o);   // forgets the cache when they change
Options options();

// The text of property `index` for this file; empty while it is read (changed() follows), when the
// file has no such value, or when the options leave the file out. `sortKey` (if given): a number or
// date for sorting, else the text.
QString value(const QString& path, const QDateTime& modified, int index, QVariant* sortKey = nullptr);
bool pending(const QString& path);   // a read is queued or running for it
void clear();                        // forget every value (read again when asked)
int readsDone();                     // files read so far (tests)

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void changed(const QStringList& paths);   // new values for these files (a batch, at most every 100 ms)
};
Notifier* notifier();

}
