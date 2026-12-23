// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
// Files on the system clipboard (Edit > Copy / Cut / Paste, Ctrl+C / Ctrl+X / Ctrl+V), in the formats
// other file managers use: file URLs plus "Preferred DropEffect" (Windows Explorer),
// x-special/gnome-copied-files (GNOME, Xfce, ...) and application/x-kde-cutselection (KDE), so files can
// go from Directory Maestro to Explorer and back. Items inside an archive are unpacked only when another program
// pastes them (ArchiveMimeData); they are never "cut".
#include <QObject>
#include <QStringList>

class QMimeData;

namespace FileClipboard {

QMimeData* makeMime(const QStringList& paths, bool cut);   // paths: local, sftp:// or inside an archive
void put(const QStringList& paths, bool cut);              // onto the system clipboard

struct Content {
    QStringList paths;   // as Directory Maestro uses them (local paths, sftp:// URLs, paths inside archives)
    bool cut = false;
};
Content read(const QMimeData* mime);
Content current();                                         // what the system clipboard holds now

// Items that are cut right now (by Directory Maestro or another file manager): the file displays show them
// faded until they are pasted or the clipboard gets something else.
bool isCut(const QString& path);
QStringList cutPaths();
class Notifier : public QObject
{
    Q_OBJECT
public:
    static Notifier* instance();
signals:
    void cutChanged();
};

}   // namespace FileClipboard
