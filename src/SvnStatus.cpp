// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "SvnStatus.h"
#include "Async.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <iterator>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>
#endif

namespace SvnStatus {

namespace {
constexpr int kMaxAgeMs = 10000;   // a folder's result is asked for again after this (when shown)
constexpr int kShellAgeMs = 3000;  // ... when TortoiseSVN answered (its cache: no process runs)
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
enum ShellState { ShellUnknown, ShellYes, ShellNo };
ShellState g_shell = ShellUnknown;   // Windows: TortoiseSVN's column provider can be used
bool g_shellAllowed = true;          // tests: false = svn.exe only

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

#ifdef Q_OS_WIN
// TortoiseSVN's column provider (IColumnProvider, registered under Folder\shellex\ColumnHandlers), asked
// the way Directory Opus asks it. It answers from TortoiseSVN's status cache (TSVNCache), so no svn process
// runs. It gives the status, the revision of the last change and its author; not the working copy's
// revision or the date. It loads outside Explorer only while TortoiseSVN's setting "Show overlays and
// context menu only in explorer" is off.
const CLSID kTortoiseColumns = {0x30351349, 0x7b7d, 0x4fcc, {0x81, 0xb4, 0x1e, 0x39, 0x4c, 0xa2, 0x67, 0xeb}};
const GUID kTortoiseFmtid = {0x30351346, 0x7b7d, 0x4fcc, {0x81, 0xb4, 0x1e, 0x39, 0x4c, 0xa2, 0x67, 0xeb}};
enum { kPidLastRevision = 1, kPidAuthor = 8, kPidStatusNumber = 9 };

/// svn's word for a status number (svn_wc_status_kind, as "SVN Statusnumber" gives it); "" for none
QString itemOfStatus(long s)
{
    static const char* const words[] = {"", "", "unversioned", "normal", "added", "missing", "deleted", "replaced",
                                        "modified", "merged", "conflicted", "ignored", "obstructed", "external", "incomplete"};
    return s >= 0 && s < long(std::size(words)) ? QString::fromLatin1(words[s]) : QString();
}

struct ShellResult {
    bool available = false;   // the provider could be made (TortoiseSVN installed and allowed here)
    int items = 0;            // files and folders in the folder (asked or not)
    QHash<QString, Entry> entries;
};

/// The entries of a folder's items from TortoiseSVN's column provider; `available` false when it cannot be
/// made (then nothing was asked). Runs on a worker thread (Async::run in startNext).
ShellResult readShell(const QString& folder)
{
    thread_local const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    ShellResult r;
    IColumnProvider* cp = nullptr;
    if (!com || FAILED(CoCreateInstance(kTortoiseColumns, nullptr, CLSCTX_INPROC_SERVER, IID_IColumnProvider,
                                        reinterpret_cast<void**>(&cp))) || !cp)
        return r;
    r.available = true;
    SHCOLUMNINIT init{};
    wcsncpy_s(init.wszFolder, QDir::toNativeSeparators(folder).toStdWString().c_str(), _TRUNCATE);
    if (SUCCEEDED(cp->Initialize(&init))) {
        const QFileInfoList items = QDir(folder).entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
        r.items = int(items.size());
        for (const QFileInfo& fi : items) {
            SHCOLUMNDATA d{};
            d.dwFileAttributes = fi.isDir() ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
            wcsncpy_s(d.wszFile, QDir::toNativeSeparators(fi.absoluteFilePath()).toStdWString().c_str(), _TRUNCATE);
            wchar_t* dot = wcsrchr(d.wszFile, L'.');
            wchar_t* slash = wcsrchr(d.wszFile, L'\\');
            d.pwszExt = dot && (!slash || dot > slash) ? dot : d.wszFile + wcslen(d.wszFile);
            auto get = [&](DWORD pid, VARIANT* v) {
                SHCOLUMNID id{kTortoiseFmtid, pid};
                VariantInit(v);
                return cp->GetItemData(&id, &d, v) == S_OK;
            };
            VARIANT v;
            Entry e;
            if (get(kPidStatusNumber, &v) && v.vt == VT_I4) e.item = itemOfStatus(v.lVal);
            VariantClear(&v);
            if (e.item.isEmpty()) continue;   // not in a working copy
            if (get(kPidLastRevision, &v) && v.vt == VT_I4 && v.lVal > 0) e.lastRevision = v.lVal;
            VariantClear(&v);
            if (get(kPidAuthor, &v) && v.vt == VT_BSTR && v.bstrVal) e.author = QString::fromWCharArray(v.bstrVal);
            VariantClear(&v);
            r.entries.insert(key(fi.absoluteFilePath()), e);
        }
    }
    cp->Release();
    return r;
}
#endif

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

/// One "svn status" for a folder (counted in g_running already); finished() follows.
void runSvn(const QString& folder)
{
    const QString exe = program();
    if (exe.isEmpty()) {   // no svn: nothing to ask (the columns stay empty)
        finished(folder, {});
        return;
    }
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

/// Starts the folders waiting, kParallel at a time: on Windows from TortoiseSVN (on a worker thread)
/// while it can be used, else (and on the other systems) with svn.
void startNext()
{
    while (g_running < kParallel && !g_queue.isEmpty()) {
        const QString folder = g_queue.takeFirst();
        ++g_running;
#ifdef Q_OS_WIN
        if (g_shellAllowed && g_shell != ShellNo) {
            Async::run(notifier(), [folder] { return readShell(folder); }, [folder](ShellResult r) {
                if (!r.available) {   // not installed, or only for Explorer: svn instead, from now on
                    g_shell = ShellNo;
                    runSvn(folder);
                    return;
                }
                g_shell = ShellYes;
                // no item of a working copy folder with a last revision: TortoiseSVN's status cache is off or not
                // running (e.g. in a service session; it then gives nothing, or "normal" for every item, new ones
                // too, without revision and author), so svn answers for this folder
                bool known = false;
                for (const Entry& e : std::as_const(r.entries)) known = known || e.lastRevision > 0;
                if (!known && r.items > 0) { runSvn(folder); return; }
                finished(folder, r.entries);
            });
            continue;
        }
#endif
        runSvn(folder);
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

/// Where the SVN columns come from now: "TortoiseSVN" (Windows, its column provider answered), "svn"
/// (svn.exe / svn), or "" (neither). Before the first answer on Windows: "svn" if there is one.
QString source()
{
#ifdef Q_OS_WIN
    if (g_shellAllowed && g_shell == ShellYes) return QStringLiteral("TortoiseSVN");
#endif
    return program().isEmpty() ? QString() : QStringLiteral("svn");
}

/// Tests: false asks svn only, also on Windows; true (the default) tries TortoiseSVN first again.
/// Forgets every result.
void setShellAllowed(bool on)
{
    g_shellAllowed = on;
    g_shell = ShellUnknown;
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
    if (!f.pending && (!f.loaded || f.age.elapsed() > (source() == QLatin1String("TortoiseSVN") ? kShellAgeMs : kMaxAgeMs))) ask(folder);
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
