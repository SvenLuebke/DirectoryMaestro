// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>
#include <QWidget>

class QPlainTextEdit;
class QPushButton;
class QProcess;

// External programs run from a button or function (CommandRegistry::runExternal). Console programs
// write into the "Program Output" window instead of a console window of their own; programs with a
// window of their own (GUI programs) start on their own as before.
namespace ProgramOutput {
enum class Mode { Auto, Output, Detach };
// The modifier written before the program: "@output echo.exe x" -> Output, "@detach ..." -> Detach.
// Removes it from *line; Auto when there is none.
Mode takeModifier(QString* line);
// Windows: the program file says so (a console .exe, .com, .bat, .cmd). Elsewhere false: programs
// start on their own unless the line says @output.
bool isConsoleProgram(const QString& program);
// Runs it with its output in the window (shown, and brought to the front). Not waited for.
void run(const QString& program, const QStringList& args, const QString& dir);
// The text the window shows; "" when it was never opened (tests)
QString text();
bool running();   // a program of the window is still running
}

class ProgramOutputWindow : public QWidget
{
    Q_OBJECT
public:
    static ProgramOutputWindow* instance(bool create = true);   // one for the whole application
    explicit ProgramOutputWindow(QWidget* parent = nullptr);
    void start(const QString& program, const QStringList& args, const QString& dir);
    QString text() const;
    int runningCount() const;

private:
    enum Kind { Header, Out, Err, Footer };
    void append(const QString& text, Kind kind);
    void readFrom(QProcess* p, bool err);
    void updateButtons();
    QPlainTextEdit* m_text;
    QPushButton* m_stop;
    QList<QProcess*> m_running;
};
