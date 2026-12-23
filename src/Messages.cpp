// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Messages.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QMutex>
#include <QThread>
#include <cstdio>

namespace Messages {

namespace {
QMutex g_mutex;
QList<Line> g_lines;

// Emits on the GUI thread, whichever thread the message came from.
template <typename Fn>
void onGuiThread(Fn fn)
{
    Notifier* n = Notifier::instance();
    if (QThread::currentThread() == n->thread()) fn(n);
    else QMetaObject::invokeMethod(n, [n, fn] { fn(n); }, Qt::QueuedConnection);
}
}   // namespace

Notifier* Notifier::instance()
{
    static Notifier* n = [] {
        auto* x = new Notifier;
        if (QCoreApplication::instance()) x->moveToThread(QCoreApplication::instance()->thread());
        return x;
    }();
    return n;
}

void add(const QString& text, Level level)
{
    const QString t = text.trimmed();
    if (t.isEmpty()) return;
    const Line line{QDateTime::currentDateTime(), level, t};
    std::fprintf(stderr, "Directory Maestro: %s\n", qPrintable(format(line)));
    {
        QMutexLocker l(&g_mutex);
        g_lines.append(line);
        if (g_lines.size() > kMaxLines) g_lines.remove(0, g_lines.size() - kMaxLines);
    }
    onGuiThread([line](Notifier* n) { emit n->added(line); });
}

void report(const QString& text, Level level)
{
    add(text, level);
    onGuiThread([](Notifier* n) { emit n->reportRequested(); });
}

QList<Line> lines()
{
    QMutexLocker l(&g_mutex);
    return g_lines;
}

void clear()
{
    {
        QMutexLocker l(&g_mutex);
        g_lines.clear();
    }
    onGuiThread([](Notifier* n) { emit n->cleared(); });
}

QString format(const Line& l)
{
    QString kind;
    if (l.level == Level::Warning) kind = QCoreApplication::translate("Messages", "Warning: ");
    else if (l.level == Level::Error) kind = QCoreApplication::translate("Messages", "Error: ");
    return l.time.toString(QStringLiteral("HH:mm:ss")) + QStringLiteral("  ") + kind + l.text;
}

}   // namespace Messages
