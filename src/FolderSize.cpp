// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FolderSize.h"
#include "Archive.h"
#include "Platform.h"
#include "Sftp.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QMutex>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <atomic>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

namespace FolderSize {

namespace {

QString key(const QString& path)
{
    if (Vfs::isVirtual(path)) {   // sftp:// URLs and archive paths: "/" separated already
        QString p = path;
        while (p.size() > 1 && p.endsWith('/') && !p.endsWith(QLatin1String("://"))) p.chop(1);
        return p;
    }
    QString p = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    p = p.toLower();   // Windows paths are not case sensitive
#endif
    return p;
}

// true for a real symbolic link or junction; QFileInfo::isSymLink() is also true for .lnk files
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

bool startsBelow(const QString& k, const QString& parentKey)
{
    if (k == parentKey) return true;
    QString prefix = parentKey;
    if (!prefix.endsWith('/')) prefix += '/';
    return k.startsWith(prefix);
}

struct State {
    QMutex mutex;
    QHash<QString, Result> results;
    QHash<QString, std::shared_ptr<std::atomic_bool>> pending;   // key -> cancel flag
    int generation = 0;                                          // clear() drops running results
};
State& state()
{
    static State s;
    return s;
}

Result computeLocal(const QString& path, const std::function<bool()>& cancelled)
{
    Result r;
    const QFileInfo root(path);
    if (!root.isDir()) {
        r.error = root.exists() ? QCoreApplication::translate("FolderSize", "not a folder")
                                : QCoreApplication::translate("FolderSize", "not found");
        return r;
    }
    if (!QDir(path).isReadable()) {
        r.error = QCoreApplication::translate("FolderSize", "cannot be read");
        return r;
    }
    // Own walk instead of QDirIterator::Subdirectories: links to folders must not be followed
    // (loops, double counting), and unreadable folders are worth counting.
    QStringList todo{path};
    const QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
    while (!todo.isEmpty()) {
        if (cancelled && cancelled()) { r.cancelled = true; return r; }
        const QString dir = todo.takeLast();
        QDir d(dir);
        if (dir != path && !d.isReadable()) { ++r.unreadable; continue; }
        QDirIterator it(dir, filters);
        int n = 0;
        while (it.hasNext()) {
            it.next();
            if ((++n & 1023) == 0 && cancelled && cancelled()) { r.cancelled = true; return r; }
            const QFileInfo fi = it.fileInfo();
            if (fi.isSymLink() && isLink(fi.filePath())) { ++r.files; continue; }
            if (fi.isDir()) {
                ++r.dirs;
                todo << fi.filePath();
            } else {
                ++r.files;
                r.bytes += fi.size();
            }
        }
    }
    return r;
}

Result computeArchive(const QString& archive, const QString& inner)
{
    Result r;
    QList<Archive::Item> items;
    QString err;
    if (!Archive::items(archive, inner, &items, &err)) { r.error = err; return r; }
    QString self = inner;
    while (self.endsWith('/')) self.chop(1);
    while (self.startsWith('/')) self.remove(0, 1);
    for (const Archive::Item& i : std::as_const(items)) {
        if (i.path == self) continue;   // the folder itself
        if (i.isDir) ++r.dirs;
        else { ++r.files; r.bytes += i.size; }
    }
    return r;
}

Result computeRemote(const QString& url, const std::function<bool()>& cancelled)
{
    Result r;
    QString err;
    const Remote::Location loc = Remote::Location::parse(url);
    auto c = Remote::Connection::shared(loc, &err);
    if (!c) { r.error = err.isEmpty() ? QCoreApplication::translate("FolderSize", "no connection") : err; return r; }
    QStringList todo{loc.path};
    bool first = true;
    while (!todo.isEmpty()) {
        if (cancelled && cancelled()) { r.cancelled = true; return r; }
        const QString dir = todo.takeLast();
        QList<Remote::Entry> list;
        QString e;
        if (!c->list(dir, &list, &e, cancelled)) {
            if (cancelled && cancelled()) { r.cancelled = true; return r; }
            if (first) { r.error = e.isEmpty() ? QCoreApplication::translate("FolderSize", "cannot be read") : e; return r; }
            ++r.unreadable;
            continue;
        }
        first = false;
        for (const Remote::Entry& en : std::as_const(list)) {
            if (en.name == QLatin1String(".") || en.name == QLatin1String("..")) continue;
            if (en.isLink) { ++r.files; continue; }   // not followed
            if (en.isDir) {
                ++r.dirs;
                todo << Remote::join(dir, en.name);
            } else {
                ++r.files;
                r.bytes += en.size;
            }
        }
    }
    return r;
}

} // namespace

Notifier* notifier()
{
    static Notifier* n = [] {
        auto* x = new Notifier(qApp);
        qRegisterMetaType<FolderSize::Result>("FolderSize::Result");
        return x;
    }();
    return n;
}

Result compute(const QString& path, const std::function<bool()>& cancelled)
{
    QString arc, inner;
    if (Archive::split(path, &arc, &inner)) return computeArchive(arc, inner);
    if (Remote::isRemote(path)) return computeRemote(path, cancelled);
    return computeLocal(path, cancelled);
}

void start(const QString& path)
{
    const QString k = key(path);
    auto flag = std::make_shared<std::atomic_bool>(false);
    int gen;
    {
        State& s = state();
        QMutexLocker lock(&s.mutex);
        if (s.pending.contains(k)) return;
        s.pending.insert(k, flag);
        gen = s.generation;
    }
    Notifier* n = notifier();
    emit n->changed(path);
    QPointer<Notifier> guard(n);
    QThreadPool::globalInstance()->start([path, k, flag, gen, guard] {
        const Result r = compute(path, [flag] { return flag->load(); });
        QMetaObject::invokeMethod(qApp, [path, k, flag, gen, guard, r] {
            State& s = state();
            {
                QMutexLocker lock(&s.mutex);
                if (s.pending.value(k) == flag) s.pending.remove(k);
                if (r.ok() && gen == s.generation) s.results.insert(k, r);
            }
            if (!guard) return;
            emit guard->changed(path);
            emit guard->finished(path, r);
        }, Qt::QueuedConnection);
    });
}

bool isPending(const QString& path)
{
    State& s = state();
    QMutexLocker lock(&s.mutex);
    return s.pending.contains(key(path));
}

void cancelAll()
{
    State& s = state();
    QMutexLocker lock(&s.mutex);
    for (auto& f : s.pending) f->store(true);
}

bool cached(const QString& path, Result* out)
{
    State& s = state();
    QMutexLocker lock(&s.mutex);
    if (s.results.isEmpty()) return false;
    const auto it = s.results.constFind(key(path));
    if (it == s.results.constEnd()) return false;
    if (out) *out = *it;
    return true;
}

void store(const QString& path, const Result& r)
{
    {
        State& s = state();
        QMutexLocker lock(&s.mutex);
        s.results.insert(key(path), r);
    }
    emit notifier()->changed(path);
}

// drops the results whose key matches; the models hear about each folder
static void forgetIf(const std::function<bool(const QString& k)>& match)
{
    QStringList gone;
    {
        State& s = state();
        QMutexLocker lock(&s.mutex);
        for (auto it = s.results.begin(); it != s.results.end();) {
            if (match(it.key())) { gone << it.key(); it = s.results.erase(it); }
            else ++it;
        }
    }
    for (const QString& k : std::as_const(gone)) emit notifier()->changed(k);
}

void forgetBelow(const QString& path)
{
    const QString k = key(path);
    forgetIf([&k](const QString& x) { return startsBelow(x, k); });
}

void forgetContaining(const QString& path)
{
    const QString k = key(path);
    forgetIf([&k](const QString& x) { return startsBelow(k, x); });
}

void clear()
{
    {
        State& s = state();
        QMutexLocker lock(&s.mutex);
        ++s.generation;
        for (auto& f : s.pending) f->store(true);
    }
    forgetIf([](const QString&) { return true; });
}

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, bytes < 1024 ? 0 : 1, QLocale::DataSizeTraditionalFormat);
}

QString summary(const QString& path, const Result& r)
{
    const QString name = Vfs::fileName(path).isEmpty() ? path : Vfs::fileName(path);
    if (r.cancelled) return QCoreApplication::translate("FolderSize", "%1: size calculation cancelled").arg(name);
    if (!r.error.isEmpty()) return QCoreApplication::translate("FolderSize", "%1: size unknown (%2)").arg(name, r.error);
    const QLocale loc;
    QString text = QCoreApplication::translate("FolderSize", "%1: %2 (%3 bytes) in %4 file(s) and %5 folder(s)")
                       .arg(name, sizeText(r.bytes), loc.toString(r.bytes), loc.toString(r.files), loc.toString(r.dirs));
    if (r.unreadable > 0)
        text += QStringLiteral(", ") + QCoreApplication::translate("FolderSize", "%n folder(s) could not be read", nullptr, r.unreadable);
    return text;
}

} // namespace FolderSize
