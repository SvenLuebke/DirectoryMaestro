// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FolderSize.h"
#include "Archive.h"
#include "FolderWalk.h"
#include "Platform.h"
#include "Sftp.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QMutex>
#include <QPointer>
#include <QSet>
#include <QThreadPool>
#include <atomic>
#include <memory>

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

/// The size of everything inside `path` (local, `sftp://` or inside an archive), counted by FolderWalk::walk:
/// links count as files with 0 bytes. Blocking; `cancelled` is asked while walking.
Result compute(const QString& path, const std::function<bool()>& cancelled)
{
    Result r;
    const FolderWalk::Outcome o = FolderWalk::walk(path, [&r](const FolderWalk::Item& i) {
        if (i.isDir) ++r.dirs;
        else { ++r.files; r.bytes += i.size; }
    }, cancelled);
    r.unreadable = o.unreadable;
    r.cancelled = o.cancelled;
    r.error = o.error;
    return r;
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
