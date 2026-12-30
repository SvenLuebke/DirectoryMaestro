// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FileManagerService.h"
#include "FilePane.h"
#include "Tray.h"
#include "Window.h"
#include <QDBusConnection>
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QFileInfo>
#include <QHash>
#include <QStandardPaths>
#include <QUrl>

/// The local path of a "file://" URI as the interface passes it (a plain path stays as it is); "" for other
/// URIs. Example: pathOf("file:///home/me/My%20Files") == "/home/me/My Files"
QString FileManagerService::pathOf(const QString& uri)
{
    const QUrl url(uri);
    if (url.isLocalFile()) return url.toLocalFile();
    return url.scheme().isEmpty() ? uri : QString();
}

/// Offers org.freedesktop.FileManager1 at /org/freedesktop/FileManager1 on the session bus. False when there is no
/// session bus, the name belongs to another file manager running now, or in Qt's test mode (tests and
/// --screenshot never take the desktop's name). Called at the start when the folder entries are there
/// (Platform::folderHandlerInstalled), and by Preferences when they are turned on.
bool FileManagerService::start()
{
    if (QStandardPaths::isTestModeEnabled()) return false;
    static FileManager1* object = nullptr;
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return false;
    if (!object) {
        object = new FileManager1(qApp);
        if (!bus.registerObject(QStringLiteral("/org/freedesktop/FileManager1"), object, QDBusConnection::ExportAllSlots))
            return false;
    }
    return bus.interface()->registerService(QStringLiteral("org.freedesktop.FileManager1"),
                                            QDBusConnectionInterface::DontQueueService,
                                            QDBusConnectionInterface::AllowReplacement).value()
           == QDBusConnectionInterface::ServiceRegistered;
}

/// ShowFolders: each folder in a new window, in front.
void FileManager1::ShowFolders(const QStringList& uris, const QString&)
{
    for (const QString& uri : uris) {
        const QString path = FileManagerService::pathOf(uri);
        if (!path.isEmpty()) Tray::bringToFront(Window::openNew(path));
    }
}

/// ShowItems ("Show in folder"): the folder of each item in a new window, the item selected (one window per
/// folder).
void FileManager1::ShowItems(const QStringList& uris, const QString&)
{
    QHash<QString, Window*> windows;
    for (const QString& uri : uris) {
        const QString path = FileManagerService::pathOf(uri);
        if (path.isEmpty()) continue;
        const QString dir = QFileInfo(path).absolutePath();
        Window*& w = windows[dir];
        if (!w) {
            w = Window::openNew(dir);
            Tray::bringToFront(w);
        }
        if (FilePane* pane = w->source()) pane->selectPath(path);
    }
}

/// ShowItemProperties: as ShowItems (Directory Maestro has no properties window of its own on Linux).
void FileManager1::ShowItemProperties(const QStringList& uris, const QString& startupId)
{
    ShowItems(uris, startupId);
}
