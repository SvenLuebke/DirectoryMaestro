// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Job.h"
#include <atomic>
#include "FileLog.h"
#include "Archive.h"
#include "Platform.h"
#include "Sftp.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <chrono>
#include <filesystem>
#include <thread>
#include <vector>
#include <system_error>

// std::filesystem instead of POSIX calls: symlinks, rename and timestamps work the same on Linux and Windows.
namespace fs = std::filesystem;

static fs::path toFs(const QString& s)
{
#ifdef Q_OS_WIN
    return fs::path(s.toStdWString());
#else
    return fs::path(QFile::encodeName(s).toStdString());
#endif
}

static QString msg(const std::error_code& ec) { return QString::fromLocal8Bit(ec.message().c_str()); }

// A real symbolic link. (QFileInfo::isSymLink() is also true for .lnk shortcut files on Windows,
// but those are ordinary files and must be copied as such.)
static bool isSymlink(const QString& p)
{
    std::error_code ec;
    return fs::is_symlink(toFs(p), ec);
}

struct Job::Node {
    bool exists = false, isDir = false, isLink = false;
    qint64 size = 0;
    QDateTime modified;
    uint perms = 0;
};

Job::Job(Type type, const QStringList& sources, const QString& destDir, bool toTrash, QObject* parent)
    : QObject(parent), m_type(type), m_sources(sources), m_dest(destDir), m_toTrash(toTrash)
{
    // "D:/a/sub/" would have no name: the folder's contents would land in the target and the folder
    // itself be removed by a move. Local paths are taken cleaned (sftp:// and archive paths as they are).
    for (QString& s : m_sources)
        if (!Vfs::isVirtual(s)) s = QDir::cleanPath(s);
}

/// The job's items in a few words: the name of the only one, else their number ("3 items").
/// Used by title() and route().
QString Job::itemsText() const
{
    return m_sources.size() == 1 ? Vfs::fileName(m_sources.first()) : tr("%n item(s)", nullptr, m_sources.size());
}

/// The target folder as shown: native separators for a local one, a remote path as it is.
QString Job::destText() const
{
    return Vfs::shownPath(m_dest);
}

/// A Delete job that moves to the trash (remote items cannot go there: they are deleted).
bool Job::trashes() const
{
    return m_type == Delete && m_toTrash && !Remote::isRemote(m_sources.value(0));
}

/// The job in one line, for tooltips and messages. Example: "Copy 3 items → `D:\Backup`", "Trash notes.txt"
QString Job::title() const
{
    switch (m_type) {
    case Copy:   return tr("Copy %1 \u2192 %2").arg(itemsText(), destText());
    case Move:   return tr("Move %1 \u2192 %2").arg(itemsText(), destText());
    case Delete: return (trashes() ? tr("Trash %1") : tr("Delete %1")).arg(itemsText());
    }
    return {};
}

/// What the job does, in one word: the first column of the job queue (JobRow).
QString Job::verb() const
{
    return verb(m_type, trashes());
}

/// The word for a kind of job: "Copy", "Move", "Trash" (Delete to the trash) or "Delete". Also measured by
/// JobRow::verbWidth. Example: Job::verb(Job::Delete, true) == "Trash"
QString Job::verb(Type type, bool trash)
{
    switch (type) {
    case Copy:   return tr("Copy");
    case Move:   return tr("Move");
    case Delete: return trash ? tr("Trash") : tr("Delete");
    }
    return {};
}

/// What is worked on now and where it goes: the file being worked on (currentShort), or the job's items when
/// there is none, then an arrow and the target folder (none for Delete). The job queue's second column (JobRow).
/// Example: "Photos\\2024\\img.jpg → `D:\Backup`"
QString Job::route() const
{
    const QString now = currentShort();
    const QString what = now.isEmpty() ? itemsText() : now;
    return m_type == Delete ? what : what + QStringLiteral(" \u2192 ") + destText();
}

QString Job::currentFile() const { QMutexLocker l(&m_mutex); return m_current; }

/// The file being worked on, without what title() says already: its path below the folder the job's items are
/// in (a copied folder "Photos": `Photos\2024\img.jpg`), and empty while it is the job's only item (its name is
/// in the title). Shown beside the title in the job queue (JobRow).
/// Example: copying `C:\a\Photos`, now at `C:\a\Photos\2024\img.jpg`: `Photos\2024\img.jpg`
QString Job::currentShort() const
{
    const QString cur = currentFile();
    if (cur.isEmpty() || (m_sources.size() == 1 && cur == m_sources.first())) return {};
    for (const QString& src : m_sources) {   // below one of the items: from that item's name on
        const QString parent = Vfs::parentOf(src);
        if (cur == src || (cur.startsWith(src) && (cur.at(src.size()) == u'/' || cur.at(src.size()) == u'\\'))) {
            const QString rel = cur.mid(parent.size()).remove(0, parent.endsWith(u'/') || parent.endsWith(u'\\') ? 0 : 1);
            return Remote::isRemote(cur) ? rel : QDir::toNativeSeparators(rel);
        }
    }
    return Remote::isRemote(cur) ? Vfs::fileName(cur) : QFileInfo(cur).fileName();
}
QStringList Job::errors() const { QMutexLocker l(&m_mutex); return m_errors; }

qint64 Job::fileDone() const
{
    const qint64 size = m_fileSize.load();
    return qBound<qint64>(0, m_done.load() - m_fileStart.load(), size);
}

void Job::beginFile(qint64 size)
{
    m_fileSize = 0;   // never a moment with the old start and the new size
    m_fileStart = m_done.load();
    m_fileSize = qMax<qint64>(0, size);
    touch();
}

void Job::setCurrent(const QString& p)
{
    { QMutexLocker l(&m_mutex); m_current = p; }
    touch();
}

void Job::fail(const QString& path, const QString& message)
{
    { QMutexLocker l(&m_mutex); m_errors << path + QStringLiteral(": ") + message; }
    touch(true);
}

void Job::touch(bool force)
{
    if (force || m_timer.elapsed() > 80) {
        m_timer.restart();
        emit changed();
    }
}

static bool lexists(const QString& p) { return QFileInfo(p).exists() || isSymlink(p); }

// Removes a file or link; read-only files (a Windows classic) are made writable first.
// Returns false if nothing was removed - including "it was not there", which is worth reporting.
static bool removeLeaf(const QString& p)
{
    std::error_code ec;
    if (fs::remove(toFs(p), ec) && !ec) return true;
    if (!ec) return false;   // no error, but nothing to remove
    QFile::setPermissions(p, QFile::permissions(p) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
    ec.clear();
    return fs::remove(toFs(p), ec) && !ec;
}

static void copyTimes(const QString& from, const QString& to)
{
    std::error_code ec;
    const auto t = fs::last_write_time(toFs(from), ec);
    if (!ec) fs::last_write_time(toFs(to), t, ec);   // best effort
}

// ---------------------------------------------------------------- scanning

qint64 Job::entrySize(const QString& path) const
{
    if (isSymlink(path)) return 0;
    const QFileInfo fi(path);
    if (!fi.isDir()) return fi.size();
    qint64 sum = 0;
    const auto list = QDir(path).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& e : list) {
        if (m_cancel) break;
        sum += entrySize(e.absoluteFilePath());
    }
    return sum;
}

/// How many entries deleting `path` removes: itself and everything below it (collectTree). The total of a
/// Delete job.
qint64 Job::entryCount(const QString& path) const
{
    QStringList leaves, folders;
    collectTree(path, &leaves, &folders);
    return leaves.size() + folders.size();
}

/// Everything deleting `path` removes, in an order it can be removed in: *leaves gets the files and links
/// (a link to a folder is removed itself, never followed), *folders the folders, each after the folders
/// inside it, `path` itself last. A file or link `path` is the one leaf. Stops early when the job is cancelled.
/// Used by entryCount and removeTree, so the count and the deletion follow the same rule.
void Job::collectTree(const QString& path, QStringList* leaves, QStringList* folders) const
{
    if (!QFileInfo(path).isDir() || isSymlink(path)) { leaves->append(path); return; }
    const auto list = QDir(path).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& e : list) {
        if (m_cancel) break;
        collectTree(e.absoluteFilePath(), leaves, folders);
    }
    folders->append(path);
}

// ---------------------------------------------------------------- conflicts

Job::Act Job::handleConflict(const QString& src, QString& dst)
{
    const Act a = decideConflict(src, dst);
    return a;
}

static std::atomic<bool> s_trashOverwritten{false};
void Job::setTrashOverwritten(bool on) { s_trashOverwritten = on; }
bool Job::trashOverwritten() { return s_trashOverwritten; }

/// The built-in pattern for the name of a copy: "Report (copy).txt", then "Report (copy 2).txt", ...
/// See copyName for what the pattern may hold.
QString Job::defaultCopyPattern() { return QStringLiteral("{name} (copy[ {n}])"); }

/// A copy-name pattern made safe to use: trimmed, without characters a file name cannot hold
/// (slash, backslash, colon, asterisk, question mark, double quote, angle brackets, bar). Without `{name}`
/// it is the built-in pattern; without `{n}` it gets `[ ({n})]`, so that every further copy still gets a
/// name of its own. Used by setCopyPattern and the Preferences.
/// Example: normalizeCopyPattern("Copy of {name}") == "Copy of {name}[ ({n})]"
QString Job::normalizeCopyPattern(const QString& pattern)
{
    static const QRegularExpression bad(QStringLiteral("[/\\\\:*?\"<>|]"));
    QString p = pattern;
    p.remove(bad);
    p = p.trimmed();
    if (!p.contains(QLatin1String("{name}"))) return defaultCopyPattern();
    if (!p.contains(QLatin1String("{n}"))) p += QStringLiteral("[ ({n})]");
    return p;
}

static QMutex s_copyPatternMutex;
static QString s_copyPattern;   // "" = the built-in one (guarded by s_copyPatternMutex: jobs read it)

/// Sets the pattern every job names its copies with (DisplayConfig::applyGlobal, from
/// Preferences > Jobs and Log). "" or a pattern without `{name}` means the built-in one.
void Job::setCopyPattern(const QString& pattern)
{
    QMutexLocker l(&s_copyPatternMutex);
    s_copyPattern = normalizeCopyPattern(pattern);
}

/// The pattern in use (normalized); thread-safe.
QString Job::copyPattern()
{
    QMutexLocker l(&s_copyPatternMutex);
    return s_copyPattern.isEmpty() ? defaultCopyPattern() : s_copyPattern;
}

/// The n-th candidate name (n from 1) for a copy of `name`. In the pattern, `{name}` is the name without
/// its extension (a folder keeps its whole name), `{n}` the number, and a part in `[...]` is left out for
/// the first copy. A file's extension comes last, after the pattern. Used by uniqueAny and the Preferences.
/// Example: copyName("{name} - Copy[ ({n})]", "a.txt", false, 2) == "a - Copy (2).txt"
QString Job::copyName(const QString& pattern, const QString& name, bool isDir, int n)
{
    static const QRegularExpression optional(QStringLiteral("\\[([^\\]]*)\\]"));
    const int dot = isDir ? -1 : name.lastIndexOf('.');
    QString out = normalizeCopyPattern(pattern);
    out.replace(optional, n > 1 ? QStringLiteral("\\1") : QString());
    out.replace(QLatin1String("{n}"), QString::number(n));   // before {name}: a name may hold "{n}"
    out.replace(QLatin1String("{name}"), dot > 0 ? name.left(dot) : name);
    return out + (dot > 0 ? name.mid(dot) : QString());
}

Job::Act Job::decideConflict(const QString& src, QString& dst)
{
    const bool remote = Remote::isRemote(src) || Remote::isRemote(dst);
    if (remote ? !node(dst).exists : !lexists(dst)) return Act::Proceed;
    const QString wanted = dst;
    struct Note {   // what happened to the target, for Undo
        Job* j; const QString& wanted; QString& dst;
        ~Note() { if (dst != wanted) j->m_finalDst.insert(wanted, dst); else j->m_overwrote.insert(wanted); }
    } note{this, wanted, dst};

    // Copying something onto itself (same folder): silently keep both.
    if (remote ? src == dst : Platform::pathsEqual(QFileInfo(src).absoluteFilePath(), QFileInfo(dst).absoluteFilePath())) {
        dst = uniqueAny(dst);
        return Act::Proceed;
    }

    const Act a = resolveConflict(src, dst);
    // Undo: a file about to be overwritten goes to the trash first (Preferences > Undo), from where
    // Undo brings it back. Folders are merged, not replaced: their files come here one by one.
    if (a == Act::Proceed && dst == wanted && !remote && s_trashOverwritten && !Archive::isInside(dst)) {
        const QFileInfo fi(dst);
        if (fi.isFile() && !fi.isSymLink()) {
            QString inTrash;
            if (QFile::moveToTrash(dst, &inTrash)) {
                QMutexLocker l(&m_mutex);
                m_overwriteTrash.insert(dst, inTrash);
            }
        }
    }
    return a;
}

Job::Act Job::resolveConflict(const QString& src, QString& dst)
{
    int decision = m_sticky;
    if (decision < 0) decision = m_resolver ? m_resolver(src, dst) : Skip;
    switch (decision) {
    case OverwriteAll: m_sticky = Overwrite; return Act::Proceed;
    case Overwrite:    return Act::Proceed;
    case SkipAll:      m_sticky = Skip; return Act::Skip;
    case Skip:         return Act::Skip;
    case KeepBothAll:  m_sticky = KeepBoth; [[fallthrough]];
    case KeepBoth:     dst = uniqueAny(dst); return Act::Proceed;
    case OverwriteNewerAll: m_sticky = OverwriteNewer; [[fallthrough]];
    case OverwriteNewer: {
        const QDateTime s = modifiedOf(src), d = modifiedOf(dst);
        // newer by more than 2 s (FAT and some servers keep times in 2 s steps)
        return isNewer(s, d) ? Act::Proceed : Act::Skip;
    }
    default:           m_cancel = true; return Act::Abort;
    }
}

/// True when the time `a` is later than `b` by more than 2 s: FAT drives and some servers keep times in 2 s
/// steps, so closer times count as the same. Invalid times are never newer. Used by "Overwrite if newer" and
/// FolderCompare, so both call the same files newer.
bool Job::isNewer(const QDateTime& a, const QDateTime& b)
{
    return a.isValid() && b.isValid() && b.msecsTo(a) > 2000;
}

/// The folders this job changes or takes from: the destination, the folders of the sources and (setTargets)
/// the folders of the targets. A file display showing one of them reads it again when the job ends (FilePane).
QSet<QString> Job::touchedFolders() const
{
    QSet<QString> dirs{m_dest};
    for (const QString& s : m_sources) dirs.insert(Vfs::parentOf(s));
    for (const QString& t : m_targets) dirs.insert(Vfs::parentOf(t));
    return dirs;
}

QDateTime Job::modifiedOf(const QString& path)
{
    QString arc, inner;
    if (Archive::split(path, &arc, &inner) && !inner.isEmpty()) {
        QList<Archive::Item> items;
        QString err;
        if (Archive::items(arc, inner, &items, &err) && !items.isEmpty()) return items.first().modified;
        return {};
    }
    if (Remote::isRemote(path)) return node(path).modified;
    return QFileInfo(path).lastModified();
}

// ---------------------------------------------------------------- copy

Job::Res Job::copyEntry(const QString& src, const QString& dst)
{
    if (m_cancel) return Res::Cancelled;
    setCurrent(src);
    if (isSymlink(src)) return copySymlink(src, dst);
    if (QFileInfo(src).isDir()) return copyDir(src, dst);
    return copyFile(src, dst);
}

Job::Res Job::copySymlink(const QString& src, QString dst)
{
    std::error_code ec;
    const fs::path target = fs::read_symlink(toFs(src), ec);
    if (ec) { fail(src, msg(ec)); return Res::Partial; }

    switch (handleConflict(src, dst)) {
    case Act::Abort: return Res::Cancelled;
    case Act::Skip:  return Res::Partial;
    case Act::Proceed: break;
    }
    if (lexists(dst) && !removeLeaf(dst)) { fail(dst, tr("cannot replace existing item")); return Res::Partial; }

    // Windows distinguishes links to files and links to folders.
    if (QFileInfo(src).isDir()) fs::create_directory_symlink(target, toFs(dst), ec);
    else fs::create_symlink(target, toFs(dst), ec);
    if (ec) { fail(dst, msg(ec)); return Res::Partial; }
    return Res::Ok;
}

Job::Res Job::copyFile(const QString& src, QString dst)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) { fail(src, in.errorString()); addDone(in.size()); return Res::Partial; }
    const qint64 size = in.size();
    beginFile(size);

    switch (handleConflict(src, dst)) {
    case Act::Abort: return Res::Cancelled;
    case Act::Skip:  addDone(size); return Res::Partial;
    case Act::Proceed: break;
    }
    if (QFileInfo(dst).isDir() && !isSymlink(dst)) {
        fail(dst, tr("a folder with this name exists"));
        addDone(size);
        return Res::Partial;
    }
    if (isSymlink(dst)) removeLeaf(dst);   // never write through a link

    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        // an existing read-only target: make it writable once and retry
        if (QFileInfo::exists(dst)) {
            QFile::setPermissions(dst, QFile::permissions(dst) | QFileDevice::WriteOwner | QFileDevice::WriteUser);
            (void)out.open(QIODevice::WriteOnly | QIODevice::Truncate);   // checked by isOpen() below
        }
        if (!out.isOpen()) {
            fail(dst, out.errorString());
            addDone(size);
            return Res::Partial;
        }
    }

    QByteArray buf(1 << 20, Qt::Uninitialized);
    while (!in.atEnd()) {
        if (m_cancel) { out.close(); QFile::remove(dst); return Res::Cancelled; }
        const qint64 n = in.read(buf.data(), buf.size());
        if (n < 0) { fail(src, in.errorString()); out.close(); QFile::remove(dst); return Res::Partial; }
        if (out.write(buf.constData(), n) != n) {
            fail(dst, out.errorString());
            out.close();
            QFile::remove(dst);
            return Res::Partial;
        }
        addDone(n);
    }
    // Flush first: buffered data written at close() would otherwise bump the mtime again.
    if (!out.flush()) { fail(dst, out.errorString()); out.close(); QFile::remove(dst); return Res::Partial; }
    out.setFileTime(in.fileTime(QFileDevice::FileModificationTime), QFileDevice::FileModificationTime);
    out.setPermissions(in.permissions());
    out.close();
    return Res::Ok;
}

Job::Res Job::copyDir(const QString& src, QString dst)
{
    const QFileInfo si(src);
    // copied into the folder it is in: a copy with a new name (decideConflict), like a file
    if (Platform::pathsEqual(si.absoluteFilePath(), QFileInfo(dst).absoluteFilePath())
        && decideConflict(src, dst) != Act::Proceed)
        return Res::Partial;
    if (Platform::pathsEqual(si.absoluteFilePath(), QFileInfo(dst).absoluteFilePath())
        || Platform::isInside(QFileInfo(dst).absoluteFilePath(), si.absoluteFilePath())) {
        fail(src, tr("cannot copy a folder into itself"));
        return Res::Partial;
    }
    if (lexists(dst)) {
        if (!QFileInfo(dst).isDir() || isSymlink(dst)) { fail(dst, tr("exists and is not a folder")); return Res::Partial; }
        // existing folder: merge
    } else if (!QDir().mkdir(dst)) {
        fail(dst, tr("cannot create folder"));
        return Res::Partial;
    }

    Res result = Res::Ok;
    const auto list = QDir(src).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& e : list) {
        const Res r = copyEntry(e.absoluteFilePath(), dst + '/' + e.fileName());
        if (r == Res::Cancelled) return r;
        if (r == Res::Partial) result = Res::Partial;
    }
    QFile::setPermissions(dst, si.permissions());
    copyTimes(src, dst);
    return result;
}

// ---------------------------------------------------------------- move

Job::Res Job::moveEntry(const QString& src, const QString& dst)
{
    if (m_cancel) return Res::Cancelled;
    setCurrent(src);
    const QFileInfo si(src);
    if (Platform::pathsEqual(si.absoluteFilePath(), QFileInfo(dst).absoluteFilePath())) return Res::Ok;

    // Fast path: same filesystem and nothing in the way.
    if (!lexists(dst)) {
        const qint64 size = entrySize(src);
        beginFile(0);   // a rename: no bytes to follow
        std::error_code ec;
        fs::rename(toFs(src), toFs(dst), ec);
        if (!ec) {
            addDone(size);
            return Res::Ok;
        }
    }

    if (si.isDir() && !isSymlink(src)) {
        // Move item by item so that a partial failure never loses data.
        if (Platform::isInside(QFileInfo(dst).absoluteFilePath(), si.absoluteFilePath())) {
            fail(src, tr("cannot move a folder into itself"));
            return Res::Partial;
        }
        if (lexists(dst)) {
            if (!QFileInfo(dst).isDir() || isSymlink(dst)) { fail(dst, tr("exists and is not a folder")); return Res::Partial; }
        } else if (!QDir().mkdir(dst)) {
            fail(dst, tr("cannot create folder"));
            return Res::Partial;
        }
        Res result = Res::Ok;
        const auto list = QDir(src).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        for (const QFileInfo& e : list) {
            const Res r = moveEntry(e.absoluteFilePath(), dst + '/' + e.fileName());
            if (r == Res::Cancelled) return r;
            if (r == Res::Partial) result = Res::Partial;
        }
        if (result == Res::Ok) {
            QFile::setPermissions(dst, si.permissions());
            copyTimes(src, dst);
            if (!QDir().rmdir(src)) { fail(src, tr("could not remove source folder")); result = Res::Partial; }
        }
        return result;
    }

    // File or symlink across filesystems (or onto an existing target): copy, then delete.
    const Res r = copyEntry(src, dst);
    if (r == Res::Ok && !removeLeaf(src)) {
        fail(src, tr("copied, but could not remove the source"));
        return Res::Partial;
    }
    return r;
}

// ---------------------------------------------------------------- delete

/// Deletes `path` for good, with everything below it (collectTree). Windows has no call that removes a
/// folder with its contents: every file is deleted on its own, and a file system filter (a virus scanner)
/// can make each one take milliseconds. Several threads delete the files at once, which overlaps those
/// waits (measured: 723 files in 0.8 s instead of 4.7 s); the folders follow, inner ones first. This thread
/// reports the progress and the errors. Returns whether everything was removed.
bool Job::removeTree(const QString& path)
{
    if (m_cancel) return false;
    setCurrent(path);
    QStringList leaves, folders;
    collectTree(path, &leaves, &folders);
    if (m_cancel) return false;

    std::atomic<qsizetype> next{0};
    std::atomic<qint64> removed{0};
    QStringList failed;   // guarded by failMutex
    QMutex failMutex;
    auto work = [&] {
        for (qsizetype i; !m_cancel && (i = next++) < leaves.size();) {
            if (!removeLeaf(leaves.at(i))) { QMutexLocker l(&failMutex); failed << leaves.at(i); }
            ++removed;
        }
    };
    const int helpers = leaves.size() < 16 ? 0 : 8;   // 8 at once (more were not faster); this one reports
    std::vector<std::thread> pool;
    for (int i = 0; i < helpers; ++i) pool.emplace_back(work);
    if (helpers == 0) work();
    else {
        qint64 reported = 0;
        while (removed < leaves.size() && !m_cancel) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            const qint64 now = removed;
            addDone(now - reported);
            reported = now;
            if (now < leaves.size()) setCurrent(leaves.at(now));
        }
        for (std::thread& t : pool) t.join();
        removed -= reported;   // what is not reported yet
    }
    addDone(removed);
    for (const QString& f : std::as_const(failed)) fail(f, tr("could not delete"));
    if (m_cancel) return false;

    bool ok = failed.isEmpty();
    for (const QString& d : std::as_const(folders)) {
        if (m_cancel) return false;
        if (!QDir().rmdir(d)) {
            if (failed.isEmpty() || QDir(d).isEmpty()) fail(d, tr("could not remove folder"));   // not just left over
            ok = false;
        }
        addDone(1);
    }
    return ok;
}

void Job::deleteEntry(const QString& path)
{
    if (m_toTrash) {
        setCurrent(path);
        QString inTrash;
        if (!QFile::moveToTrash(path, &inTrash)) fail(path, tr("could not move to trash"));
        else {
            QMutexLocker l(&m_mutex);
            m_trashed.append({path, inTrash});
        }
        addDone(1);
    } else {
        removeTree(path);
    }
}

// ---------------------------------------------------------------- driver

// One line in the file action log for each item that was asked for.
void Job::logItem(const QString& action, const QString& src, const QString& dst, Res r, int errorsBefore)
{
    const QStringList errs = errors().mid(errorsBefore);
    QString result = QStringLiteral("ok"), message;
    if (r == Res::Cancelled || (m_cancel && r != Res::Ok)) {
        result = QStringLiteral("cancelled");
    } else if (!errs.isEmpty()) {
        // something of it arrived (or went): partly done, else failed
        const bool local = !Remote::isRemote(src) && !Remote::isRemote(m_dest);
        const bool some = local && (m_type == Delete ? !QFileInfo::exists(src) && !isSymlink(src)
                                                     : QFileInfo::exists(dst) && QFileInfo(dst).isDir());
        result = some ? QStringLiteral("partial") : QStringLiteral("failed");
        message = errs.first();
        if (message.startsWith(src + QStringLiteral(": "))) message = message.mid(src.size() + 2);
        if (errs.size() > 1) message += QStringLiteral(" (+%1)").arg(errs.size() - 1);
    } else if (r == Res::Partial) {
        result = QStringLiteral("skipped");
    }
    FileLog::add(action, src, dst, result, message);
    QMutexLocker l(&m_mutex);
    if (result == QLatin1String("ok") && m_type != Delete && !dst.isEmpty()
        && (!m_overwrote.contains(dst) || m_overwriteTrash.contains(dst))) {
        m_doneItems.append({src, m_finalDst.value(dst, dst)});
    }
}

QList<QPair<QString, QString>> Job::doneItems() const
{
    QMutexLocker l(&m_mutex);
    return m_doneItems;
}

QList<QPair<QString, QString>> Job::trashedItems() const
{
    QMutexLocker l(&m_mutex);
    return m_trashed;
}

QList<QPair<QString, QString>> Job::overwrittenToTrash() const
{
    QMutexLocker l(&m_mutex);
    QList<QPair<QString, QString>> out;
    for (auto it = m_overwriteTrash.cbegin(); it != m_overwriteTrash.cend(); ++it) out << qMakePair(it.key(), it.value());
    return out;
}

void Job::run(const Resolver& resolver)
{
    m_resolver = resolver;
    m_timer.start();
    setState(Scanning);

    // Archives are read-only: nothing goes into one, nothing is deleted from one.
    const bool destInArchive = m_type != Delete && Archive::isInside(m_dest);
    qint64 total = 0;
    bool many = m_sources.size() > 1;   // more than one file: a second bar for the whole job
    for (const QString& s : std::as_const(m_sources)) {
        if (m_cancel) break;
        QString arc, inner;
        if (Archive::split(s, &arc, &inner) && !inner.isEmpty()) {
            QList<Archive::Item> items;
            QString err;
            if (m_type != Delete && !destInArchive && Archive::items(arc, inner, &items, &err)) {
                for (const Archive::Item& it : std::as_const(items)) total += it.size;
                many |= items.size() > 1;
            }
            continue;
        }
        if (Remote::isRemote(s)) {
            total += m_type == Delete ? rCount(s) : rSize(s);
            many = many || (m_type != Delete && node(s).isDir);
        } else if (m_type == Delete) total += m_toTrash ? 1 : entryCount(s);
        else {
            total += entrySize(s);
            many = many || (QFileInfo(s).isDir() && !isSymlink(s));
        }
    }
    m_total = total;
    m_many = many;

    if (!m_cancel) {
        setState(Running);
        const QString action = m_type == Copy ? QStringLiteral("copy") : m_type == Move ? QStringLiteral("move")
                             : (m_toTrash ? QStringLiteral("trash") : QStringLiteral("delete"));
        for (qsizetype n = 0; n < m_sources.size(); ++n) {
            const QString& s = m_sources.at(n);
            if (m_cancel) break;
            const int errorsBefore = int(errors().size());
            QString arc, inner;
            const bool fromArchive = Archive::split(s, &arc, &inner) && !inner.isEmpty();
            const bool remote = !fromArchive && (Remote::isRemote(s) || Remote::isRemote(m_dest));
            const QString name = fromArchive ? Vfs::fileName(s) : Remote::isRemote(s) ? Remote::fileName(s) : QFileInfo(s).fileName();
            const QString dst = m_type == Delete ? QString()
                              : n < m_targets.size() ? m_targets.at(n)
                              : Remote::isRemote(m_dest) ? Remote::join(m_dest, name) : m_dest + '/' + name;
            Res r = Res::Ok;
            if (destInArchive || (fromArchive && m_type == Delete)) {
                fail(s, Archive::readOnlyMessage());
                r = Res::Partial;
            } else if (fromArchive) {   // copied out; "move" copies too, the archive stays as it is
                r = aCopyEntry(s, arc, inner, dst);
            } else if (remote) {
                switch (m_type) {
                case Copy:   r = rCopyEntry(s, dst); break;
                case Move:   r = rMoveEntry(s, dst); break;
                case Delete: rRemoveTree(s); break;   // a server has no trash: deleted for good
                }
            } else {
                switch (m_type) {
                case Copy:   r = copyEntry(s, dst); break;
                case Move:   r = moveEntry(s, dst); break;
                case Delete: deleteEntry(s); break;
                }
            }
            logItem(remote && m_type == Delete ? QStringLiteral("delete") : action, s, dst, r, errorsBefore);
        }
    }

    m_conns.clear();   // disconnects
    setState(m_cancel ? Cancelled : (errors().isEmpty() ? Done : Failed));
    emit finished();
}

// ================================================================ out of archives

// Everything below `inner` in one pass (fast for solid archives); per-file conflicts are asked
// first. To a server, the items are unpacked into a temporary folder and uploaded from there.
Job::Res Job::aCopyEntry(const QString& src, const QString& archive, const QString& inner, const QString& dst)
{
    if (m_cancel) return Res::Cancelled;
    setCurrent(src);
    beginFile(0);   // unpacking reports only the whole: no bar for one file
    QList<Archive::Item> items;
    QString err;
    if (!Archive::items(archive, inner, &items, &err)) { fail(src, err); return Res::Partial; }
    const bool toServer = Remote::isRemote(dst);
    std::unique_ptr<QTemporaryDir> tmp;
    QString top = dst;
    if (toServer) {
        tmp = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/dirmaestro-unpack-XXXXXX"));
        if (!tmp->isValid()) { fail(src, tr("cannot create a temporary folder")); return Res::Partial; }
        top = tmp->path() + '/' + Vfs::fileName(dst);
    }
    QString base = inner;
    while (base.endsWith('/')) base.chop(1);
    while (base.startsWith('/')) base.remove(0, 1);
    Res res = Res::Ok;
    QHash<int, QString> targets;
    QHash<QString, QString> sourceOf;   // target -> path inside the archive, for messages
    QString renamedTop;                 // "keep both" on the top item renames everything below it
    for (const Archive::Item& it : std::as_const(items)) {
        if (m_cancel) return Res::Cancelled;
        const QString rel = it.path.mid(base.size());   // "" for the item itself, "/x/y" below it
        QString target = (renamedTop.isEmpty() ? top : renamedTop) + rel;
        const QString itemSrc = Vfs::join(archive, it.path);
        if (it.isDir) {
            if (QFileInfo(target).exists() && !QFileInfo(target).isDir()) {
                fail(itemSrc, tr("a file with this name is in the way"));
                res = Res::Partial;
                continue;
            }
            if (!QDir().mkpath(target)) { fail(itemSrc, tr("cannot create folder")); res = Res::Partial; }
            continue;
        }
        if (!toServer) {
            switch (handleConflict(itemSrc, target)) {
            case Act::Skip:  res = Res::Partial; addDone(it.size); continue;
            case Act::Abort: return Res::Cancelled;
            case Act::Proceed: break;
            }
            if (rel.isEmpty()) renamedTop = target;
            if (QFileInfo(target).isDir()) { fail(itemSrc, tr("a folder with this name is in the way")); res = Res::Partial; continue; }
        }
        if (it.index >= 0) {
            targets.insert(it.index, target);
            sourceOf.insert(target, itemSrc);
        }
    }
    if (!targets.isEmpty()) {
        const QStringList errors = Archive::extract(archive, targets, [this, toServer](qint64 n) {
            if (!toServer) addDone(n);   // uploading counts later
            return !m_cancel.load();
        });
        for (const QString& e : errors) {
            if (m_cancel) break;
            fail(src, e);
            res = Res::Partial;
        }
    }
    if (m_cancel) return Res::Cancelled;
    if (toServer && QFileInfo::exists(top)) {
        const Res up = rCopyEntry(top, dst);
        if (up != Res::Ok) res = up;
    }
    return res;
}

// ================================================================ remote (sftp://)


static constexpr int kMaxDepth = 64;   // links are followed: stop runaway loops

Remote::Connection* Job::conn(const QString& url, QString* err)
{
    const Remote::Location l = Remote::Location::parse(url);
    auto it = m_conns.find(l.key());
    if (it != m_conns.end()) return it->get();
    auto c = Remote::Connection::open(l, err);
    if (!c) return nullptr;
    m_conns.insert(l.key(), c);
    return c.get();
}

static QString childOf(const QString& dir, const QString& name)
{
    return Remote::isRemote(dir) ? Remote::join(dir, name) : dir + '/' + name;
}

static QString rpath(const QString& url) { return Remote::Location::parse(url).path; }

Job::Node Job::node(const QString& p)
{
    Node n;
    if (Remote::isRemote(p)) {
        Remote::Connection* c = conn(p, nullptr);
        if (!c) return n;
        auto e = c->stat(rpath(p));           // follows links
        if (!e) e = c->lstat(rpath(p));       // a broken link still exists
        if (!e) return n;
        n.exists = true;
        n.isDir = e->isDir;
        n.isLink = e->isLink;
        n.size = e->size;
        n.modified = e->modified;
        n.perms = e->perms;
        return n;
    }
    const QFileInfo fi(p);
    n.exists = fi.exists() || isSymlink(p);
    n.isDir = fi.isDir();
    n.isLink = isSymlink(p);
    n.size = fi.isDir() ? 0 : fi.size();
    n.modified = fi.lastModified();
    n.perms = 0;
    const auto pm = fi.permissions();
    static const QFile::Permission bits[] = {QFile::ReadOwner, QFile::WriteOwner, QFile::ExeOwner,
                                             QFile::ReadGroup, QFile::WriteGroup, QFile::ExeGroup,
                                             QFile::ReadOther, QFile::WriteOther, QFile::ExeOther};
    for (QFile::Permission b : bits) n.perms = (n.perms << 1) | ((pm & b) ? 1u : 0u);
    return n;
}

QStringList Job::children(const QString& dir, QString* err)
{
    QStringList out;
    if (Remote::isRemote(dir)) {
        Remote::Connection* c = conn(dir, err);
        QList<Remote::Entry> entries;
        if (!c || !c->list(rpath(dir), &entries, err, [this] { return m_cancel.load(); })) return out;
        for (const Remote::Entry& e : std::as_const(entries)) out << e.name;
        return out;
    }
    const auto list = QDir(dir).entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& e : list) out << e.fileName();
    return out;
}

bool Job::makeDir(const QString& p, QString* err)
{
    if (Remote::isRemote(p)) {
        Remote::Connection* c = conn(p, err);
        return c && c->mkdir(rpath(p), err);
    }
    if (QDir().mkdir(p)) return true;
    if (err) *err = tr("cannot create folder");
    return false;
}

/// A free name next to `path` (local or sftp://) for a copy that cannot keep its name: the first
/// copyName candidate of the pattern in use (Preferences > Jobs and Log) that is not taken.
/// Used by decideConflict (into its own folder) and resolveConflict ("Keep both").
QString Job::uniqueAny(const QString& path)
{
    const bool remote = Remote::isRemote(path);
    const QString dir = remote ? Remote::parentOf(path) : QFileInfo(path).absolutePath();
    const QString name = remote ? Remote::fileName(path) : QFileInfo(path).fileName();
    const bool isDir = remote ? node(path).isDir : QFileInfo(path).isDir();
    const QString pattern = copyPattern();
    for (int n = 1;; ++n) {
        const QString cand = childOf(dir, copyName(pattern, name, isDir, n));
        if (remote ? !node(cand).exists : !lexists(cand)) return cand;
    }
}

qint64 Job::rSize(const QString& path, int depth)
{
    const Node n = node(path);
    if (!n.isDir) return n.size;
    if (depth > kMaxDepth) return 0;
    qint64 sum = 0;
    for (const QString& c : children(path, nullptr)) {
        if (m_cancel) break;
        sum += rSize(childOf(path, c), depth + 1);
    }
    return sum;
}

qint64 Job::rCount(const QString& path, int depth)
{
    qint64 n = 1;
    if (depth > kMaxDepth) return n;
    if (Remote::isRemote(path)) {
        Remote::Connection* c = conn(path, nullptr);
        auto e = c ? c->lstat(rpath(path)) : std::nullopt;
        if (!e || !e->isDir) return n;   // a link is removed as a link
    } else if (!QFileInfo(path).isDir() || isSymlink(path)) {
        return n;
    }
    for (const QString& c : children(path, nullptr)) {
        if (m_cancel) break;
        n += rCount(childOf(path, c), depth + 1);
    }
    return n;
}

Job::Res Job::rCopyEntry(const QString& src, QString dst, int depth)
{
    if (m_cancel) return Res::Cancelled;
    setCurrent(src);
    const Node sn = node(src);
    if (!sn.exists) { fail(src, tr("not found")); return Res::Partial; }
    if (!sn.isDir) return rCopyFile(src, dst, sn);
    if (depth > kMaxDepth) { fail(src, tr("too deeply nested (link loop?)")); return Res::Partial; }

    const bool sameSide = Remote::isRemote(src) == Remote::isRemote(dst)
                          && (!Remote::isRemote(src) || Remote::sameServer(src, dst));
    // copied into the folder it is in: a copy with a new name (decideConflict), like a file
    if (sameSide && dst == src && decideConflict(src, dst) != Act::Proceed) return Res::Partial;
    if (sameSide && (dst == src || dst.startsWith(src + '/'))) {
        fail(src, tr("cannot copy a folder into itself"));
        return Res::Partial;
    }
    const Node dn = node(dst);
    QString err;
    if (dn.exists) {
        if (!dn.isDir) { fail(dst, tr("exists and is not a folder")); return Res::Partial; }
    } else if (!makeDir(dst, &err)) {
        fail(dst, err);
        return Res::Partial;
    }
    Res result = Res::Ok;
    const QStringList names = children(src, &err);
    if (!err.isEmpty()) { fail(src, err); result = Res::Partial; }
    for (const QString& n : names) {
        const Res r = rCopyEntry(childOf(src, n), childOf(dst, n), depth + 1);
        if (r == Res::Cancelled) return r;
        if (r == Res::Partial) result = Res::Partial;
    }
    if (Remote::isRemote(dst)) {
        if (Remote::Connection* c = conn(dst, nullptr)) {
            if (sn.perms) c->setPerms(rpath(dst), sn.perms);
            if (sn.modified.isValid()) c->setTimes(rpath(dst), sn.modified);
        }
    } else if (sn.modified.isValid()) {
        QFile f(dst);
        if (f.open(QIODevice::ReadOnly)) f.setFileTime(sn.modified, QFileDevice::FileModificationTime);
    }
    return result;
}

namespace {
// Reads or writes a local file or a remote one.
struct Stream {
    std::unique_ptr<QFile> local;
    std::unique_ptr<Remote::File> remote;
    Remote::Connection* conn = nullptr;
    QString error;
    qint64 read(char* b, qint64 n)
    {
        const qint64 r = local ? local->read(b, n) : remote->read(b, n);
        if (r < 0) error = local ? local->errorString() : conn->lastError();
        return r;
    }
    bool write(const char* b, qint64 n)
    {
        const qint64 w = local ? local->write(b, n) : remote->write(b, n);
        if (w != n) error = local ? local->errorString() : conn->lastError();
        return w == n;
    }
    bool close()
    {
        if (local) { const bool ok = local->flush(); local->close(); return ok; }
        return remote ? remote->close() : true;
    }
};
}

Job::Res Job::rCopyFile(const QString& src, QString dst, const Node& sn)
{
    beginFile(sn.size);
    switch (handleConflict(src, dst)) {
    case Act::Abort: return Res::Cancelled;
    case Act::Skip:  addDone(sn.size); return Res::Partial;
    case Act::Proceed: break;
    }
    if (node(dst).isDir) { fail(dst, tr("a folder with this name exists")); addDone(sn.size); return Res::Partial; }

    QString err;
    Stream in, out;
    if (Remote::isRemote(src)) {
        in.conn = conn(src, &err);
        if (in.conn) in.remote = in.conn->openFile(rpath(src), false, &err);
        if (!in.remote) { fail(src, err); addDone(sn.size); return Res::Partial; }
    } else {
        in.local = std::make_unique<QFile>(src);
        if (!in.local->open(QIODevice::ReadOnly)) { fail(src, in.local->errorString()); addDone(sn.size); return Res::Partial; }
    }
    auto removeDst = [&] {
        if (Remote::isRemote(dst)) { if (Remote::Connection* c = conn(dst, nullptr)) c->removeFile(rpath(dst)); }
        else QFile::remove(dst);
    };
    if (Remote::isRemote(dst)) {
        out.conn = conn(dst, &err);
        if (out.conn) out.remote = out.conn->openFile(rpath(dst), true, &err, sn.perms ? sn.perms : 0644);
        if (!out.remote) { fail(dst, err); addDone(sn.size); return Res::Partial; }
    } else {
        if (isSymlink(dst)) removeLeaf(dst);   // never write through a link
        out.local = std::make_unique<QFile>(dst);
        if (!out.local->open(QIODevice::WriteOnly | QIODevice::Truncate)) { fail(dst, out.local->errorString()); addDone(sn.size); return Res::Partial; }
    }

    QByteArray buf(64 * 1024, Qt::Uninitialized);   // the size of one SFTP request
    for (;;) {
        if (m_cancel) { out.close(); removeDst(); return Res::Cancelled; }
        const qint64 n = in.read(buf.data(), buf.size());
        if (n < 0) { fail(src, in.error); out.close(); removeDst(); return Res::Partial; }
        if (n == 0) break;
        if (!out.write(buf.constData(), n)) { fail(dst, out.error); out.close(); removeDst(); return Res::Partial; }
        addDone(n);
    }
    in.close();
    if (!out.close()) { fail(dst, out.error.isEmpty() ? tr("could not finish writing") : out.error); removeDst(); return Res::Partial; }
    // keep the modification time (and the permissions where both sides have them)
    if (Remote::isRemote(dst)) {
        if (sn.modified.isValid()) out.conn->setTimes(rpath(dst), sn.modified);
    } else {
        QFile f(dst);
        if (sn.modified.isValid() && f.open(QIODevice::Append)) f.setFileTime(sn.modified, QFileDevice::FileModificationTime);
#ifndef Q_OS_WIN
        if (Remote::isRemote(src) && sn.perms) {
            QFile::Permissions p;
            static const QFile::Permission bits[] = {QFile::ReadOwner, QFile::WriteOwner, QFile::ExeOwner,
                                                     QFile::ReadGroup, QFile::WriteGroup, QFile::ExeGroup,
                                                     QFile::ReadOther, QFile::WriteOther, QFile::ExeOther};
            for (int i = 0; i < 9; ++i) if (sn.perms & (0400u >> i)) p |= bits[i];
            if (p & QFile::ReadOwner) p |= QFile::ReadUser;
            if (p & QFile::WriteOwner) p |= QFile::WriteUser;
            if (p & QFile::ExeOwner) p |= QFile::ExeUser;
            QFile::setPermissions(dst, p);
        }
#endif
    }
    return Res::Ok;
}

Job::Res Job::rMoveEntry(const QString& src, const QString& dst)
{
    if (m_cancel) return Res::Cancelled;
    setCurrent(src);
    if (src == dst) return Res::Ok;
    // Same server: a rename, if nothing is in the way.
    if (Remote::sameServer(src, dst) && !node(dst).exists) {
        const qint64 size = rSize(src);
        QString err;
        Remote::Connection* c = conn(src, &err);
        if (c && c->rename(rpath(src), rpath(dst), &err)) { addDone(size); return Res::Ok; }
    }
    const Res r = rCopyEntry(src, dst);
    if (r != Res::Ok) return r;   // the source stays when anything went wrong
    if (Remote::isRemote(src)) {
        if (!rRemoveTree(src)) { fail(src, tr("copied, but could not remove the source")); return Res::Partial; }
    } else if (!(QFileInfo(src).isDir() && !isSymlink(src) ? QDir(src).removeRecursively() : removeLeaf(src))) {
        fail(src, tr("copied, but could not remove the source"));
        return Res::Partial;
    }
    return Res::Ok;
}

bool Job::rRemoveTree(const QString& path, int depth)
{
    if (m_cancel) return false;
    setCurrent(path);
    QString err;
    Remote::Connection* c = conn(path, &err);
    if (!c) { fail(path, err); return false; }
    const QString p = rpath(path);
    auto e = c->lstat(p, &err);
    if (!e) { fail(path, err); return false; }
    bool ok = true;
    if (e->isDir && depth <= kMaxDepth) {
        const QStringList names = children(path, &err);
        for (const QString& n : names) ok = rRemoveTree(childOf(path, n), depth + 1) && ok;
        if (m_cancel) return false;
        if (!c->removeDir(p, &err)) { fail(path, err); ok = false; }
    } else if (!c->removeFile(p, &err)) {
        fail(path, err);
        ok = false;
    }
    addDone(1);
    return ok;
}
