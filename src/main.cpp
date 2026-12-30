// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Layouts.h"
#include "AdminMode.h"
#include <cstdio>
#include "SettingsSets.h"
#include "FolderSize.h"
#include "CommandRegistry.h"
#include "ToolbarEditor.h"
#include "PreferencesDialog.h"
#include "FolderTab.h"
#include "Window.h"
#include "ToolbarBuilder.h"
#include "AboutDialog.h"
#include "SftpUi.h"
#include "Language.h"
#include "DisplayConfig.h"
#include "FileLog.h"
#include "FileLogWindow.h"
#include "Tray.h"
#include "MountWatcher.h"
#include "Instance.h"
#include "Platform.h"
#ifdef DIRMAESTRO_DBUS
#  include "FileManagerService.h"
#endif

#include <QApplication>
#include <QSessionManager>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTimer>
#include <QLineEdit>
#include <QStandardPaths>

// Where the settings live: <config folder>/SvenLuebke/Directory Maestro (Qt puts organization and
// application into the paths and the registry key).
static const char kOrganization[] = "SvenLuebke";
static const char kApplication[] = "Directory Maestro";

// What a start asks for on its command line (parseStart).
struct StartOptions {
    QString start = QDir::homePath();
    bool startGiven = false;    // a folder on the command line: that one, not the last session
    QString screenshot;
    int screenshotDelay = -1;   // --screenshot-delay <ms>: the wait after the last command; -1: the default
    bool dual = false, editor = false;
    bool inTray = false;        // --tray: the login entry's "only in the notification area"
    bool fileManagerService = false;   // --file-manager-service: started by D-Bus for "Show in folder" (Linux)
    int adminMinutes = 0;       // --admin-minutes: Administrator Mode for that long (the elevated restart)
    QString prefsPage, prefsSearch;
    QList<QPair<QString, QVariantMap>> commands;   // --command id[:{json args}] (development aid)
};

/// Reads args (the command line without the program); a relative folder counts from cwd. Used for this start
/// and for a later one handed over to this Directory Maestro (Instance::setReceiver).
static StartOptions parseStart(const QStringList& args, const QString& cwd)
{
    StartOptions o;
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == "--screenshot" && i + 1 < args.size()) o.screenshot = args[++i];
        else if (args[i] == "--screenshot-delay" && i + 1 < args.size()) o.screenshotDelay = qBound(0, args[++i].toInt(), 600000);
        else if (args[i] == "--dual") o.dual = true;
        else if (args[i] == "--autostart") {}   // started with the login (Platform::setAutostart); a marker only
        else if (args[i] == "--tray") o.inTray = true;
        else if (args[i] == "--file-manager-service") o.fileManagerService = true;
        else if (args[i] == "--admin-minutes" && i + 1 < args.size()) o.adminMinutes = qBound(1, args[++i].toInt(), 1440);
        else if (args[i] == "--editor") o.editor = true;
        else if (args[i] == "--prefs" && i + 1 < args.size()) o.prefsPage = args[++i];
        else if (args[i] == "--prefs-search" && i + 1 < args.size()) o.prefsSearch = args[++i];
        else if (args[i] == "--command" && i + 1 < args.size()) {
            const QString spec = args[++i];
            const int colon = spec.indexOf(':');
            QVariantMap a;
            if (colon > 0) a = QJsonDocument::fromJson(spec.mid(colon + 1).toUtf8()).object().toVariantMap();
            o.commands.append({spec.left(colon > 0 ? colon : spec.size()), a});
        }
        else {
            const QFileInfo fi(QDir(cwd), args[i]);   // relative to where it was started
            o.start = QDir::isRelativePath(args[i]) && fi.exists() ? fi.absoluteFilePath() : args[i];
            o.startGiven = true;
        }
    }
    return o;
}

/// Opens the window a start asks for and runs its --command options in it, one after another (giving models
/// time to load); returns the window and, in *delay, when the last command runs. The first start without a
/// folder brings back the last session; a later one (handed over) opens a new window as the tray's New
/// Window does.
static Window* openStart(const StartOptions& o, bool first, int* delay = nullptr)
{
    Window* l = o.startGiven || !o.screenshot.isEmpty() ? Window::openNew(o.start)
              : first ? Layouts::openLastSession() : Tray::openWindow();
    if (o.dual) l->setDual(true);
    int ms = 400;
    for (const auto& c : std::as_const(o.commands)) {
        QTimer::singleShot(ms, l, [l, c] {
            if (const Command* cmd = CommandRegistry::instance().find(c.first)) cmd->run(l, c.second);
        });
        ms += 400;
    }
    if (delay) *delay = ms;
    return l;
}

/// Runs Directory Maestro until it ends; returns its exit code. Used by main for a start with a window and for
/// one in the notification area only.
static int runEventLoop(QApplication& app)
{
    const int rc = app.exec();
    FolderSize::cancelAll();   // a long folder size walk must not keep Directory Maestro from quitting
    return rc;
}

int main(int argc, char** argv)
{
    QApplication app(argc, argv);
    MountWatcher::instance();   // the drive scan starts now, while the rest starts up (drive buttons)
    QApplication::setOrganizationName(QLatin1String(kOrganization));
    QApplication::setApplicationName(QLatin1String(kApplication));
#ifdef Q_OS_LINUX
    // the installed packaging/directorymaestro.desktop: Wayland shows its name and icon for the windows
    QGuiApplication::setDesktopFileName(QStringLiteral("directorymaestro"));
#endif
    QApplication::setApplicationVersion(AboutDialog::version());
    QApplication::setWindowIcon(Tray::appIcon());   // windows, taskbar (the tray icon is the same)

    // --screenshot: on a copy of the settings (SettingsSets::enterSandbox), first, before anything reads them
    if (app.arguments().contains("--screenshot")) SettingsSets::enterSandbox();
    const StartOptions opts = parseStart(app.arguments().mid(1), QDir::currentPath());

    // Directory Maestro runs already: it opens the window (Preferences > Start and Tray Icon, one Directory
    // Maestro) and this start ends. Never for the sandbox, the elevated restart or an elevated program (the
    // window would come from a program with other rights); a reset starts a program of its own.
    // Started by D-Bus for "Show in folder": a program of its own, which takes the name and gets the call.
    if (opts.screenshot.isEmpty() && opts.adminMinutes == 0 && !Platform::isElevated() && !opts.fileManagerService) {
        const bool forward = DisplayConfig::load().singleInstance && !app.arguments().contains("--reset-config");
        if (Instance::handOver(app.arguments().mid(1), forward)) return 0;
    }
    if (opts.adminMinutes > 0) AdminMode::begin(qint64(opts.adminMinutes) * 60000);

    // --reset-config [--no-backup]: start like a fresh install (a backup .zip goes to Documents first)
    if (app.arguments().contains("--reset-config")) {
        if (!app.arguments().contains("--no-backup")) {
            const QString zip = SettingsSets::defaultBackupPath();
            QString err;
            if (SettingsSets::backupAll(zip, &err)) std::fprintf(stderr, "Directory Maestro: settings saved to %s\n", qPrintable(QDir::toNativeSeparators(zip)));
            else { std::fprintf(stderr, "Directory Maestro: backup failed (%s), nothing was reset\n", qPrintable(err)); return 1; }
        }
        QString err;
        if (!SettingsSets::resetAll(&err)) std::fprintf(stderr, "Directory Maestro: %s\n", qPrintable(err));
        else std::fprintf(stderr, "Directory Maestro: configuration reset\n");
    }

    // The language first: command names and every text are translated when they are made.
    // DIRMAESTRO_LANGUAGE=de overrides the setting (handy for trying a translation).
    {
        const QString forced = qEnvironmentVariable("DIRMAESTRO_LANGUAGE");
        Language::install(forced.isEmpty() ? DisplayConfig::load().language : forced);
    }
    // Messages::report() brings up Tools > Log on its Output tab
    FileLogWindow::followReports();
    // the file action log survives restarts (Tools > Log, File Actions tab)
    FileLog::setMaxEntries(DisplayConfig::load().logEntries);
    FileLog::setLogFile(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/file_actions.log");
    CommandRegistry::instance().registerBuiltins();
    RemoteUi::install();   // passwords and host keys of sftp:// folders are asked in dialogs
    // the system ends the user's session (log off, shut down): every window into the session, as at Quit
    // (the windows are not closed one by one then; Window::closeEvent leaves the session alone meanwhile)
    QObject::connect(&app, &QGuiApplication::commitDataRequest, &app, [](QSessionManager&) {
        if (!qApp->property("maestroNoStateSave").toBool()) Layouts::saveSession();
    });

    // --tray: no window while the tray icon is shown and keeps Directory Maestro running; the first window
    // opened from it brings back the last session (Tray::openSessionOnFirstWindow)
    // a later start handed over: its window, in front
    Instance::setReceiver([](const QStringList& args, const QString& cwd) {
        const StartOptions o = parseStart(args, cwd);
        if (o.inTray && !o.startGiven && o.commands.isEmpty()) return;   // the login entry, running already
        Tray::bringToFront(openStart(o, false));
    });
#ifdef DIRMAESTRO_DBUS
    // other programs' "Show in folder" while Directory Maestro opens folders (Platform::setFolderHandler);
    // started by D-Bus for it: no window of its own, the call opens one (or it ends after a while)
    if (opts.fileManagerService || Platform::folderHandlerInstalled()) FileManagerService::start();
    if (opts.fileManagerService && !opts.startGiven) {
        QTimer::singleShot(30000, &app, [&app] { if (Window::all().isEmpty()) app.quit(); });
        return runEventLoop(app);
    }
#endif
    const QString& screenshot = opts.screenshot;
    const QString& prefsPage = opts.prefsPage;
    const QString& prefsSearch = opts.prefsSearch;
    const bool editor = opts.editor;
    if (opts.inTray && !opts.startGiven && screenshot.isEmpty() && opts.commands.isEmpty()) {
        DisplayConfig::load().applyGlobal();   // the tray icon, as the first window would set it up
        if (Tray::keepsRunning()) {
            Tray::openSessionOnFirstWindow();
            return runEventLoop(app);
        }
    }
    // without a folder on the command line: the folders of the last session
    int delay = 0;
    Window* l = openStart(opts, true, &delay);
    if (!screenshot.isEmpty()) {   // handy for headless testing
        // the capture: after the commands, plus time to settle (default 600 ms for a dialog, 800 ms for the window)
        const int settle = delay + (opts.screenshotDelay >= 0 ? opts.screenshotDelay : prefsPage.isEmpty() && !editor ? 800 : 600);
        if (!prefsPage.isEmpty()) {
            auto* dlg = new PreferencesDialog(l);
            dlg->showPage(prefsPage);
            dlg->show();
            if (!prefsSearch.isEmpty())
                QTimer::singleShot(200, dlg, [dlg, prefsSearch] { dlg->findChild<QLineEdit*>("prefSearch")->setText(prefsSearch); });
            QTimer::singleShot(settle, &app, [dlg, screenshot, &app] { dlg->grab().save(screenshot); app.quit(); });
        } else if (editor) {
            auto* dlg = new ToolbarEditor(l);
            dlg->show();
            QTimer::singleShot(settle, &app, [dlg, screenshot, &app] { dlg->grab().save(screenshot); app.quit(); });
        } else {
            QTimer::singleShot(settle, &app, [l, screenshot, &app] { l->grab().save(screenshot); app.quit(); });
        }
    }
    return runEventLoop(app);
}
