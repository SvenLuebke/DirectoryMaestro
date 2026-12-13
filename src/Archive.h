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
// Archives are read-only here: copy items out of them.
namespace Archive {

struct Library {
    QString id;               // "7zip", "unrar"
    QString name;             // "7-Zip", "UnRAR"
    bool available = false;
    QString version;          // "26.06" (7-Zip), "DLL API 9" (UnRAR)
    QString path;             // the file that was loaded
    QString error;            // why it is not available
};
QStringList libraryIds();
QString libraryName(const QString& id);
Library library(const QString& id);           // loads it on first use
bool available();                             // any library can be used
// "" = search the usual places. Changing it reloads the library on the next use.
void setLibraryPath(const QString& id, const QString& path);
QString libraryPathOverride(const QString& id);

// extension (lower case, no dot) -> library id. Extensions not in the map are ordinary files.
QMap<QString, QString> defaultHandlers();
void setHandlers(const QMap<QString, QString>& handlers);
QMap<QString, QString> handlers();
QString handlerFor(const QString& archivePath);   // the library that reads it ("" = not an archive here)
bool isBrowsable(const QString& filePath);

// path = archive file [+ "/" + folder inside]. False for ordinary paths (and when no library reads it).
bool split(const QString& path, QString* archive, QString* inner);
bool isInside(const QString& path);           // the archive file itself counts too

bool list(const QString& archive, const QString& innerDir, QList<Remote::Entry>* out, QString* err);

// An item and everything below it: what copying it out has to write.
struct Item {
    int index = -1;            // -1: a folder that only exists as part of other items' paths
    QString path;              // inside the archive, "/" separated, no leading "/"
    bool isDir = false;
    qint64 size = 0;
    QDateTime modified;
};
bool items(const QString& archive, const QString& inner, QList<Item>* out, QString* err);

// Writes the items (index -> target file) and reports the bytes written; progress returning
// false cancels. Returns the errors (empty = all fine).
QStringList extract(const QString& archive, const QHash<int, QString>& targets,
                    const std::function<bool(qint64 bytes)>& progress);

void forget(const QString& archive);   // the archive changed on disk: read it again next time
void forgetPasswords();               // archive passwords are kept in memory until Directory Maestro quits
QString readOnlyMessage();             // "Archives are read-only ..."

} // namespace Archive

// Path helpers for every kind of path: local, inside an archive, sftp://
namespace Vfs {
bool isVirtual(const QString& path);          // shown through RemoteModel (sftp:// or inside an archive)
QString parentOf(const QString& path);
QString fileName(const QString& path);
QString join(const QString& dir, const QString& name);
// find results (FindResults) tell how they are named and where Up goes
void setResultsHooks(QString (*name)(const QString&), QString (*root)(const QString&));
}
