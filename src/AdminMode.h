// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QList>
#include <QObject>
#include <QString>

// Administrator mode for a limited time (Tools > Administrator Mode, command app.adminMode).
// Windows cannot give a running program more rights, so Directory Maestro starts a second, elevated Directory Maestro
// (the UAC prompt asks) at the folder shown, with --admin-minutes N. That window says it runs as
// administrator and how long is left, and closes itself when the time is up (after running jobs are
// done). The normal Directory Maestro stays as it was. The durations offered are a comma separated list of
// minutes (Preferences > General > Administrator Mode; default "5,15,30,60").
namespace AdminMode {

QList<int> parseDurations(const QString& text);   // "5, 15,x,60" -> 5, 15, 60 (1..1440, no doubles, sorted)
QString formatDurations(const QList<int>& minutes);
QString durationText(int minutes);                // "5 minutes", "1 hour", "1 h 30 min"

bool available();   // Windows: yes; elsewhere no elevation for a graphical program
// Starts the elevated Directory Maestro; false if it could not (error: why; "" = the person said no in the UAC prompt)
bool launch(int minutes, const QString& folder, QString* error = nullptr);

// --- in the elevated Directory Maestro
void begin(qint64 msecs);    // from --admin-minutes; tests may use any time
bool active();
qint64 msecsLeft();
QString remainingText();     // "14:59", "1:02:03"
void endNow();               // close the administrator windows (after running jobs)
void setQuitOnEnd(bool quit);   // tests: only the signal

class Notifier : public QObject
{
    Q_OBJECT
signals:
    void tick();       // once a second while active
    void ended();
};
Notifier& notifier();
}
