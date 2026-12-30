// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>
#include <functional>

// One Directory Maestro per user (Preferences > General > Start and Tray Icon, DisplayConfig::singleInstance):
// a start while one runs hands its folder and options to that one, which opens a new window, and ends.
// Through a local socket (a named pipe on Windows) whose name belongs to the user's configuration.
// Each function is described at its definition in Instance.cpp.
namespace Instance {

QString serverName();
bool handOver(const QStringList& args, bool forward);
void setReceiver(std::function<void(const QStringList& args, const QString& cwd)> receiver);
bool listening();

}
