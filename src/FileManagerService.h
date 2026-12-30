// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QObject>
#include <QStringList>

// org.freedesktop.FileManager1 on the session bus (Linux, built with Qt D-Bus): other programs' "Show in folder"
// and "Open folder" (ShowFolders, ShowItems, ShowItemProperties) open in Directory Maestro while it opens folders
// (Platform::setFolderHandler). Each function is described at its definition in FileManagerService.cpp.
namespace FileManagerService {
bool start();
QString pathOf(const QString& uri);
}

// The object D-Bus calls: its slots are the interface's methods, with the names the specification gives them.
class FileManager1 : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.FileManager1")
public:
    using QObject::QObject;
public slots:
    void ShowFolders(const QStringList& uris, const QString& startupId);
    void ShowItems(const QStringList& uris, const QString& startupId);
    void ShowItemProperties(const QStringList& uris, const QString& startupId);
};
