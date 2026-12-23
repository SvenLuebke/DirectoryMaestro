// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FindResults.h"
#include "Platform.h"
#include "Archive.h"
#include "ToolbarBuilder.h"
#include "UtilsJson.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <functional>

namespace FindResults {

namespace {
struct Set {
    QString title, root;
    QList<Remote::Entry> entries;
    bool finished = false;
    bool entriesRead = true;   ///< false: read from its file without the entries yet (they come when asked for)
};
QMutex g_lock;
QHash<QString, Set> g_sets;
int g_next = 0;    ///< the number of the next set; 0: not known yet (one above the newest kept set)
int g_kept = 10;   ///< how many sets are kept in files (setKept)
const QLatin1String kScheme("find:");
}

/// Whether path is a set of find results ("find:<n>"). Example: FindResults::isResults("find:3") is true
bool isResults(const QString& path) { return path.startsWith(kScheme); }

/// The folder that keeps the finished sets, one file each: `<config>/findresults`.
QString folder() { return ToolbarBuilder::configDir() + QStringLiteral("/findresults"); }

/// The number of set url ("find:12" gives 12); 0 when url is none.
static int numberOf(const QString& url) { return isResults(url) ? url.mid(kScheme.size()).toInt() : 0; }

/// The file that keeps set url: `<config>/findresults/find-12.json`.
static QString fileOf(const QString& url) { return folder() + QStringLiteral("/find-%1.json").arg(numberOf(url)); }

/// The numbers of the sets kept in files, the newest (highest) first.
static QList<int> keptNumbers()
{
    QList<int> out;
    const QStringList files = QDir(folder()).entryList({QStringLiteral("find-*.json")}, QDir::Files);
    for (const QString& f : files)
        if (const int n = f.mid(5, f.size() - 10).toInt(); n > 0) out << n;   // "find-" <n> ".json"
    std::sort(out.begin(), out.end(), std::greater<int>());
    return out;
}

/// Deletes the files beyond the newest kept ones (every file when none are kept). The sets in memory stay
/// until Directory Maestro quits.
static void prune()
{
    int kept;
    {
        QMutexLocker lock(&g_lock);
        kept = g_kept;
    }
    const QList<int> numbers = keptNumbers();
    for (int i = kept; i < numbers.size(); ++i) QFile::remove(fileOf(kScheme + QString::number(numbers.at(i))));
}

/// Writes set url to its file, if it is finished and sets are kept, then deletes the files beyond the newest
/// kept ones. Each entry is its path and the matching line ("note"); size, dates and the like are read again
/// when the set is shown. Called when a search is over and when its entries change.
static void save(const QString& url)
{
    QJsonObject o;
    {
        QMutexLocker lock(&g_lock);
        const auto it = g_sets.constFind(url);
        if (g_kept <= 0 || it == g_sets.cend() || !it->finished || !it->entriesRead) return;
        QJsonArray entries;
        for (const Remote::Entry& e : it->entries) {
            QJsonObject j{{"path", e.path}};
            if (!e.note.isEmpty()) j["note"] = e.note;
            entries << j;
        }
        o = QJsonObject{{"title", it->title}, {"root", it->root}, {"entries", entries}};
    }
    UtilsJson::write(fileOf(url), o);
    prune();
}

/// Reads set url from its file into *s: what was searched and where, and with withEntries the entries too,
/// each file read now (entryFor; the ones gone are left out). False when the set is not kept.
static bool readSet(const QString& url, bool withEntries, Set* s)
{
    QJsonObject o;
    if (numberOf(url) <= 0 || !UtilsJson::read(fileOf(url), &o)) return false;
    s->title = o.value("title").toString();
    s->root = o.value("root").toString();
    s->finished = true;
    s->entriesRead = withEntries;
    if (withEntries)
        for (const QJsonValue& v : o.value("entries").toArray()) {
            const QJsonObject j = v.toObject();
            const Remote::Entry e = entryFor(j.value("path").toString(), j.value("note").toString());
            if (!e.name.isEmpty()) s->entries << e;
        }
    return true;
}

/// Makes sure set url is in memory: a set of an earlier run is read from its file (with its entries when
/// withEntries). The file is read outside the lock, as the results tab asks for the entries on a worker thread.
static void ensureRead(const QString& url, bool withEntries)
{
    {
        QMutexLocker lock(&g_lock);
        const auto it = g_sets.constFind(url);
        if (it != g_sets.cend() && (it->entriesRead || !withEntries)) return;
    }
    Set s;
    if (!readSet(url, withEntries, &s)) return;
    QMutexLocker lock(&g_lock);
    const auto it = g_sets.find(url);
    if (it == g_sets.end()) g_sets.insert(url, s);
    else if (withEntries && !it->entriesRead) *it = s;
}

/// A new, empty set for a search (title: what was searched, root: the folder searched); returns its address.
/// Its number follows the newest set kept from earlier runs. Example: `const QString url = FindResults::create("*.txt in D:/x", "D:/x")`
QString create(const QString& title, const QString& root)
{
    QMutexLocker lock(&g_lock);
    if (g_next == 0) {
        const QList<int> kept = keptNumbers();
        g_next = kept.isEmpty() ? 1 : kept.first() + 1;
    }
    const QString url = kScheme + QString::number(g_next++);
    g_sets.insert(url, Set{title, root, {}, false, true});
    return url;
}

/// Whether set url is there: made in this run, or kept in a file from an earlier one (not read for this).
bool exists(const QString& url)
{
    {
        QMutexLocker lock(&g_lock);
        if (g_sets.contains(url)) return true;
    }
    return numberOf(url) > 0 && QFileInfo::exists(fileOf(url));
}

/// What set url searched for (`*.txt in D:\Projects`); "" when it is not there.
QString title(const QString& url)
{
    ensureRead(url, false);
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).title;
}

/// The folder set url searched (Up goes there); "" when it is not there.
QString root(const QString& url)
{
    ensureRead(url, false);
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).root;
}

/// The entries of set url; a set kept from an earlier run is read from its file now (on a worker thread
/// when the results tab asks).
QList<Remote::Entry> entries(const QString& url)
{
    ensureRead(url, true);
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).entries;
}

/// The paths of the entries of set url.
QStringList paths(const QString& url)
{
    QStringList out;
    for (const Remote::Entry& e : entries(url)) out << e.path;
    return out;
}

/// Adds entries to set url while its search runs; emits appended.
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

/// Replaces the entries of set url (the results tab read them anew); a finished set is saved again.
void replace(const QString& url, const QList<Remote::Entry>& all)
{
    {
        QMutexLocker lock(&g_lock);
        auto it = g_sets.find(url);
        if (it == g_sets.end()) return;
        it->entries = all;
        it->entriesRead = true;
    }
    save(url);
}

/// Marks the search of set url as over (done) or running again; when over, the set is kept in its file
/// and finished is emitted.
void setFinished(const QString& url, bool done)
{
    {
        QMutexLocker lock(&g_lock);
        auto it = g_sets.find(url);
        if (it == g_sets.end()) return;
        it->finished = done;
    }
    if (!done) return;
    save(url);
    emit notifier()->finished(url);
}

/// Whether the search of set url is over (a set from an earlier run always is).
bool isFinished(const QString& url)
{
    ensureRead(url, false);
    QMutexLocker lock(&g_lock);
    return g_sets.value(url).finished;
}

/// How many sets are kept in files for after a restart: Preferences > Windows > Find, from
/// DisplayConfig::applyGlobal (0 to 100; 0: none, find results live until Directory Maestro quits).
/// Lowered: the files of the oldest ones are deleted now (otherwise nothing is read or written here).
void setKept(int count)
{
    bool fewer;
    {
        QMutexLocker lock(&g_lock);
        const int was = g_kept;
        g_kept = qBound(0, count, 100);
        fewer = g_kept < was;
    }
    if (fewer) prune();
}

/// How many sets are kept in files (setKept).
int kept()
{
    QMutexLocker lock(&g_lock);
    return g_kept;
}

/// Forgets every set in memory, as after a restart: the kept ones are read from their files again, and new
/// sets are numbered after them. For the tests.
void unloadAll()
{
    QMutexLocker lock(&g_lock);
    g_sets.clear();
    g_next = 0;
}

/// One result row: the file at path as it is now, with note (the matching line); an entry with an empty name
/// when it is gone. Example: FindResults::entryFor("D:/x/a.txt", "3: hello")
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

/// The object that tells about changes of the sets (appended, finished, changed).
Notifier* notifier()
{
    static Notifier n;
    return &n;
}

} // namespace FindResults

/// The message for commands that need a real folder while find results are shown.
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

/// An item was renamed from from to to: every set that holds it (or something inside it, for a folder)
/// follows; the kept ones are saved again, and changed is emitted for each.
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
    for (const QString& url : std::as_const(touched)) {
        save(url);
        emit notifier()->changed(url);
    }
}
