// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FileLog.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMetaObject>
#include <QTextStream>
#include <QThread>
#include <atomic>

namespace FileLog {

namespace {
QMutex g_mutex;
QList<Entry> g_entries;
int g_max = 1000;
QString g_file;
int g_appended = 0;   // lines written since the file was last trimmed

QString esc(QString s) { return s.replace('\\', "\\\\").replace('\t', "\\t").replace('\n', "\\n"); }
QString unesc(const QString& s)
{
    QString out;
    out.reserve(s.size());
    for (int i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const QChar c = s[++i];
            out += c == 't' ? QChar('\t') : c == 'n' ? QChar('\n') : c;
        } else {
            out += s[i];
        }
    }
    return out;
}

QString line(const Entry& e)
{
    return QStringList{e.time.toString(Qt::ISODateWithMs), e.action, esc(e.source), esc(e.dest), e.result, esc(e.message)}
        .join('\t');
}

void trimLocked()
{
    if (g_entries.size() > g_max) g_entries.erase(g_entries.begin(), g_entries.begin() + (g_entries.size() - g_max));
}

void rewriteLocked()   // the file holds just what is in memory
{
    g_appended = 0;
    if (g_file.isEmpty()) return;
    QDir().mkpath(QFileInfo(g_file).absolutePath());
    QFile f(g_file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) return;
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    for (const Entry& e : std::as_const(g_entries)) out << line(e) << '\n';
}

std::atomic<bool> g_notifyPending{false};

/// Tells the GUI thread (Notifier::changed) that the entries changed. While one notice is still waiting, more
/// changes join it: a job deleting 4000 files adds 4000 entries, and Tools > Log reloaded its table for each.
void notify()
{
    if (g_notifyPending.exchange(true)) return;
    Notifier* n = Notifier::instance();
    QMetaObject::invokeMethod(n, [n] {
        g_notifyPending = false;   // first: a change made while the listeners run sends a new notice
        emit n->changed();
    }, Qt::QueuedConnection);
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

void add(const QString& action, const QString& source, const QString& dest, const QString& result, const QString& message)
{
    Entry e{QDateTime::currentDateTime(), action, source, dest, result, message};
    {
        QMutexLocker l(&g_mutex);
        g_entries << e;
        trimLocked();
        if (!g_file.isEmpty()) {
            if (++g_appended > g_max) {
                rewriteLocked();
            } else {
                QDir().mkpath(QFileInfo(g_file).absolutePath());
                QFile f(g_file);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    f.write((line(e) + '\n').toUtf8());
            }
        }
    }
    notify();
}

QList<Entry> entries()
{
    QMutexLocker l(&g_mutex);
    return g_entries;
}

void clear()
{
    {
        QMutexLocker l(&g_mutex);
        g_entries.clear();
        rewriteLocked();
    }
    notify();
}

void setMaxEntries(int n)
{
    {
        QMutexLocker l(&g_mutex);
        n = qBound(10, n, 100000);
        if (n == g_max) return;
        g_max = n;
        const int before = int(g_entries.size());
        trimLocked();
        if (g_entries.size() != before) rewriteLocked();
    }
    notify();
}

int maxEntries()
{
    QMutexLocker l(&g_mutex);
    return g_max;
}

QString logFile()
{
    QMutexLocker l(&g_mutex);
    return g_file;
}

void setLogFile(const QString& path)
{
    {
        QMutexLocker l(&g_mutex);
        if (path == g_file) return;
        g_file = path;
        g_entries.clear();
        QFile f(path);
        if (!path.isEmpty() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!f.atEnd()) {
                const QStringList p = QString::fromUtf8(f.readLine()).chopped(1).split('\t');
                if (p.size() < 6) continue;
                const QDateTime t = QDateTime::fromString(p[0], Qt::ISODateWithMs);
                if (!t.isValid()) continue;
                g_entries << Entry{t, p[1], unesc(p[2]), unesc(p[3]), p[4], unesc(p[5])};
            }
        }
        trimLocked();
        rewriteLocked();
    }
    notify();
}

QString actionText(const QString& a)
{
    if (a == QLatin1String("copy")) return QCoreApplication::translate("FileLog", "Copy");
    if (a == QLatin1String("move")) return QCoreApplication::translate("FileLog", "Move");
    if (a == QLatin1String("delete")) return QCoreApplication::translate("FileLog", "Delete");
    if (a == QLatin1String("trash")) return QCoreApplication::translate("FileLog", "Move to Trash");
    if (a == QLatin1String("rename")) return QCoreApplication::translate("FileLog", "Rename");
    if (a == QLatin1String("newFolder")) return QCoreApplication::translate("FileLog", "New Folder");
    if (a == QLatin1String("pasteAsFile")) return QCoreApplication::translate("FileLog", "Paste as File");
    return a;
}

QString resultText(const Entry& e)
{
    QString r;
    if (e.result == QLatin1String("ok")) r = QCoreApplication::translate("FileLog", "OK");
    else if (e.result == QLatin1String("partial")) r = QCoreApplication::translate("FileLog", "Partly done");
    else if (e.result == QLatin1String("failed")) r = QCoreApplication::translate("FileLog", "Failed");
    else if (e.result == QLatin1String("skipped")) r = QCoreApplication::translate("FileLog", "Skipped");
    else if (e.result == QLatin1String("cancelled")) r = QCoreApplication::translate("FileLog", "Cancelled");
    else r = e.result;
    return e.message.isEmpty() ? r : r + QStringLiteral(": ") + e.message;
}

}   // namespace FileLog
