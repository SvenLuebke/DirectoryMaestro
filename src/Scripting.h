// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>
#include <QVariantMap>

class Window;

// JavaScript scripts (Qt's QJSEngine). Every *.js file in the "scripts" folder of the config folder
// becomes a command "script.<file name>" that can go on toolbars, keys, mouse buttons and file types.
// A script sees a global object `window` (see Scripting.cpp / README) and `args` (the command's
// arguments). Header comments name it:  // @name Pretty Name   // @icon icon-name
// Built without the Qt Qml module, the commands exist but say that scripting is not available.
namespace Scripting {

bool available();
QString scriptsDir();                 // <config>/scripts
void registerCommands();              // one command per script file (the fixed ones: CommandList.h)
void reload();                        // re-reads the folder (new / removed scripts), rebuilds the toolbars
// Every script runs in a thread of its own; the GUI keeps working. start() returns at once (commands);
// runFile() / runCode() wait for the end and return the result (tests). Each function is described at its
// definition in Scripting.cpp.
void start(Window* l, const QString& file, const QVariantMap& args = {});
// Runs a script file (path, or a name in the scripts folder) for a window. Returns false on an error;
// *error gets the message with the line number. Errors are also shown to the user unless quiet.
bool runFile(Window* l, const QString& file, const QVariantMap& args = {}, QString* error = nullptr, bool quiet = false);
bool runCode(Window* l, const QString& code, const QVariantMap& args = {}, QString* error = nullptr,
             const QString& fileName = QStringLiteral("script"), bool quiet = false);
void setQuiet(bool on);              // errors only on stderr and the status bar, no message box (tests)
int runningCount();                   // scripts running now
int stopRunning();                    // Stop Scripts: interrupts every running script; how many there were
bool stopping();                      // Directory Maestro quits: scripts are stopped (stopAll)
void stopAll();                       // quitting: stops the scripts and waits for them (at most 3 s)

struct Info { QString id, name, icon, file; };
QList<Info> scripts();                // what registerCommands() found

}
