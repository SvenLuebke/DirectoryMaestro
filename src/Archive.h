// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "Sftp.h"   // Remote::Entry: one row of a listing

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <functional>

// Archives as folders (a virtual file system). An archive is entered like a folder:
//     /home/sven/backup.zip/photos/2024        C:/Downloads/setup.7z/bin
// The part up to the archive file is a real path, the rest is a folder inside it. .tar.gz / .tgz /
// .tar.bz2 / .tar.xz / .tar.zst show the tar's content directly.
//
// Two libraries read archives; which one reads a file depends on its extension, and that mapping is
// configurable (Preferences > Archives):
//   "7zip"  - 7z.dll / 7z.so (7-Zip 23 or newer): 7z, zip, rar, tar, gz, iso, cab, wim, ...
//   "unrar" - UnRAR64.dll / UnRAR.dll (RARLAB's UnRAR DLL) or libunrar.so: rar only
// Both are loaded at run time. When the library an extension names is not there, "unrar" falls back
// to 7-Zip (which reads RAR too); without any library, archives open in their default application.
// Archives are read-only here: copy items out of them. Programs and drags to other programs get
// copies unpacked into a temporary folder (unpack); changes to those copies stay there.
// Each function is described at its definition in Archive.cpp.
namespace Archive {

struct Library {
    QString id;               ///< "7zip", "unrar"
    QString name;             ///< "7-Zip", "UnRAR"
    bool available = false;
    QString version;          ///< "26.06" (7-Zip), "DLL API 9" (UnRAR)
    QString path;             ///< the file that was loaded
    QString error;            ///< why it is not available
};
QStringList libraryIds();
QString libraryName(const QString& id);
Library library(const QString& id);
bool available();
void setLibraryPath(const QString& id, const QString& path);
QString libraryPathOverride(const QString& id);

// extension (lower case, no dot) -> library id. Extensions not in the map are ordinary files.

QMap<QString, QString> defaultHandlers();
void setHandlers(const QMap<QString, QString>& handlers);
QMap<QString, QString> handlers();
QString handlerFor(const QString& archivePath);
bool isBrowsable(const QString& filePath);

bool split(const QString& path, QString* archive, QString* inner);
bool isInside(const QString& path);

bool list(const QString& archive, const QString& innerDir, QList<Remote::Entry>* out, QString* err);

/// An item and everything below it: what copying it out has to write.
struct Item {
    int index = -1;            ///< -1: a folder that only exists as part of other items' paths
    QString path;              ///< inside the archive, "/" separated, no leading "/"
    bool isDir = false;
    qint64 size = 0;
    QDateTime modified;
};
bool items(const QString& archive, const QString& inner, QList<Item>* out, QString* err);

QStringList extract(const QString& archive, const QHash<int, QString>& targets,
                    const std::function<bool(qint64 bytes)>& progress);

QString tempRoot();
QStringList unpack(const QStringList& paths, QString* folder, QStringList* errors);

void forget(const QString& archive);
void forgetPasswords();
QString readOnlyMessage();

} // namespace Archive

// Path helpers for every kind of path: local, inside an archive, sftp://
namespace Vfs {
bool isVirtual(const QString& path);
QString parentOf(const QString& path);
QString fileName(const QString& path);
QString join(const QString& dir, const QString& name);
QString shownPath(const QString& path);
void setResultsHooks(QString (*name)(const QString&), QString (*root)(const QString&));
}
