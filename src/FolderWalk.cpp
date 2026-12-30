// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FolderWalk.h"
#include "Archive.h"
#include "Sftp.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <filesystem>

namespace fs = std::filesystem;

namespace FolderWalk {

namespace {

/// True for a real symbolic link or junction. QFileInfo::isSymLink() is also true for Windows shortcut files
/// (.lnk), which are files like any other here.
bool isLink(const QString& p)
{
    std::error_code ec;
#ifdef Q_OS_WIN
    const fs::path fp(p.toStdWString());
#else
    const fs::path fp(p.toStdString());
#endif
    return fs::is_symlink(fp, ec);
}

/// "sub/x" for `dir` "C:/a/sub" below `root` "C:/a" and the name "x"; just the name directly in the root.
QString relOf(const QString& relDir, const QString& name)
{
    return relDir.isEmpty() ? name : relDir + '/' + name;
}

/// The walk of a local folder. An own walk instead of QDirIterator::Subdirectories: links to folders must
/// not be followed (loops, double counting), and folders that cannot be read are counted.
Outcome walkLocal(const QString& path, const std::function<void(const Item&)>& visit,
                  const std::function<bool()>& cancelled, bool deep)
{
    Outcome o;
    const QFileInfo root(path);
    if (!root.isDir()) {
        o.error = root.exists() ? QCoreApplication::translate("FolderSize", "not a folder")
                                : QCoreApplication::translate("FolderSize", "not found");
        return o;
    }
    if (!QDir(path).isReadable()) {
        o.error = QCoreApplication::translate("FolderSize", "cannot be read");
        return o;
    }
    QList<QPair<QString, QString>> todo{{path, QString()}};   // (folder, its path below the root)
    const QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
    while (!todo.isEmpty()) {
        if (cancelled && cancelled()) { o.cancelled = true; return o; }
        const auto [dir, relDir] = todo.takeLast();
        if (dir != path && !QDir(dir).isReadable()) { ++o.unreadable; continue; }
        QDirIterator it(dir, filters);
        int n = 0;
        while (it.hasNext()) {
            it.next();
            if ((++n & 1023) == 0 && cancelled && cancelled()) { o.cancelled = true; return o; }
            const QFileInfo fi = it.fileInfo();
            Item i;
            i.rel = relOf(relDir, fi.fileName());
            i.modified = fi.lastModified();
            if (fi.isSymLink() && isLink(fi.filePath())) {
                i.isLink = true;
            } else if (fi.isDir()) {
                i.isDir = true;
                if (deep) todo.append({fi.filePath(), i.rel});
            } else {
                i.size = fi.size();
            }
            visit(i);
        }
    }
    return o;
}

/// The walk of a folder inside an archive (`inner` "" = the whole archive): one listing of the archive.
Outcome walkArchive(const QString& archive, const QString& inner, const std::function<void(const Item&)>& visit, bool deep)
{
    Outcome o;
    QList<Archive::Item> items;
    QString err;
    if (!Archive::items(archive, inner, &items, &err)) { o.error = err; return o; }
    QString self = inner;
    while (self.endsWith('/')) self.chop(1);
    while (self.startsWith('/')) self.remove(0, 1);
    for (const Archive::Item& a : std::as_const(items)) {
        if (a.path == self) continue;   // the folder itself
        Item i;
        i.rel = self.isEmpty() ? a.path : a.path.mid(self.size() + 1);
        if (!deep && i.rel.contains('/')) continue;
        i.isDir = a.isDir;
        i.size = a.isDir ? 0 : a.size;
        i.modified = a.modified;
        visit(i);
    }
    return o;
}

/// The walk of a folder on an sftp server, over the shared connection to it.
Outcome walkRemote(const QString& url, const std::function<void(const Item&)>& visit,
                   const std::function<bool()>& cancelled, bool deep)
{
    Outcome o;
    QString err;
    const Remote::Location loc = Remote::Location::parse(url);
    auto c = Remote::Connection::shared(loc, &err);
    if (!c) { o.error = err.isEmpty() ? QCoreApplication::translate("FolderSize", "no connection") : err; return o; }
    QList<QPair<QString, QString>> todo{{loc.path, QString()}};
    bool first = true;
    while (!todo.isEmpty()) {
        if (cancelled && cancelled()) { o.cancelled = true; return o; }
        const auto [dir, relDir] = todo.takeLast();
        QList<Remote::Entry> list;
        QString e;
        if (!c->list(dir, &list, &e, cancelled)) {
            if (cancelled && cancelled()) { o.cancelled = true; return o; }
            if (first) { o.error = e.isEmpty() ? QCoreApplication::translate("FolderSize", "cannot be read") : e; return o; }
            ++o.unreadable;
            continue;
        }
        first = false;
        for (const Remote::Entry& en : std::as_const(list)) {
            if (en.name == QLatin1String(".") || en.name == QLatin1String("..")) continue;
            Item i;
            i.rel = relOf(relDir, en.name);
            i.modified = en.modified;
            if (en.isLink) {
                i.isLink = true;   // not followed
            } else if (en.isDir) {
                i.isDir = true;
                if (deep) todo.append({Remote::join(dir, en.name), i.rel});
            } else {
                i.size = en.size;
            }
            visit(i);
        }
    }
    return o;
}

} // namespace

/// Calls `visit` for everything inside the folder `path` (not for the folder itself): a local folder, an
/// `sftp://` folder or a folder inside an archive (or the archive itself). Folders come before what is in them;
/// links are reported (isLink) and not followed. `cancelled` is asked now and then; `deep` false: only the
/// items directly in the folder. Blocking: call it from a worker thread. Used by FolderSize::compute and
/// FolderCompare::compare.
/// Example: walk("D:/Photos", [&](const Item& i) { if (!i.isDir) bytes += i.size; });
Outcome walk(const QString& path, const std::function<void(const Item&)>& visit,
             const std::function<bool()>& cancelled, bool deep)
{
    QString arc, inner;
    if (Archive::split(path, &arc, &inner)) return walkArchive(arc, inner, visit, deep);
    if (Remote::isRemote(path)) return walkRemote(path, visit, cancelled, deep);
    return walkLocal(path, visit, cancelled, deep);
}

} // namespace FolderWalk
