// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Undo.h"
#include "Archive.h"
#include "FileLog.h"
#include "Job.h"
#include "JobQueue.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QObject>
#include <atomic>

namespace Undo {
namespace {
QMutex g_mutex;
QList<Step>& steps()
{
    static QList<Step> s;
    return s;
}
int g_max = 30;
QString name(const QString& p) { return QFileInfo(p).fileName(); }

bool exists(const QString& p) { return QFileInfo::exists(p) || QFileInfo(p).isSymLink(); }

// Takes one step back; adds what could not be done to problems. Returns the number of items done.
int undoOne(const Step& s, QStringList& problems)
{
    int done = 0;
    auto restoreTrashed = [&](const QList<QPair<QString, QString>>& list) {
        for (const auto& t : list) {
            QString err;
            if (restoreFromTrash(t.first, t.second, &err)) {
                ++done;
                FileLog::add(QStringLiteral("undo"), t.second, t.first, QStringLiteral("ok"));
            } else problems << name(t.first);
        }
    };
    switch (s.kind) {
    case Rename:
    case Move: {
        QList<QPair<QString, QString>> laterTrash;   // overwritten targets: back once the moved item left
        for (auto it = s.items.crbegin(); it != s.items.crend(); ++it) {
            const QString before = it->first, after = it->second;
            if (!exists(after)) { problems << name(after); continue; }
            if (exists(before)) { problems << name(before); continue; }
            QDir().mkpath(QFileInfo(before).absolutePath());
            if (QDir().rename(after, before)) {
                ++done;
                FileLog::add(QStringLiteral("undo"), after, before, QStringLiteral("ok"));
            } else if (s.kind == Move && name(after) == name(before)) {   // another drive: as a job
                auto* job = new Job(Job::Move, {after}, QFileInfo(before).absolutePath());
                QList<QPair<QString, QString>> mine;
                for (const auto& t : s.trashed) if (t.first == after) mine << t;
                if (!mine.isEmpty())
                    QObject::connect(job, &Job::finished, qApp, [mine] {
                        for (const auto& t : mine) restoreFromTrash(t.first, t.second);
                    }, Qt::QueuedConnection);
                JobQueue::instance().enqueue(job);
                ++done;
                continue;
            } else { problems << name(after); continue; }
            for (const auto& t : s.trashed) if (t.first == after) laterTrash << t;
        }
        restoreTrashed(laterTrash);
        break;
    }
    case NewFolder:
        for (const auto& it : s.items) {
            if (QDir(it.second).isEmpty() && QDir().rmdir(it.second)) {
                ++done;
                FileLog::add(QStringLiteral("undo"), it.second, QString(), QStringLiteral("ok"));
            } else problems << name(it.second);   // not empty any more: kept
        }
        break;
    case Copy: {
        QStringList copies;
        QList<QPair<QString, QString>> overwritten;
        for (const auto& it : s.items) {
            if (!exists(it.second)) { problems << name(it.second); continue; }
            bool wasThere = false;
            for (const auto& t : s.trashed) if (t.first == it.second) { overwritten << t; wasThere = true; }
            if (wasThere) {   // at once: the old file takes its place again
                if (QFile::moveToTrash(it.second)) ++done; else problems << name(it.second);
            } else {
                copies << it.second;
            }
        }
        restoreTrashed(overwritten);
        if (!copies.isEmpty()) {
            JobQueue::instance().enqueue(new Job(Job::Delete, copies, {}, /*toTrash=*/true));
            done += int(copies.size());
        }
        break;
    }
    case Delete:
        restoreTrashed(s.items);
        break;
    }
    return done;
}

QString result(int done, const QStringList& problems)
{
    return problems.isEmpty() ? QObject::tr("Undone: %n item(s)", nullptr, done)
                              : QObject::tr("Undone: %n item(s); not possible for %1", nullptr, done).arg(problems.join(QStringLiteral(", ")));
}
}

Step make(Kind kind, const QList<QPair<QString, QString>>& items)
{
    Step s;
    s.kind = kind;
    s.items = items;
    return s;
}

Step stepFor(const Job* job)
{
    Step s;
    if (job->type() == Job::Delete) {
        s.kind = Delete;
        for (const auto& it : job->trashedItems())
            if (!it.second.isEmpty()) s.items << it;   // permanent deletes have no trash path
    } else {
        s.kind = job->type() == Job::Move ? Move : Copy;
        for (const auto& it : job->doneItems())
            if (!Vfs::isVirtual(it.first) && !Vfs::isVirtual(it.second)) s.items << it;
        s.trashed = job->overwrittenToTrash();
    }
    return s;
}

void push(Step s)
{
    QMutexLocker l(&g_mutex);
    if (g_max <= 0 || (s.items.isEmpty() && s.trashed.isEmpty())) return;
    if (!s.when.isValid()) s.when = QDateTime::currentDateTime();
    steps().append(s);
    while (steps().size() > g_max) steps().removeFirst();
}

bool canUndo()
{
    QMutexLocker l(&g_mutex);
    return !steps().isEmpty();
}

void clear()
{
    QMutexLocker l(&g_mutex);
    steps().clear();
}

QList<Step> history()
{
    QMutexLocker l(&g_mutex);
    return steps();
}

void setMaxSteps(int n)
{
    QMutexLocker l(&g_mutex);
    g_max = qBound(0, n, 1000);
    while (steps().size() > g_max) steps().removeFirst();
}

int maxSteps()
{
    QMutexLocker l(&g_mutex);
    return g_max;
}

void setTrashOverwritten(bool on) { Job::setTrashOverwritten(on); }
bool trashOverwritten() { return Job::trashOverwritten(); }

QString describe(const Step& s)
{
    const int n = int(s.items.size());
    const QString what = n == 1 ? QStringLiteral("\"%1\"").arg(name(s.kind == Delete ? s.items.first().first : s.items.first().second))
                                : QObject::tr("%n item(s)", nullptr, n);
    QString out;
    switch (s.kind) {
    case Rename:    out = QObject::tr("Undo rename of %1").arg(what); break;
    case NewFolder: out = QObject::tr("Undo new folder %1").arg(what); break;
    case Copy:      out = QObject::tr("Undo copy of %1 (the copies go to the trash)").arg(what); break;
    case Move:      out = QObject::tr("Undo move of %1").arg(what); break;
    case Delete:    out = QObject::tr("Undo delete of %1 (back from the trash)").arg(what); break;
    }
    if (!s.trashed.isEmpty())
        out += QStringLiteral(" ") + QObject::tr("+ %n overwritten file(s) back from the trash", nullptr, int(s.trashed.size()));
    return out;
}

QString describe()
{
    QMutexLocker l(&g_mutex);
    return steps().isEmpty() ? QString() : describe(steps().last());
}

bool undoLast(QString* message) { return undoSteps(1, message); }

bool undoSteps(int count, QString* message)
{
    int done = 0;
    QStringList problems;
    bool any = false;
    for (int i = 0; i < count; ++i) {
        Step s;
        {
            QMutexLocker l(&g_mutex);
            if (steps().isEmpty()) break;
            s = steps().takeLast();
        }
        any = true;
        done += undoOne(s, problems);
    }
    if (!any) { if (message) *message = QObject::tr("Nothing to undo"); return false; }
    if (message) *message = result(done, problems);
    return done > 0;
}

bool restoreFromTrash(const QString& original, const QString& inTrash, QString* error)
{
    if (inTrash.isEmpty() || !exists(inTrash)) {
        if (error) *error = QObject::tr("no longer in the trash");
        return false;
    }
    if (exists(original)) {
        if (error) *error = QObject::tr("something else is there now");
        return false;
    }
    QDir().mkpath(QFileInfo(original).absolutePath());
    if (!QDir().rename(inTrash, original)) {
        if (error) *error = QObject::tr("could not be moved back");
        return false;
    }
    // the trash's own note about the item
    const QFileInfo t(inTrash);
#ifdef Q_OS_WIN
    // $Recycle.Bin\<SID>\$Rxxxxxx.ext holds the item, $Ixxxxxx.ext what it was
    if (t.fileName().startsWith(QLatin1String("$R")))
        QFile::remove(t.absoluteDir().filePath(QStringLiteral("$I") + t.fileName().mid(2)));
#else
    // freedesktop trash: <trash>/files/<name> and <trash>/info/<name>.trashinfo
    QDir trash = t.absoluteDir();
    if (trash.dirName() == QLatin1String("files") && trash.cdUp())
        QFile::remove(trash.filePath(QStringLiteral("info/") + t.fileName() + QStringLiteral(".trashinfo")));
#endif
    return true;
}
} // namespace Undo
