// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>

class QFileInfo;

// The few things that differ between Linux and Windows live here, so the rest of the
// code base has no #ifdefs and no POSIX / Win32 includes.
namespace Platform {

// Content of the "Attr" column: rwx permissions on Unix, archive/read-only/hidden/system on Windows.
QString attributeString(const QFileInfo& fi);

// Do both existing paths live on the same filesystem / volume? (decides move vs copy for a drop)
bool sameFilesystem(const QString& a, const QString& b);

// Path comparison that follows the platform (case-insensitive on Windows).
bool pathsEqual(const QString& a, const QString& b);
bool isInside(const QString& child, const QString& parent);   // child is below parent (not equal)

// Running as administrator (Windows, elevated token). Windows then blocks drag and drop between
// Directory Maestro and programs that are not elevated, such as Explorer. Always false elsewhere.
bool isElevated();
// A start that hands over to the running Directory Maestro (Instance::handOver) lets it bring its new window to
// the front (Windows: AllowSetForegroundWindow; nothing elsewhere).
void allowForegroundFromOthers();
// The program whose window is at a screen position, when Windows blocks drag and drop between it and
// Directory Maestro because one of them runs as administrator and the other does not. Its file name, or "" when
// nothing blocks (or it is Directory Maestro itself). Always "" elsewhere.
QString elevationBlockedTarget(int globalX, int globalY);

// A path on a network share: \\server\share\... (also written //server/share) or, on Windows, a drive letter
// mapped to one. No disk or network access (asks for the drive type only). Linux: false; FilePane asks
// MountWatcher for network mounts there.
bool isNetworkPath(const QString& path);

// A folder of the system by the name Windows Explorer knows it under after "shell:" (Downloads,
// Documents, Pictures, Local AppData, Startup, ...; case and spaces do not matter), looked up now, so a
// folder the person moved (its Properties > Location) is found where it is. Linux: the XDG folders
// (Downloads, Documents, ...). "" for a name this system does not have. Uses '/' separators.
QString knownFolder(const QString& name);
// The names knownFolder() understands on this system, as Explorer writes them.
QStringList knownFolderNames();

// Windows: a drive letter ("W:") for a share (\\server\share): one that points there already, else the
// last free letter is mapped to it (until sign-out, like "net use W: \\server\share"). For shares Qt's
// file model cannot open by their \\server path (\\wsl.localhost\Debian). "" and *error on failure;
// "" elsewhere.
QString driveForShare(const QString& share, QString* error = nullptr);

// Starting with the person's login (Preferences > General > Start and Tray Icon): the system's own entry is the only
// place this is kept. Windows: a value under HKCU\...\CurrentVersion\Run; Linux: an XDG autostart .desktop
// file; macOS: a LaunchAgent. In Qt's test mode (tests, --screenshot's sandbox) a file in the test folders
// stands in for it, so the system is never changed there.
struct Autostart {
    bool on = false;
    QString program;    // the program file the entry starts (native separators)
    QStringList args;   // what follows it ("--autostart", "--tray")
};
Autostart autostart();
QString autostartProgram();   // what setAutostart writes: this program (on Linux the AppImage, when run from one)
bool setAutostart(bool on, const QStringList& args = {}, QString* error = nullptr);

// Opening folders with Directory Maestro instead of Explorer or the desktop's file manager (Preferences >
// General > Start and Tray Icon > Folders). Like Autostart, kept only in the system's own entries. Windows: the
// default verb of folders and drives and Win+E, under HKCU\Software\Classes; Linux: an own .desktop file made the
// default for inode/directory (xdg-mime) and a D-Bus activation file for org.freedesktop.FileManager1 ("Show in
// folder"); what was the default before comes back when it is turned off. Not on macOS. In Qt's test mode files in
// the test folders stand in for all of it.
struct FolderHandler {
    bool on = false;
    QString program;    // the program file the entries start (native separators)
};
bool folderHandlerSupported();
FolderHandler folderHandler();
bool folderHandlerInstalled();   // cheap: whether the entries were written (for the start of the D-Bus service)
bool setFolderHandler(bool on, QString* error = nullptr);

}
