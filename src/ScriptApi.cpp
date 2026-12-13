#include "ScriptApi.h"
#include "BatchRename.h"
#include "CommandRegistry.h"
#include "FilePane.h"
#include "FileLogWindow.h"
#include "FileView.h"
#include "Messages.h"
#include "Job.h"
#include "JobQueue.h"
#include "Window.h"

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
#include <QTextStream>

ScriptApi::ScriptApi(Window* l, QJSEngine* engine, std::function<void()> pause)
    : m_window(l), m_engine(engine), m_pause(std::move(pause))
{
}

QString ScriptApi::clean(const QString& p) const
{
    if (p.isEmpty()) return p;
    QString q = QDir::fromNativeSeparators(p);
    if (QDir::isRelativePath(q) && m_window && m_window->source()) q = m_window->source()->path() + '/' + q;
    return QDir::cleanPath(q);
}

static QStringList native(const QStringList& l)
{
    QStringList out;
    for (const QString& s : l) out << QDir::toNativeSeparators(s);
    return out;
}

QString ScriptApi::source() const
{
    const FilePane* p = m_window ? m_window->source() : nullptr;
    return p ? QDir::toNativeSeparators(p->path()) : QString();
}
QString ScriptApi::dest() const
{
    const FilePane* p = m_window ? m_window->dest() : nullptr;
    return p ? QDir::toNativeSeparators(p->path()) : QString();
}
QStringList ScriptApi::selected() const
{
    const FilePane* p = m_window ? m_window->source() : nullptr;
    return p ? native(p->selectedPaths()) : QStringList();
}
QString ScriptApi::focused() const
{
    const FilePane* p = m_window ? m_window->source() : nullptr;
    return p ? QDir::toNativeSeparators(p->currentItemPath()) : QString();
}

bool ScriptApi::run(const QString& id, const QVariantMap& args)
{
    if (!m_window || !CommandRegistry::instance().find(id)) return false;
    m_pause();   // the command may open a dialog
    m_window->runCommand(id, args);
    m_pause();
    return true;
}

bool ScriptApi::goTo(const QString& path)
{
    FilePane* p = m_window ? m_window->source() : nullptr;
    if (!p || !QFileInfo(clean(path)).isDir()) return false;
    p->goTo(clean(path));
    return true;
}

void ScriptApi::newTab(const QString& path) { if (m_window) m_window->newTab(clean(path)); }

int ScriptApi::select(const QStringList& items)
{
    FilePane* p = m_window ? m_window->source() : nullptr;
    if (!p) return 0;
    QSet<QString> want;
    for (const QString& s : items) want.insert(QDir::cleanPath(clean(s)));
    QAbstractItemModel* m = p->view()->model();
    QItemSelectionModel* sm = p->view()->selectionModel();
    sm->clearSelection();
    int n = 0;
    const QModelIndex root = p->view()->rootIndex();
    for (int r = 0; r < m->rowCount(root); ++r) {
        const QModelIndex i = m->index(r, 0, root);
        if (want.contains(QDir::cleanPath(p->path() + '/' + i.data().toString()))) {
            sm->select(i, QItemSelectionModel::Select | QItemSelectionModel::Rows);
            if (!n++) sm->setCurrentIndex(i, QItemSelectionModel::NoUpdate);
        }
    }
    return n;
}

void ScriptApi::refresh() { if (m_window) m_window->runCommand(QStringLiteral("nav.refresh"), {}); }

void ScriptApi::message(const QString& text) { if (m_window) m_window->showMessage(text); }

void ScriptApi::output(const QString& text, const QString& level)
{
    const QString lv = level.trimmed().toLower();
    const Messages::Level l = lv == QLatin1String("error") ? Messages::Level::Error
                            : (lv == QLatin1String("warning") || lv == QLatin1String("warn")) ? Messages::Level::Warning
                                                                                              : Messages::Level::Info;
    Messages::add(m_name + QStringLiteral(": ") + text, l);
}

void ScriptApi::showOutput() { FileLogWindow::showWindow(FileLogWindow::Output); }
void ScriptApi::clearOutput() { Messages::clear(); }

void ScriptApi::alert(const QString& text)
{
    m_pause();
    QMessageBox::information(m_window, QObject::tr("Script"), text);
    m_pause();
}

bool ScriptApi::confirm(const QString& text)
{
    m_pause();
    const bool yes = QMessageBox::question(m_window, QObject::tr("Script"), text) == QMessageBox::Yes;
    m_pause();
    return yes;
}

QJSValue ScriptApi::input(const QString& prompt, const QString& text)
{
    m_pause();
    bool ok = false;
    const QString v = QInputDialog::getText(m_window, QObject::tr("Script"), prompt, QLineEdit::Normal, text, &ok);
    m_pause();
    return ok ? QJSValue(v) : QJSValue(QJSValue::NullValue);
}

bool ScriptApi::exists(const QString& path) const { return QFileInfo::exists(clean(path)) || QFileInfo(clean(path)).isSymLink(); }
bool ScriptApi::isDir(const QString& path) const { return QFileInfo(clean(path)).isDir(); }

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

QStringList ScriptApi::list(const QString& dir) const
{
    return QDir(clean(dir)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
}

QJSValue ScriptApi::readText(const QString& path) const
{
    QFile f(clean(path));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QJSValue(QJSValue::NullValue);
    return QJSValue(QString::fromUtf8(f.readAll()));
}

bool ScriptApi::writeText(const QString& path, const QString& text)
{
    QSaveFile f(clean(path));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    f.write(text.toUtf8());
    return f.commit();
}

bool ScriptApi::mkdir(const QString& path) { return QDir().mkpath(clean(path)); }

bool ScriptApi::rename(const QString& path, const QString& newName)
{
    const QFileInfo fi(clean(path));
    const QString target = (newName.contains('/') || newName.contains('\\')) ? clean(newName) : fi.absolutePath() + '/' + newName;
    if (QFileInfo::exists(target) && QDir::cleanPath(target).compare(fi.absoluteFilePath(), Qt::CaseInsensitive) != 0) return false;
    return QDir().rename(fi.absoluteFilePath(), target);
}

static QStringList cleaned(const ScriptApi* api, const QStringList& l, const std::function<QString(const QString&)>& fn)
{
    Q_UNUSED(api);
    QStringList out;
    for (const QString& s : l) out << fn(s);
    return out;
}

void ScriptApi::copy(const QStringList& paths, const QString& destDir)
{
    auto fn = [this](const QString& s) { return clean(s); };
    JobQueue::instance().enqueue(new Job(Job::Copy, cleaned(this, paths, fn), clean(destDir)));
}

void ScriptApi::move(const QStringList& paths, const QString& destDir)
{
    auto fn = [this](const QString& s) { return clean(s); };
    JobQueue::instance().enqueue(new Job(Job::Move, cleaned(this, paths, fn), clean(destDir)));
}

void ScriptApi::trash(const QStringList& paths)
{
    auto fn = [this](const QString& s) { return clean(s); };
    JobQueue::instance().enqueue(new Job(Job::Delete, cleaned(this, paths, fn), {}, true));
}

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

bool ScriptApi::exec(const QString& program, const QStringList& args)
{
    const FilePane* p = m_window ? m_window->source() : nullptr;
    return QProcess::startDetached(program, args, p ? p->path() : QString());
}

QJSValue ScriptApi::execWait(const QString& program, const QStringList& args, int timeoutMs)
{
    m_pause();
    QProcess proc;
    if (const FilePane* p = m_window ? m_window->source() : nullptr) proc.setWorkingDirectory(p->path());
    proc.start(program, args);
    QJSValue o = m_engine->newObject();
    if (!proc.waitForStarted(5000)) {
        o.setProperty("exitCode", -1);
        o.setProperty("stdout", QString());
        o.setProperty("stderr", proc.errorString());
        m_pause();
        return o;
    }
    if (!proc.waitForFinished(timeoutMs)) { proc.kill(); proc.waitForFinished(1000); }
    o.setProperty("exitCode", proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : -1);
    o.setProperty("stdout", QString::fromLocal8Bit(proc.readAllStandardOutput()));
    o.setProperty("stderr", QString::fromLocal8Bit(proc.readAllStandardError()));
    m_pause();
    return o;
}
