// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "Job.h"
#include <QList>
#include <QObject>

// Runs jobs one at a time on the global thread pool. Conflicts are put to the
// user via a dialog shown on the GUI thread while the worker waits.
class JobQueue : public QObject
{
    Q_OBJECT
public:
    static JobQueue& instance();
    void enqueue(Job* job);               // takes ownership
    QList<Job*> jobs() const { return m_jobs; }
    bool hasActiveJobs() const;
    void cancelAll();
    // how many jobs a job panel lists at most (Preferences > Windows > Jobs and Log); finished ones go first
    void setMaxShown(int n);
    int maxShown() const { return m_maxShown; }

signals:
    void jobAdded(Job* job);
    void displayChanged();

private:
    JobQueue() = default;   // use instance()
    void startNext();
    Job::Conflict askFromWorker(const QString& src, const QString& dst);
    Job::Conflict conflictDialog(const QString& src, const QString& dst);

    QList<Job*> m_jobs;
    Job* m_running = nullptr;
    int m_maxShown = 20;
};
