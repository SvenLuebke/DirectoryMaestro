// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QCoreApplication>
#include <QPointer>
#include <QThreadPool>
#include <utility>

// Runs `work` on a worker thread and hands its result to `done` on the GUI thread, unless
// `receiver` has been deleted by then. Deliberately not QtConcurrent/QFuture: their result
// access depends on Qt-internal exported symbols that differ between Qt 6 versions and
// caused link errors with some MSVC builds. This needs only QThreadPool and invokeMethod.
namespace Async {

template <typename Work, typename Done>
void run(QObject* receiver, Work work, Done done)
{
    QPointer<QObject> guard(receiver);
    QThreadPool::globalInstance()->start([guard, work = std::move(work), done = std::move(done)]() mutable {
        auto result = work();
        // qApp lives on the GUI thread for the whole run, so the call always arrives there;
        // the guard is checked on that thread, where the receiver is deleted.
        QMetaObject::invokeMethod(qApp, [guard, done = std::move(done), result = std::move(result)]() mutable {
            if (guard) done(std::move(result));
        }, Qt::QueuedConnection);
    });
}

} // namespace Async
