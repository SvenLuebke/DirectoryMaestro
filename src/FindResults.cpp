#include "FindResults.h"
#include "Platform.h"
#include "Archive.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>

namespace FindResults {

namespace {
struct Set {
    QString title, root;
    QList<Remote::Entry> entries;
    bool finished = false;
};
QMutex g_lock;
QHash<QString, Set> g_sets;
int g_next = 1;
const QLatin1String kScheme("find:");
}

bool isResults(const QString& path) { return path.startsWith(kScheme); }

QString create(const QString& title, const QString& root)
{
    QMutexLocker lock(&g_lock);
    const QString url = kScheme + QString::number(g_next++);
    g_sets.insert(url, Set{title, root, {}, false});
    return url;
}

bool exists(const QString& url)
{
    QMutexLocker lock(&g_lock);
    return g_sets.contains(url);
}

QString title(const QString& url)
{
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).title;
}

QString root(const QString& url)
{
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).root;
}

QList<Remote::Entry> entries(const QString& url)
{
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).entries;
}

QStringList paths(const QString& url)
{
    QStringList out;
    for (const Remote::Entry& e : entries(url)) out << e.path;
    return out;
}

void append(const QString& url, const QList<Remote::Entry>& more)
{
    {
        QMutexLocker lock(&g_lock);
        auto it = g_sets.find(url);
        if (it == g_sets.end()) return;
        it->entries += more;
    }
    emit notifier()->appended(url);
}

void replace(const QString& url, const QList<Remote::Entry>& all)
{
    QMutexLocker lock(&g_lock);
    auto it = g_sets.find(url);
    if (it != g_sets.end()) it->entries = all;
}

void setFinished(const QString& url, bool done)
{
    {
        QMutexLocker lock(&g_lock);
        auto it = g_sets.find(url);
        if (it == g_sets.end()) return;
        it->finished = done;
    }
    if (done) emit notifier()->finished(url);
}

bool isFinished(const QString& url)
{
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).finished;
}

Remote::Entry entryFor(const QString& path, const QString& note)
{
    Remote::Entry e;
    const QFileInfo fi(path);
    if (!fi.exists() && !fi.isSymLink()) return e;
    e.name = fi.fileName();
    e.path = fi.absoluteFilePath();
    e.note = note;
    e.isDir = fi.isDir();
    e.isLink = fi.isSymLink();
    e.size = fi.isDir() ? 0 : fi.size();
    e.modified = fi.lastModified();
    e.accessed = fi.lastRead();
    e.created = fi.birthTime();
    e.attr = Platform::attributeString(fi);
    return e;
}

Notifier* notifier()
{
    static Notifier n;
    return &n;
}

} // namespace FindResults

QString FindResults::notAFolderMessage()
{
    return QCoreApplication::translate("FindResults", "Find results are not a folder: select an item to work in its folder, or choose a real folder");
}

// the tab title of find results ("Find: *.txt in D:\Projects") and Up from them, for Vfs
[[maybe_unused]] static const bool s_hooks = [] {
    Vfs::setResultsHooks(
        [](const QString& url) { return QCoreApplication::translate("FindResults", "Find: %1").arg(FindResults::title(url)); },
        [](const QString& url) { return FindResults::root(url); });
    return true;
}();

void FindResults::renamed(const QString& from, const QString& to)
{
    QStringList touched;
    {
        QMutexLocker lock(&g_lock);
        for (auto it = g_sets.begin(); it != g_sets.end(); ++it) {
            bool any = false;
            for (Remote::Entry& e : it->entries) {
                if (e.path == from) {
                    e.path = to;
                    e.name = QFileInfo(to).fileName();
                    any = true;
                } else if (e.path.startsWith(from + '/')) {   // inside a renamed folder
                    e.path = to + e.path.mid(from.size());
                    any = true;
                }
            }
            if (any) touched << it.key();
        }
    }
    for (const QString& url : std::as_const(touched)) emit notifier()->changed(url);
}
