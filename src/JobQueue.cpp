// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "JobQueue.h"
#include "FolderSize.h"
#include "InternalCommands.h"
#include "Archive.h"
#include "ConflictDialog.h"

#include <QApplication>
#include <QFileInfo>
#include "Sftp.h"
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QThreadPool>

JobQueue& JobQueue::instance()
{
    static JobQueue* q = new JobQueue;   // never destroyed: pool workers may still run during static destruction
    return *q;
}

bool JobQueue::hasActiveJobs() const
{
    for (const Job* j : m_jobs)
        if (!j->isFinished()) return true;
    return false;
}

void JobQueue::cancelAll()
{
    for (Job* j : std::as_const(m_jobs))
        if (!j->isFinished()) j->cancel();
}

void JobQueue::setMaxShown(int n)
{
    n = qBound(1, n, 1000);
    if (n == m_maxShown) return;
    m_maxShown = n;
    emit displayChanged();
}

void JobQueue::enqueue(Job* job)
{
    job->setParent(this);
    m_jobs << job;
    // `finished` is emitted on the worker thread; the connection is queued onto the GUI thread.
    connect(job, &Job::finished, this, [this, job] {
        m_running = nullptr;
        // calculated sizes of the folders this job changed are no longer right
        QSet<QString> parents;   // 4000 files of one folder: that folder once
        for (const QString& s : job->sources()) {
            FolderSize::forgetBelow(s);
            parents.insert(Vfs::parentOf(s));
        }
        for (const QString& p : std::as_const(parents)) FolderSize::forgetContaining(p);
        if (!job->destination().isEmpty()) FolderSize::forgetContaining(job->destination());
        // Edit > Undo: local copies, moves and deletes to the trash can be taken back
        Undo::push(Undo::stepFor(job));
        startNext();
    });
    emit jobAdded(job);
    startNext();
}

void JobQueue::startNext()
{
    if (m_running) return;
    for (Job* j : std::as_const(m_jobs)) {
        if (j->state() != Job::Queued) continue;
        m_running = j;
        QThreadPool::globalInstance()->start([this, j] {
            j->run([this](const QString& s, const QString& d) { return askFromWorker(s, d); });
        });
        return;
    }
}

Job::Conflict JobQueue::askFromWorker(const QString& src, const QString& dst)
{
    Job::Conflict result = Job::Abort;
    QMetaObject::invokeMethod(this, [&] { result = conflictDialog(src, dst); }, Qt::BlockingQueuedConnection);
    return result;
}

Job::Conflict JobQueue::conflictDialog(const QString& src, const QString& dst)
{
    ConflictDialog dlg(src, dst, QApplication::activeWindow());
    dlg.exec();
    return dlg.answer();   // closed with Esc / the window's X: the job stops, as with Cancel Job
}
