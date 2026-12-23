// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Messages.h"
#include "Scripting.h"
#include "CommandRegistry.h"
#include "Window.h"
#include "ToolbarBuilder.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QEventLoop>
#include <QMutex>
#include <QPointer>
#include <QHash>
#include <QSet>
#include <QThread>
#include <QTimer>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QRegularExpression>
#include <QUrl>
#include <cstdio>

#ifdef DIRMAESTRO_SCRIPTING
#include "ScriptApi.h"
#include <QJSEngine>
#include <atomic>
#include <QElapsedTimer>
#endif
#include <atomic>
#include <functional>

namespace Scripting {

static QList<Info> s_scripts;
static bool s_quiet = false;

void setQuiet(bool on) { s_quiet = on; }

QList<Info> scripts() { return s_scripts; }

bool available()
{
#ifdef DIRMAESTRO_SCRIPTING
    return true;
#else
    return false;
#endif
}

QString scriptsDir() { return ToolbarBuilder::configDir() + QStringLiteral("/scripts"); }

static const char* kExample =
    "// @name Hello Script\n"
    "// @icon dialog-information\n"
    "// An example. Every .js file in this folder is a command \"script.<file name>\" (Customize\n"
    "// Toolbars > Scripts) for toolbars, keys, mouse buttons and file types.\n"
    "// What something is reads without parentheses, what it does is a function. The object `window` has the\n"
    "// sides `source` and `dest`, each with path selected focused select(names) goTo(path) refresh(); and\n"
    "// isDual selected focused (the source's) run(id, args) goTo(path)\n"
    "// newTab(path) select(names) refresh() message(text) alert(text) confirm(text) input(prompt, text)\n"
    "// exists(p) isDir(p) info(p) list(dir) readText(p) writeText(p, text) mkdir(p) rename(p, newName)\n"
    "// copy(paths, dir) move(paths, dir) trash(paths) batchRename(paths, options) exec(program, args)\n"
    "// execWait(program, args, timeoutMs) output(text, level) showOutput() clearOutput(). `args` holds the\n"
    "// command's arguments. output() and console.log() / warn() / error() write to Tools > Log, Output.\n"
    "\n"
    "const sel = window.selected;\n"
    "window.message(sel.length + \" item(s) selected in \" + window.source.path);\n";

// "@name Pretty Name" etc. from the comment lines at the top of a script
static QString header(const QString& code, const QString& key)
{
    const QRegularExpression re(QStringLiteral("^\\s*//\\s*@%1\\s+(.+?)\\s*$").arg(key), QRegularExpression::MultilineOption);
    const auto m = re.match(code.left(4000));
    return m.hasMatch() ? m.captured(1) : QString();
}

static QString resolve(const QString& file)
{
    if (QFileInfo(file).isAbsolute()) return file;
    QString f = file;
    if (!f.endsWith(QLatin1String(".js"))) f += QLatin1String(".js");
    return scriptsDir() + '/' + f;
}

void registerCommands()
{
    auto& reg = CommandRegistry::instance();
    using Args = const QVariantMap&;
    // one command per script file (the fixed script commands are in CommandList.h)
    for (const Info& i : std::as_const(s_scripts)) reg.remove(i.id);
    s_scripts.clear();
    const QDir dir(scriptsDir());
    if (!dir.exists() && QDir().mkpath(scriptsDir())) {   // first run: an example to start from
        QFile f(dir.filePath(QStringLiteral("hello.js")));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) f.write(kExample);
    }
    for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.js")}, QDir::Files, QDir::Name)) {
        QFile f(fi.absoluteFilePath());
        QString code;
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) code = QString::fromUtf8(f.read(4000));
        QString base = fi.completeBaseName();
        base.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
        Info info{QStringLiteral("script.") + base, header(code, QStringLiteral("name")), header(code, QStringLiteral("icon")),
                  fi.absoluteFilePath()};
        if (info.name.isEmpty()) info.name = fi.completeBaseName();
        const QString path = info.file;
        reg.add({info.id, info.name, info.icon, false, [path](Window* l, Args a) { start(l, path, a); }, {}});
        s_scripts << info;
    }
}

void reload()
{
    registerCommands();
    Window::reloadAllToolbars();   // buttons of scripts that are gone turn into "unknown command"
}

static void report(Window* l, const QString& msg, bool quiet)
{
    Messages::add(QObject::tr("Script: %1").arg(msg), Messages::Level::Error);   // Tools > Log, Output
    if (quiet || !l) return;
    l->showMessage(msg);
    if (s_quiet) return;
    QMessageBox::warning(l, QObject::tr("Script error"), msg);
}

/// Reads the script file (a path, or a name in the scripts folder, resolve) into *code and its path into *path;
/// false and *error when it cannot be read. Used by runFile and start.
static bool readScript(const QString& file, QString* code, QString* path, QString* error)
{
    *path = resolve(file);
    QFile f(*path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *error = QObject::tr("Cannot read script %1").arg(QDir::toNativeSeparators(*path));
        return false;
    }
    *code = QString::fromUtf8(f.readAll());
    return true;
}

/// Runs a script file and waits for it (the GUI keeps working meanwhile): see runCode. Returns false on an
/// error, with the message in *error.
bool runFile(Window* l, const QString& file, const QVariantMap& args, QString* error, bool quiet)
{
    QString code, path, msg;
    if (!readScript(file, &code, &path, &msg)) {
        if (error) *error = msg;
        report(l, msg, quiet);
        return false;
    }
    return runCode(l, code, args, error, path, quiet);
}

#ifdef DIRMAESTRO_SCRIPTING
// console.log / info / debug / warn / error of scripts: QJSEngine logs them in the category "js", with the
// script's file name and line. They go to Tools > Log, Output ("name.js: text"; warnings and errors with
// the line, in orange / red). Every other message goes on to the handler there was before.
static QtMessageHandler s_previousHandler = nullptr;

static void consoleHandler(QtMsgType type, const QMessageLogContext& ctx, const QString& msg)
{
    if (!ctx.category || qstrcmp(ctx.category, "js") != 0 || type == QtFatalMsg) {
        if (s_previousHandler) s_previousHandler(type, ctx, msg);
        return;
    }
    QString file = QString::fromUtf8(ctx.file ? ctx.file : "");   // a URL: "file:hello.js", "file:///D:/x/hello.js"
    if (file.startsWith(QLatin1String("file:"))) file.remove(0, 5);
    const QString name = file.isEmpty() ? QStringLiteral("script") : QFileInfo(file).fileName();
    const Messages::Level level = type == QtWarningMsg ? Messages::Level::Warning
                                : type == QtCriticalMsg ? Messages::Level::Error : Messages::Level::Info;
    const QString where = level == Messages::Level::Info || ctx.line <= 0
        ? name : QObject::tr("%1, line %2").arg(name).arg(ctx.line);
    Messages::add(where + QStringLiteral(": ") + msg, level);   // also printed to stderr
}

static void catchConsole()
{
    static bool done = false;
    if (done) return;
    done = true;
    s_previousHandler = qInstallMessageHandler(consoleHandler);
}
#endif

// ------------------------------------------------------------------ running scripts in their own threads

static std::atomic<bool> s_stopping{false};
static std::atomic<int> s_running{0};
#ifdef DIRMAESTRO_SCRIPTING
static QMutex s_enginesMutex;
static QHash<QJSEngine*, std::atomic<bool>*> s_engines;   // the scripts running now, each with its "stopped" flag
#endif

/// Whether Directory Maestro is quitting: scripts are being stopped and get no more answers from the GUI.
bool stopping() { return s_stopping; }

/// How many scripts run now.
int runningCount() { return s_running; }

/// Stops every running script (Stop Scripts): each is interrupted where it is (QJSEngine::setInterrupted) and
/// ends with "stopped after ... s" in Tools > Log, Output, without an error message. Returns how many were
/// running. Used by script.stop and stopAll.
int stopRunning()
{
#ifdef DIRMAESTRO_SCRIPTING
    QMutexLocker lock(&s_enginesMutex);
    for (auto it = s_engines.cbegin(); it != s_engines.cend(); ++it) {
        it.value()->store(true);
        it.key()->setInterrupted(true);
    }
    return int(s_engines.size());
#else
    return 0;
#endif
}

/// Stops every running script (stopRunning) and waits for them, at most 3 s, answering their questions to the
/// GUI thread meanwhile (with empty results, see stopping). Called when Directory Maestro quits.
void stopAll()
{
    s_stopping = true;
    stopRunning();
    QEventLoop loop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] { if (s_running == 0) loop.quit(); });
    poll.start(20);
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    if (s_running > 0) loop.exec();
}

/// Starts code in a thread of its own for window l and returns at once; the GUI keeps working. The script's
/// own work (files, programs) runs in that thread; what touches windows and dialogs is done on the GUI thread
/// while it waits (ScriptApi). Tools > Log, Output gets "<name>: started" and, at the end, "finished after
/// ... s" or "stopped after ... s" (Stop Scripts, quitting); an error is reported (report, unless quiet). done
/// gets the result on the GUI thread. There is no time limit: Stop Scripts ends a script that runs too long.
/// Used by start and runCode. GUI thread only.
static void launch(Window* l, const QString& code, const QVariantMap& args, const QString& fileName, bool quiet,
                   std::function<void(bool ok, const QString& error)> done)
{
#ifdef DIRMAESTRO_SCRIPTING
    catchConsole();
    static const bool quitHook = QObject::connect(qApp, &QCoreApplication::aboutToQuit, qApp, [] { stopAll(); });
    Q_UNUSED(quitHook);
    const QPointer<Window> window(l);
    const QString name = QFileInfo(fileName).fileName();
    Messages::add(QObject::tr("%1: started").arg(name), Messages::Level::Info);
    ++s_running;
    QThread* thread = QThread::create([=] {
        QElapsedTimer clock;
        clock.start();
        QString msg;
        bool stopped = false;
        QList<ScriptPane*> sides;
        {
            QJSEngine engine;
            engine.installExtensions(QJSEngine::ConsoleExtension);
            std::atomic<bool> stopFlag{false};
            { QMutexLocker lock(&s_enginesMutex); s_engines.insert(&engine, &stopFlag); }
            if (s_stopping) { stopFlag = true; engine.setInterrupted(true); }

            ScriptApi api(window, &engine);
            api.setScriptName(name);
            engine.globalObject().setProperty(QStringLiteral("window"), engine.newQObject(&api));
            QJSEngine::setObjectOwnership(&api, QJSEngine::CppOwnership);
            engine.globalObject().setProperty(QStringLiteral("args"), engine.toScriptValue(args));
            const QJSValue result = engine.evaluate(code, fileName);

            { QMutexLocker lock(&s_enginesMutex); s_engines.remove(&engine); }
            stopped = stopFlag;
            if (result.isError() && !stopped)
                msg = QObject::tr("%1, line %2: %3").arg(name, result.property(QStringLiteral("lineNumber")).toString(),
                                                         result.toString());
            sides = api.takeSides();
        }   // the engine is gone: the sides it showed can go
        qDeleteAll(sides);
        const QString seconds = QString::number(clock.elapsed() / 1000.0, 'f', 1);
        if (stopped) Messages::add(QObject::tr("%1: stopped after %2 s").arg(name, seconds), Messages::Level::Warning);
        else if (msg.isEmpty()) Messages::add(QObject::tr("%1: finished after %2 s").arg(name, seconds), Messages::Level::Info);
        const QString result = stopped ? QObject::tr("%1: stopped after %2 s").arg(name, seconds) : msg;
        QMetaObject::invokeMethod(qApp, [window, msg, result, quiet, done] {
            if (!msg.isEmpty() && !s_stopping) report(window, msg, quiet);   // a stop is no error: no message box
            if (done) done(result.isEmpty(), result);
        }, Qt::QueuedConnection);
        --s_running;
    });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start();
#else
    Q_UNUSED(code); Q_UNUSED(args); Q_UNUSED(fileName);
    const QString msg = QObject::tr("This build of Directory Maestro has no scripting (the Qt Qml module was not found)");
    report(l, msg, quiet);
    if (done) done(false, msg);
#endif
}

/// Runs code for window l and waits until it has ended, keeping the GUI working meanwhile (a local event loop:
/// windows, dialogs and the script's questions to the GUI are all answered). Returns false on an error;
/// *error gets the message with the line number, which is also reported unless quiet. For callers that need
/// the result (tests); commands use start. fileName names the script in messages.
bool runCode(Window* l, const QString& code, const QVariantMap& args, QString* error, const QString& fileName, bool quiet)
{
    bool finished = false, ok = false;
    QString msg;
    QEventLoop loop;
    launch(l, code, args, fileName, quiet, [&](bool good, const QString& m) {
        ok = good;
        msg = m;
        finished = true;
        loop.quit();
    });
    if (!finished) loop.exec();
    if (!ok && error) *error = msg;
    return ok;
}

/// Starts a script file (a path, or a name in the scripts folder) for window l in a thread of its own and
/// returns at once: what the script commands and script.run do. A file that cannot be read is reported.
/// Example: Scripting::start(window, "make-note", {{"file", "n.txt"}})
void start(Window* l, const QString& file, const QVariantMap& args)
{
    QString code, path, msg;
    if (!readScript(file, &code, &path, &msg)) { report(l, msg, false); return; }
    launch(l, code, args, path, false, {});
}

} // namespace Scripting

// ------------------------------------------------------------------ command handlers (see CommandList.h)

void CmdRun::ScriptRun(Window* l, Args a)
{
    const QString file = a.value("file").toString();
    if (file.isEmpty()) { l->showMessage(QObject::tr("script.run needs {\"file\": \"name.js\"}")); return; }
    Scripting::start(l, file, a.value("args").toMap());
}

/// script.stop (Settings > Stop Scripts): stops every script that is running; the status bar says how many.
void CmdRun::ScriptStop(Window* l, Args)
{
    const int n = Scripting::stopRunning();
    l->showMessage(n ? QObject::tr("%n script(s) stopped", nullptr, n) : QObject::tr("No script is running"));
}

void CmdRun::SettingsReloadScripts(Window* l, Args)
{
    Scripting::reload();
    l->showMessage(QObject::tr("%n script(s) loaded", nullptr, int(Scripting::scripts().size())));
}

void CmdRun::SettingsOpenScripts(Window*, Args)
{
    QDir().mkpath(Scripting::scriptsDir());
    QDesktopServices::openUrl(QUrl::fromLocalFile(Scripting::scriptsDir()));
}
