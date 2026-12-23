// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ScriptApi.h"
#include "BatchRename.h"
#include "CommandRegistry.h"
#include "FilePane.h"
#include "FileLogWindow.h"
#include "FileView.h"
#include "Messages.h"
#include "Job.h"
#include "JobQueue.h"
#include "Scripting.h"
#include "Window.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJSEngine>
#include <QMessageBox>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QTextStream>
#include <QThread>
#include <optional>
#include <type_traits>

/// Runs f on the GUI thread and returns its result; the script's thread waits meanwhile. Called on the GUI
/// thread itself, f runs at once. Once Directory Maestro quits (Scripting::stopping), f is not run and the
/// result is empty: the GUI thread no longer answers. Everything that touches windows, panes, dialogs or the
/// job queue goes through here.
/// Example: const QString p = onGui([&] { return m_window ? m_window->source()->path() : QString(); });
template <typename F>
static auto onGui(F&& f) -> std::invoke_result_t<F>
{
    using R = std::invoke_result_t<F>;
    QCoreApplication* app = QCoreApplication::instance();
    if (!app || QThread::currentThread() == app->thread()) return f();
    if (Scripting::stopping()) {
        if constexpr (std::is_void_v<R>) return;
        else return R{};
    }
    if constexpr (std::is_void_v<R>) {
        QMetaObject::invokeMethod(app, std::forward<F>(f), Qt::BlockingQueuedConnection);
    } else {
        R r{};
        QMetaObject::invokeMethod(app, [&] { r = f(); }, Qt::BlockingQueuedConnection);
        return r;
    }
}

/// The paths with the system's separators.
static QStringList native(const QStringList& l)
{
    QStringList out;
    for (const QString& s : l) out << QDir::toNativeSeparators(s);
    return out;
}

// ------------------------------------------------------------------ one side, on the GUI thread
// The work of ScriptPane and of the window's shortcuts for the source (window.selected, window.select(...)):
// GUI thread only (through onGui); a null pane gives "" / [] / 0 / false.

/// A name or relative path in pane's folder, an absolute path as it is (either separator).
static QString resolveIn(const FilePane* pane, const QString& p)
{
    const QString q = QDir::fromNativeSeparators(p);
    return QDir::cleanPath(QDir::isRelativePath(q) && pane ? pane->path() + '/' + q : q);
}

/// The pane's folder, with the system's separators.
static QString sidePath(const FilePane* pane) { return pane ? QDir::toNativeSeparators(pane->path()) : QString(); }

/// The pane's selected items, full paths.
static QStringList sideSelected(const FilePane* pane) { return pane ? native(pane->selectedPaths()) : QStringList(); }

/// The pane's focused item ("" if none).
static QString sideFocused(const FilePane* pane) { return pane ? QDir::toNativeSeparators(pane->currentItemPath()) : QString(); }

/// Selects these items in pane (names in its folder) and focuses the first; returns how many were found.
static int sideSelect(FilePane* pane, const QStringList& items)
{
    if (!pane) return 0;
    QSet<QString> want;
    for (const QString& s : items)
        if (!s.isEmpty()) want.insert(resolveIn(pane, s));
    QAbstractItemModel* m = pane->view()->model();
    QItemSelectionModel* sm = pane->view()->selectionModel();
    sm->clearSelection();
    int n = 0;
    const QModelIndex root = pane->view()->rootIndex();
    for (int r = 0; r < m->rowCount(root); ++r) {
        const QModelIndex i = m->index(r, 0, root);
        if (want.contains(QDir::cleanPath(pane->path() + '/' + i.data().toString()))) {
            sm->select(i, QItemSelectionModel::Select | QItemSelectionModel::Rows);
            if (!n++) sm->setCurrentIndex(i, QItemSelectionModel::NoUpdate);
        }
    }
    return n;
}

/// Opens the folder in pane; false if it is no folder.
static bool sideGoTo(FilePane* pane, const QString& path)
{
    const QString to = resolveIn(pane, path);
    if (!pane || !QFileInfo(to).isDir()) return false;
    pane->goTo(to);
    return true;
}

/// The source pane's folder of window w ("" without one). GUI thread.
static QString sourceFolder(const Window* w) { return w && w->source() ? w->source()->path() : QString(); }

// ------------------------------------------------------------------ a side: window.source, window.dest

/// A side for scripts; it follows the pane while it exists (a closed pane gives "" and [] from then on).
/// Made on the GUI thread (ScriptApi::side).
ScriptPane::ScriptPane(FilePane* pane) : m_pane(pane) {}

/// side.path (a property): its folder. Example (JavaScript): window.dest.path
QString ScriptPane::path() const { return onGui([this] { return sidePath(m_pane); }); }

/// side.selected (a property): the selected items, full paths. Example: window.dest.selected
QStringList ScriptPane::selected() const { return onGui([this] { return sideSelected(m_pane); }); }

/// side.focused (a property): the item with the focus ("" if none).
QString ScriptPane::focused() const { return onGui([this] { return sideFocused(m_pane); }); }

/// side.select(names or paths): selects them (names are taken in its folder) and focuses the first; the rest
/// of the selection goes. Returns how many were found. Example: window.dest.select(["a.txt", "b.txt"])
int ScriptPane::select(const QStringList& items) { return onGui([&] { return sideSelect(m_pane, items); }); }

/// side.goTo(path): opens a folder on that side; false if it is no folder.
bool ScriptPane::goTo(const QString& path) { return onGui([&] { return sideGoTo(m_pane, path); }); }

/// side.refresh(): reads its folder again.
void ScriptPane::refresh() { onGui([this] { if (m_pane) m_pane->refresh(); }); }

// ------------------------------------------------------------------ the window

/// The `window` object for one run of a script, in the script's thread. l is read on the GUI thread only.
ScriptApi::ScriptApi(const QPointer<Window>& l, QJSEngine* engine)
    : m_window(l), m_engine(engine)
{
}

/// A path from a script: either separator, cleaned; a relative one is taken in the source's folder.
QString ScriptApi::clean(const QString& p) const
{
    if (p.isEmpty()) return p;
    const QString q = QDir::fromNativeSeparators(p);
    if (!QDir::isRelativePath(q)) return QDir::cleanPath(q);
    const QString base = onGui([this] { return sourceFolder(m_window); });
    return QDir::cleanPath(base.isEmpty() ? q : base + '/' + q);
}

/// The source (dest false) or the destination as a JavaScript object (ScriptPane); null without one. The side
/// is made on the GUI thread (it watches its pane from there) and handed to the script's thread, where the
/// engine calls it (on an object of the GUI thread, its toString() gave ""). It is kept in m_sides until the
/// run ends; Scripting deletes them once the engine is gone.
QJSValue ScriptApi::side(bool dest) const
{
    QThread* scriptThread = QThread::currentThread();
    ScriptPane* s = onGui([this, dest, scriptThread]() -> ScriptPane* {
        FilePane* pane = !m_window ? nullptr : dest ? m_window->dest() : m_window->source();
        if (!pane) return nullptr;
        auto* side = new ScriptPane(pane);
        side->moveToThread(scriptThread);
        return side;
    });
    if (!s) return QJSValue(QJSValue::NullValue);
    m_sides << s;
    QJSEngine::setObjectOwnership(s, QJSEngine::CppOwnership);
    return m_engine->newQObject(s);
}

/// window.source (a property, no parentheses): the active side (ScriptPane). A side given where a path is
/// expected stands for its folder (ScriptPane::toString). Example (JavaScript): window.source.selected
QJSValue ScriptApi::source() const { return side(false); }

/// window.dest (a property): the other side in dual-pane, else the last used other window (Window::dest);
/// null if none. Example (JavaScript): const d = window.dest; if (d) window.copy(window.selected, d);
QJSValue ScriptApi::dest() const { return side(true); }

/// window.isDual (a property): whether the window shows two sides (then dest is the other side).
bool ScriptApi::isDual() const { return onGui([this] { return m_window && m_window->isDual(); }); }

/// window.selected (a property): the source's selected items, as window.source.selected.
QStringList ScriptApi::selected() const
{
    return onGui([this] { return sideSelected(m_window ? m_window->source() : nullptr); });
}

/// window.focused (a property): the source's focused item, as window.source.focused.
QString ScriptApi::focused() const
{
    return onGui([this] { return sideFocused(m_window ? m_window->source() : nullptr); });
}

/// window.run(id, args): runs a command in the window; false for an unknown command or a closed window. A
/// command that starts a script starts it in a thread of its own and returns at once.
/// Example (JavaScript): window.run("view.sortBy", {column: "size"})
bool ScriptApi::run(const QString& id, const QVariantMap& args)
{
    if (!CommandRegistry::instance().find(id)) return false;
    const bool ran = onGui([&] {
        if (!m_window) return false;
        m_window->runCommand(id, args);
        return true;
    });
    return ran;
}

/// window.goTo(path): as window.source.goTo(path).
bool ScriptApi::goTo(const QString& path)
{
    return onGui([&] { return sideGoTo(m_window ? m_window->source() : nullptr, path); });
}

/// window.newTab(path): opens a folder in a new tab.
void ScriptApi::newTab(const QString& path)
{
    const QString p = clean(path);
    onGui([&] { if (m_window) m_window->newTab(p); });
}

/// window.select(names or paths): as window.source.select(...). Example: window.select(["a.txt"])
int ScriptApi::select(const QStringList& items)
{
    return onGui([&] { return sideSelect(m_window ? m_window->source() : nullptr, items); });
}

/// window.refresh(): as window.source.refresh().
void ScriptApi::refresh()
{
    onGui([this] { if (m_window && m_window->source()) m_window->source()->refresh(); });
}

/// window.message(text): shows the text in the window's status bar.
void ScriptApi::message(const QString& text) { onGui([&] { if (m_window) m_window->showMessage(text); }); }

/// window.output(text, level): a line "<script>: text" in Tools > Log, Output (Messages is thread-safe).
void ScriptApi::output(const QString& text, const QString& level)
{
    const QString lv = level.trimmed().toLower();
    const Messages::Level l = lv == QLatin1String("error") ? Messages::Level::Error
                            : (lv == QLatin1String("warning") || lv == QLatin1String("warn")) ? Messages::Level::Warning
                                                                                              : Messages::Level::Info;
    Messages::add(m_name + QStringLiteral(": ") + text, l);
}

/// window.showOutput(): opens Tools > Log on its Output tab.
void ScriptApi::showOutput() { onGui([] { FileLogWindow::showWindow(FileLogWindow::Output); }); }

/// window.clearOutput(): empties the Output tab.
void ScriptApi::clearOutput() { onGui([] { Messages::clear(); }); }

/// window.alert(text): a message box over the window.
void ScriptApi::alert(const QString& text)
{
    onGui([&] { QMessageBox::information(m_window, QObject::tr("Script"), text); });
}

/// window.confirm(text): a Yes/No question; true for Yes.
bool ScriptApi::confirm(const QString& text)
{
    const bool yes = onGui([&] { return QMessageBox::question(m_window, QObject::tr("Script"), text) == QMessageBox::Yes; });
    return yes;
}

/// window.input(prompt, text): asks for a line of text; null when cancelled.
QJSValue ScriptApi::input(const QString& prompt, const QString& text)
{
    const std::optional<QString> v = onGui([&]() -> std::optional<QString> {
        bool ok = false;
        const QString got = QInputDialog::getText(m_window, QObject::tr("Script"), prompt, QLineEdit::Normal, text, &ok);
        return ok ? std::optional<QString>(got) : std::nullopt;
    });
    return v ? QJSValue(*v) : QJSValue(QJSValue::NullValue);
}

/// window.exists(path): whether there is a file, folder or link.
bool ScriptApi::exists(const QString& path) const
{
    const QString p = clean(path);
    return QFileInfo::exists(p) || QFileInfo(p).isSymLink();
}

/// window.isDir(path): whether it is a folder.
bool ScriptApi::isDir(const QString& path) const { return QFileInfo(clean(path)).isDir(); }

/// window.info(path): {name, path, size, modified, isDir}; null if it does not exist.
QJSValue ScriptApi::info(const QString& path) const
{
    const QFileInfo fi(clean(path));
    if (!fi.exists() && !fi.isSymLink()) return QJSValue(QJSValue::NullValue);
    QJSValue o = m_engine->newObject();
    o.setProperty("name", fi.fileName());
    o.setProperty("path", QDir::toNativeSeparators(fi.absoluteFilePath()));
    o.setProperty("size", double(fi.size()));
    o.setProperty("modified", fi.lastModified().toString(Qt::ISODate));
    o.setProperty("isDir", fi.isDir());
    return o;
}

/// window.list(dir): the names in a folder, hidden ones too.
QStringList ScriptApi::list(const QString& dir) const
{
    return QDir(clean(dir)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
}

/// window.readText(path): the file's text (UTF-8); null if it cannot be read.
QJSValue ScriptApi::readText(const QString& path) const
{
    QFile f(clean(path));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QJSValue(QJSValue::NullValue);
    return QJSValue(QString::fromUtf8(f.readAll()));
}

/// window.writeText(path, text): writes the text (UTF-8), replacing the file; true when it worked.
bool ScriptApi::writeText(const QString& path, const QString& text)
{
    QSaveFile f(clean(path));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    f.write(text.toUtf8());
    return f.commit();
}

/// window.mkdir(path): makes the folder, with the folders above it.
bool ScriptApi::mkdir(const QString& path) { return QDir().mkpath(clean(path)); }

/// window.rename(path, newName): a new name in the same folder, or a path; false if the target exists.
bool ScriptApi::rename(const QString& path, const QString& newName)
{
    const QFileInfo fi(clean(path));
    const QString target = (newName.contains('/') || newName.contains('\\')) ? clean(newName) : fi.absolutePath() + '/' + newName;
    if (QFileInfo::exists(target) && QDir::cleanPath(target).compare(fi.absoluteFilePath(), Qt::CaseInsensitive) != 0) return false;
    return QDir().rename(fi.absoluteFilePath(), target);
}

/// window.copy(paths, destDir): a copy job in the queue, as F5 does.
void ScriptApi::copy(const QStringList& paths, const QString& destDir)
{
    QStringList from;
    for (const QString& s : paths) from << clean(s);
    const QString to = clean(destDir);
    onGui([&] { JobQueue::instance().enqueue(new Job(Job::Copy, from, to)); });
}

/// window.move(paths, destDir): a move job in the queue, as F6 does.
void ScriptApi::move(const QStringList& paths, const QString& destDir)
{
    QStringList from;
    for (const QString& s : paths) from << clean(s);
    const QString to = clean(destDir);
    onGui([&] { JobQueue::instance().enqueue(new Job(Job::Move, from, to)); });
}

/// window.trash(paths): a job that moves them to the trash.
void ScriptApi::trash(const QStringList& paths)
{
    QStringList from;
    for (const QString& s : paths) from << clean(s);
    onGui([&] { JobQueue::instance().enqueue(new Job(Job::Delete, from, {}, true)); });
}

/// window.batchRename(paths, options): renames with the Batch Rename dialog's options; throws on an error.
bool ScriptApi::batchRename(const QStringList& paths, const QVariantMap& o)
{
    BatchRename::Options opt;
    opt.pattern = o.value("pattern", opt.pattern).toString();
    opt.find = o.value("find").toString();
    opt.replace = o.value("replace").toString();
    opt.regex = o.value("regex").toBool();
    opt.caseSensitive = o.value("caseSensitive").toBool();
    opt.keepExtension = o.value("keepExtension", true).toBool();
    opt.counterStart = o.value("start", 1).toInt();
    opt.counterStep = o.value("step", 1).toInt();
    opt.counterDigits = o.value("digits", 1).toInt();
    const QString c = o.value("case").toString().toLower();
    opt.caseMode = c == "lower" ? BatchRename::Case::Lower : c == "upper" ? BatchRename::Case::Upper
                 : c == "title" ? BatchRename::Case::Title : BatchRename::Case::Keep;
    QStringList list;
    for (const QString& p : paths) list << clean(p);
    QString err;
    const bool ok = BatchRename::apply(BatchRename::plan(list, opt), &err);
    if (!ok && m_engine) m_engine->throwError(err);
    return ok;
}

/// window.exec(program, args): starts a program in the source's folder, not waited for.
bool ScriptApi::exec(const QString& program, const QStringList& args)
{
    const QString dir = onGui([this] { return sourceFolder(m_window); });
    return QProcess::startDetached(program, args, dir);
}

/// window.execWait(program, args, timeoutMs): runs a program in the source's folder and waits for it (in the
/// script's thread); {exitCode, stdout, stderr}, exitCode -1 if it did not start or was stopped.
QJSValue ScriptApi::execWait(const QString& program, const QStringList& args, int timeoutMs)
{
    QProcess proc;
    const QString dir = onGui([this] { return sourceFolder(m_window); });
    if (!dir.isEmpty()) proc.setWorkingDirectory(dir);
    proc.start(program, args);
    QJSValue o = m_engine->newObject();
    if (!proc.waitForStarted(5000)) {
        o.setProperty("exitCode", -1);
        o.setProperty("stdout", QString());
        o.setProperty("stderr", proc.errorString());
        return o;
    }
    if (!proc.waitForFinished(timeoutMs)) { proc.kill(); proc.waitForFinished(1000); }
    o.setProperty("exitCode", proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -1);
    o.setProperty("stdout", QString::fromLocal8Bit(proc.readAllStandardOutput()));
    o.setProperty("stderr", QString::fromLocal8Bit(proc.readAllStandardError()));
    return o;
}
