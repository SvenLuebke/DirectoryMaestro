#include "Messages.h"
#include "Scripting.h"
#include "CommandRegistry.h"
#include "Window.h"
#include "ToolbarBuilder.h"

#include <QDesktopServices>
#include <QDir>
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
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#endif

namespace Scripting {

static QList<Info> s_scripts;
static int s_timeoutMs = 60000;
static bool s_quiet = false;

void setQuiet(bool on) { s_quiet = on; }

void setTimeoutMs(int ms) { s_timeoutMs = ms; }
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
    "// The object `window` has: source() dest() selected() focused() run(id, args) goTo(path)\n"
    "// newTab(path) select(names) refresh() message(text) alert(text) confirm(text) input(prompt, text)\n"
    "// exists(p) isDir(p) info(p) list(dir) readText(p) writeText(p, text) mkdir(p) rename(p, newName)\n"
    "// copy(paths, dir) move(paths, dir) trash(paths) batchRename(paths, options) exec(program, args)\n"
    "// execWait(program, args, timeoutMs) output(text, level) showOutput() clearOutput(). `args` holds the\n"
    "// command's arguments. output() and console.log() / warn() / error() write to Tools > Log, Output.\n"
    "\n"
    "const sel = window.selected();\n"
    "window.message(sel.length + \" item(s) selected in \" + window.source());\n";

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
        reg.add({info.id, info.name, info.icon, false, [path](Window* l, Args a) { runFile(l, path, a); }, {}});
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

bool runFile(Window* l, const QString& file, const QVariantMap& args, QString* error, bool quiet)
{
    const QString path = resolve(file);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString msg = QObject::tr("Cannot read script %1").arg(QDir::toNativeSeparators(path));
        if (error) *error = msg;
        report(l, msg, quiet);
        return false;
    }
    return runCode(l, QString::fromUtf8(f.readAll()), args, error, path, quiet);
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

bool runCode(Window* l, const QString& code, const QVariantMap& args, QString* error, const QString& fileName, bool quiet)
{
#ifdef DIRMAESTRO_SCRIPTING
    catchConsole();
    QJSEngine engine;
    engine.installExtensions(QJSEngine::ConsoleExtension);

    // Watchdog: a script that runs too long (an endless loop) is interrupted. Dialogs and waiting
    // for programs reset the clock, so only the script's own run time counts.
    std::mutex mx;
    std::condition_variable cv;
    bool finished = false;
    std::atomic<bool> timedOut{false};
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(s_timeoutMs);
    auto pause = [&] {
        std::lock_guard<std::mutex> g(mx);
        deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(s_timeoutMs);
        cv.notify_all();
    };
    std::thread watchdog([&] {
        std::unique_lock<std::mutex> lk(mx);
        while (!finished) {
            if (cv.wait_until(lk, deadline) == std::cv_status::timeout && !finished
                && std::chrono::steady_clock::now() >= deadline) {
                timedOut = true;
                engine.setInterrupted(true);
                break;
            }
        }
    });

    ScriptApi api(l, &engine, pause);
    api.setScriptName(QFileInfo(fileName).fileName());
    const QJSValue api_ = engine.newQObject(&api);
    engine.globalObject().setProperty(QStringLiteral("window"), api_);
    QJSEngine::setObjectOwnership(&api, QJSEngine::CppOwnership);
    engine.globalObject().setProperty(QStringLiteral("args"), engine.toScriptValue(args));
    const QJSValue result = engine.evaluate(code, fileName);

    { std::lock_guard<std::mutex> g(mx); finished = true; cv.notify_all(); }
    watchdog.join();

    if (timedOut || result.isError()) {
        const QString msg = timedOut
            ? QObject::tr("%1: stopped after %2 s").arg(QFileInfo(fileName).fileName()).arg(s_timeoutMs / 1000.0)
            : QObject::tr("%1, line %2: %3").arg(QFileInfo(fileName).fileName(),
                                                 result.property(QStringLiteral("lineNumber")).toString(),
                                                 result.toString());
        if (error) *error = msg;
        report(l, msg, quiet);
        return false;
    }
    return true;
#else
    Q_UNUSED(code); Q_UNUSED(args); Q_UNUSED(fileName);
    const QString msg = QObject::tr("This build of Directory Maestro has no scripting (the Qt Qml module was not found)");
    if (error) *error = msg;
    report(l, msg, quiet);
    return false;
#endif
}

} // namespace Scripting

// ------------------------------------------------------------------ command handlers (see CommandList.h)

void CmdRun::ScriptRun(Window* l, Args a)
{
    const QString file = a.value("file").toString();
    if (file.isEmpty()) { l->showMessage(QObject::tr("script.run needs {\"file\": \"name.js\"}")); return; }
    Scripting::runFile(l, file, a.value("args").toMap());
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
