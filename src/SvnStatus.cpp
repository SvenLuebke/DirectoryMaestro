#include "SvnStatus.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QXmlStreamReader>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace SvnStatus {

namespace {
constexpr int kMaxAgeMs = 10000;   // a folder's result is asked for again after this (when shown)
constexpr int kWcAgeMs = 60000;    // "is this folder in a working copy" is checked again after this
constexpr int kParallel = 2;       // svn processes at a time

struct Folder {
    QHash<QString, Entry> entries;   // key(path) -> entry
    QElapsedTimer age;               // since the last result
    bool pending = false;
    bool loaded = false;
};
struct WcFlag {
    bool inside = false;
    QElapsedTimer age;
};

QHash<QString, Folder> g_folders;   // key(folder) ->
QHash<QString, WcFlag> g_wc;
QStringList g_queue;                // folders waiting for a free process
int g_running = 0;
QString g_program;
bool g_programKnown = false;

QString key(const QString& path)
{
    const QString p = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
    return p.toLower();   // svn may report another case than the display uses
#else
    return p;
#endif
}

bool inWorkingCopy(const QString& folder)
{
    const QString k = key(folder);
    auto it = g_wc.find(k);
    if (it != g_wc.end() && it->age.isValid() && it->age.elapsed() < kWcAgeMs) return it->inside;
    bool inside = false;
    for (QDir d(folder);;) {
        if (QFileInfo(d.filePath(QStringLiteral(".svn"))).isDir()) { inside = true; break; }
        if (!d.cdUp()) break;
    }
    WcFlag& f = g_wc[k];
    f.inside = inside;
    f.age.start();
    return inside;
}

bool sameEntries(const QHash<QString, Entry>& a, const QHash<QString, Entry>& b)
{
    if (a.size() != b.size()) return false;
    for (auto it = a.begin(); it != a.end(); ++it) {
        const auto o = b.find(it.key());
        if (o == b.end()) return false;
        const Entry &x = it.value(), &y = o.value();
        if (x.item != y.item || x.propsModified != y.propsModified || x.revision != y.revision
            || x.lastRevision != y.lastRevision || x.author != y.author || x.date != y.date)
            return false;
    }
    return true;
}

QHash<QString, Entry> parse(const QByteArray& xml)
{
    QHash<QString, Entry> out;
    QXmlStreamReader r(xml);
    QString path;
    Entry e;
    bool inCommit = false;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isStartElement()) {
            const auto n = r.name();
            if (n == QLatin1String("entry")) {
                path = r.attributes().value(QLatin1String("path")).toString();
                e = Entry();
                inCommit = false;
            } else if (n == QLatin1String("wc-status")) {
                const auto a = r.attributes();
                e.item = a.value(QLatin1String("item")).toString();
                e.propsModified = a.value(QLatin1String("props")) == QLatin1String("modified");
                bool ok = false;
                const qint64 rev = a.value(QLatin1String("revision")).toLongLong(&ok);
                if (ok) e.revision = rev;
            } else if (n == QLatin1String("commit")) {
                inCommit = true;
                bool ok = false;
                const qint64 rev = r.attributes().value(QLatin1String("revision")).toLongLong(&ok);
                if (ok) e.lastRevision = rev;
            } else if (inCommit && n == QLatin1String("author")) {
                e.author = r.readElementText();
            } else if (inCommit && n == QLatin1String("date")) {
                QDateTime t = QDateTime::fromString(r.readElementText(), Qt::ISODateWithMs);
                if (t.isValid()) e.date = t.toLocalTime();
            }
        } else if (r.isEndElement()) {
            if (r.name() == QLatin1String("commit")) inCommit = false;
            else if (r.name() == QLatin1String("entry") && !path.isEmpty()) out.insert(key(path), e);
        }
    }
    return out;
}

void startNext();

void finished(const QString& folder, const QHash<QString, Entry>& entries)
{
    --g_running;
    Folder& f = g_folders[key(folder)];
    const bool changed = !f.loaded || !sameEntries(f.entries, entries);
    f.entries = entries;
    f.loaded = true;
    f.pending = false;
    f.age.start();
    if (changed) emit notifier()->changed(QDir::cleanPath(QDir::fromNativeSeparators(folder)));
    startNext();
}

void startNext()
{
    while (g_running < kParallel && !g_queue.isEmpty()) {
        const QString folder = g_queue.takeFirst();
        const QString exe = program();
        if (exe.isEmpty()) {   // no svn: nothing to ask (the columns stay empty)
            ++g_running;
            finished(folder, {});
            continue;
        }
        ++g_running;
        auto* p = new QProcess(QCoreApplication::instance());
#ifdef Q_OS_WIN
        p->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* a) { a->flags |= CREATE_NO_WINDOW; });
#endif
        p->setProgram(exe);
        p->setArguments({QStringLiteral("status"), QStringLiteral("--xml"), QStringLiteral("-v"), QStringLiteral("--depth"),
                         QStringLiteral("immediates"), QStringLiteral("--non-interactive"), QDir::toNativeSeparators(folder)});
        QObject::connect(p, &QProcess::finished, p, [p, folder](int, QProcess::ExitStatus) {
            const QByteArray out = p->readAllStandardOutput();
            p->deleteLater();
            finished(folder, parse(out));
        });
        QObject::connect(p, &QProcess::errorOccurred, p, [p, folder](QProcess::ProcessError err) {
            if (err != QProcess::FailedToStart) return;   // the others end in finished()
            p->deleteLater();
            finished(folder, {});
        });
        p->start();
    }
}

void ask(const QString& folder)
{
    Folder& f = g_folders[key(folder)];
    if (f.pending) return;
    f.pending = true;
    g_queue << folder;
    startNext();
}
} // namespace

Notifier* notifier()
{
    static Notifier* n = new Notifier;
    return n;
}

QString program()
{
    if (g_programKnown) return g_program;
    g_programKnown = true;
    g_program = QStandardPaths::findExecutable(QStringLiteral("svn"));
#ifdef Q_OS_WIN
    if (g_program.isEmpty()) {
        for (const QByteArray& var : {QByteArrayLiteral("ProgramFiles"), QByteArrayLiteral("ProgramW6432"), QByteArrayLiteral("ProgramFiles(x86)")}) {
            const QString base = qEnvironmentVariable(var.constData());
            if (base.isEmpty()) continue;
            const QString exe = QDir(base).filePath(QStringLiteral("TortoiseSVN/bin/svn.exe"));
            if (QFileInfo::exists(exe)) { g_program = exe; break; }
        }
    }
#endif
    return g_program;
}

void setProgram(const QString& exe)
{
    g_program = exe;
    g_programKnown = !exe.isEmpty();
    clear();
}

void clear()
{
    g_folders.clear();
    g_wc.clear();
    g_queue.clear();
}

bool lookup(const QString& path, Entry* out)
{
    const QString folder = QFileInfo(path).absolutePath();
    if (folder.isEmpty() || !inWorkingCopy(folder)) return false;
    Folder& f = g_folders[key(folder)];
    if (!f.pending && (!f.loaded || f.age.elapsed() > kMaxAgeMs)) ask(folder);
    const auto it = f.entries.constFind(key(path));
    if (it == f.entries.constEnd()) return false;
    if (out) *out = it.value();
    return true;
}

QString statusText(const Entry& e)
{
    const QString& s = e.item;
    if (s == QLatin1String("normal")) return e.propsModified ? QCoreApplication::translate("SvnStatus", "Properties modified") : QCoreApplication::translate("SvnStatus", "Normal");
    if (s == QLatin1String("modified")) return QCoreApplication::translate("SvnStatus", "Modified");
    if (s == QLatin1String("added")) return QCoreApplication::translate("SvnStatus", "Added");
    if (s == QLatin1String("deleted")) return QCoreApplication::translate("SvnStatus", "Deleted");
    if (s == QLatin1String("replaced")) return QCoreApplication::translate("SvnStatus", "Replaced");
    if (s == QLatin1String("conflicted")) return QCoreApplication::translate("SvnStatus", "Conflicted");
    if (s == QLatin1String("unversioned")) return QCoreApplication::translate("SvnStatus", "Unversioned");
    if (s == QLatin1String("missing")) return QCoreApplication::translate("SvnStatus", "Missing");
    if (s == QLatin1String("ignored")) return QCoreApplication::translate("SvnStatus", "Ignored");
    if (s == QLatin1String("external")) return QCoreApplication::translate("SvnStatus", "External");
    if (s == QLatin1String("obstructed")) return QCoreApplication::translate("SvnStatus", "Obstructed");
    if (s == QLatin1String("incomplete")) return QCoreApplication::translate("SvnStatus", "Incomplete");
    return s;
}

} // namespace SvnStatus
