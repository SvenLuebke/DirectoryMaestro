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

#include <QApplication>
#include <QDir>
#include <QJsonDocument>
#include <QTimer>
#include <QLineEdit>
#include <QStandardPaths>

// Where the settings live: <config folder>/SvenLuebke/Directory Maestro (Qt puts organization and
// application into the paths and the registry key).
static const char kOrganization[] = "SvenLuebke";
static const char kApplication[] = "Directory Maestro";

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

    QString start = QDir::homePath();
    bool startGiven = false;   // a folder on the command line: that one, not the last session
    QString screenshot;
    int screenshotDelay = -1;   // --screenshot-delay <ms>: the wait after the last command; -1: the default
    bool dual = false, editor = false;
    bool inTray = false;   // --tray: the login entry's "only in the notification area"
    QString prefsPage, prefsSearch;
    QList<QPair<QString, QVariantMap>> commands;   // --command id[:{json args}] (development aid)
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == "--screenshot" && i + 1 < args.size()) screenshot = args[++i];
        else if (args[i] == "--screenshot-delay" && i + 1 < args.size()) screenshotDelay = qBound(0, args[++i].toInt(), 600000);
        else if (args[i] == "--dual") dual = true;
        else if (args[i] == "--autostart") {}   // started with the login (Platform::setAutostart); a marker only
        else if (args[i] == "--tray") inTray = true;
        else if (args[i] == "--admin-minutes" && i + 1 < args.size()) AdminMode::begin(qint64(qBound(1, args[++i].toInt(), 1440)) * 60000);
        else if (args[i] == "--editor") editor = true;
        else if (args[i] == "--prefs" && i + 1 < args.size()) prefsPage = args[++i];
        else if (args[i] == "--prefs-search" && i + 1 < args.size()) prefsSearch = args[++i];
        else if (args[i] == "--command" && i + 1 < args.size()) {
            const QString spec = args[++i];
            const int colon = spec.indexOf(':');
            QVariantMap a;
            if (colon > 0) a = QJsonDocument::fromJson(spec.mid(colon + 1).toUtf8()).object().toVariantMap();
            commands.append({spec.left(colon > 0 ? colon : spec.size()), a});
        }
        else { start = args[i]; startGiven = true; }
    }

    // --tray: no window while the tray icon is shown and keeps Directory Maestro running; the first window
    // opened from it brings back the last session (Tray::openSessionOnFirstWindow)
    if (inTray && !startGiven && screenshot.isEmpty() && commands.isEmpty()) {
        DisplayConfig::load().applyGlobal();   // the tray icon, as the first window would set it up
        if (Tray::keepsRunning()) {
            Tray::openSessionOnFirstWindow();
            return runEventLoop(app);
        }
    }
    // without a folder on the command line: the folders of the last session
    Window* l = !startGiven && screenshot.isEmpty() ? Layouts::openLastSession() : Window::openNew(start);
    if (dual) l->setDual(true);
    int delay = 400;
    for (const auto& c : std::as_const(commands)) {   // run commands one after another, giving models time to load
        QTimer::singleShot(delay, l, [l, c] {
            if (const Command* cmd = CommandRegistry::instance().find(c.first)) cmd->run(l, c.second);
        });
        delay += 400;
    }
    if (!screenshot.isEmpty()) {   // handy for headless testing
        // the capture: after the commands, plus time to settle (default 600 ms for a dialog, 800 ms for the window)
        const int settle = delay + (screenshotDelay >= 0 ? screenshotDelay : prefsPage.isEmpty() && !editor ? 800 : 600);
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
