// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "AdminMode.h"
#include "JobQueue.h"
#include "Platform.h"
#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QSet>
#include <QTimer>
#include <algorithm>
#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

namespace AdminMode {
namespace {
qint64 s_deadline = 0;   // ms since epoch, 0 = not active
bool s_quit = true;
bool s_ending = false;
QTimer* s_timer = nullptr;

void finish()
{
    if (JobQueue::instance().hasActiveJobs()) return;   // jobs first: the next tick looks again
    s_timer->stop();
    s_deadline = 0;
    s_ending = false;
    emit notifier().ended();
    if (s_quit) {
        qApp->setProperty("maestroNoStateSave", true);   // the normal Directory Maestro's window state stays as it is
        QTimer::singleShot(0, qApp, [] { qApp->closeAllWindows(); qApp->quit(); });
    }
}
}

Notifier& notifier()
{
    static Notifier* n = new Notifier;
    return *n;
}

QList<int> parseDurations(const QString& text)
{
    QSet<int> seen;
    for (const QString& part : text.split(QLatin1Char(','))) {
        bool ok = false;
        const int m = part.trimmed().toInt(&ok);
        if (ok && m >= 1 && m <= 1440) seen.insert(m);
    }
    QList<int> out(seen.begin(), seen.end());
    std::sort(out.begin(), out.end());
    return out;
}

QString formatDurations(const QList<int>& minutes)
{
    QStringList p;
    for (int m : minutes) p << QString::number(m);
    return p.join(QStringLiteral(", "));
}

QString durationText(int minutes)
{
    if (minutes == 1) return QCoreApplication::translate("AdminMode", "1 minute");
    if (minutes < 60) return QCoreApplication::translate("AdminMode", "%1 minutes").arg(minutes);
    if (minutes == 60) return QCoreApplication::translate("AdminMode", "1 hour");
    if (minutes % 60 == 0) return QCoreApplication::translate("AdminMode", "%1 hours").arg(minutes / 60);
    return QCoreApplication::translate("AdminMode", "%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
}

bool available()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

bool launch(int minutes, const QString& folder, QString* error)
{
#ifdef Q_OS_WIN
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QString params = QStringLiteral("--admin-minutes %1").arg(minutes);
    if (!folder.isEmpty()) params += QStringLiteral(" \"%1\"").arg(QDir::toNativeSeparators(folder));
    const std::wstring wexe = exe.toStdWString(), wparams = params.toStdWString();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOASYNC;
    sei.lpVerb = L"runas";
    sei.lpFile = wexe.c_str();
    sei.lpParameters = wparams.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&sei)) return true;
    const DWORD e = GetLastError();
    if (error) *error = e == ERROR_CANCELLED ? QString() : QString::fromStdWString(std::to_wstring(e));
    return false;
#else
    Q_UNUSED(minutes);
    Q_UNUSED(folder);
    if (error) *error = QCoreApplication::translate("AdminMode", "Administrator mode is only available on Windows. "
                                                    "On Linux, start a file manager with sudo or pkexec if you must.");
    return false;
#endif
}

void begin(qint64 msecs)
{
    s_deadline = QDateTime::currentMSecsSinceEpoch() + qMax<qint64>(1, msecs);
    s_ending = false;
    if (!s_timer) {
        s_timer = new QTimer(&notifier());
        QObject::connect(s_timer, &QTimer::timeout, &notifier(), [] {
            if (s_ending || msecsLeft() <= 0) { s_ending = true; finish(); return; }
            emit notifier().tick();
        });
    }
    s_timer->setInterval(msecs < 5000 ? 100 : 1000);
    s_timer->start();
    emit notifier().tick();
}

bool active() { return s_deadline > 0; }

qint64 msecsLeft() { return active() ? qMax<qint64>(0, s_deadline - QDateTime::currentMSecsSinceEpoch()) : 0; }

QString remainingText()
{
    const qint64 s = (msecsLeft() + 999) / 1000;
    if (s >= 3600) return QStringLiteral("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void endNow()
{
    if (!active()) return;
    s_ending = true;
    finish();
}

void setQuitOnEnd(bool quit) { s_quit = quit; }
}
