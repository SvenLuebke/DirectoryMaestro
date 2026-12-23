// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
// Text messages for the person using the program: the "Output" tab of the Log window (Tools > Log).
// Anything that did not work and has no better place to say so writes a line here (instead of qWarning:
// add() prints the line to stderr as well, for a terminal).
// Kept in memory for the running session (the newest kMaxLines); safe to call from any thread.
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

namespace Messages {

enum class Level { Info, Warning, Error };

struct Line {
    QDateTime time;
    Level level = Level::Info;
    QString text;
};

constexpr int kMaxLines = 2000;

void add(const QString& text, Level level = Level::Info);
// add(), and the Log window comes up on its Output tab (on the GUI thread): for a problem the person
// should see now
void report(const QString& text, Level level = Level::Error);
QList<Line> lines();   // oldest first
void clear();
QString format(const Line& l);   // "12:34:56  Warning: text" (what the tab shows and Copy takes)

class Notifier : public QObject
{
    Q_OBJECT
public:
    static Notifier* instance();   // lives on the GUI thread
signals:
    void added(const Messages::Line& line);   // queued to the GUI thread
    void cleared();
    void reportRequested();                   // report(): show the Output tab
};

}   // namespace Messages
