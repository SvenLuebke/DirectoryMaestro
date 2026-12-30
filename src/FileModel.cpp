// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FileModel.h"
#include "Utils.h"
#include "DisplayConfig.h"
#include "Platform.h"
#include "RemoteModel.h"
#include "FolderSize.h"
#include "FolderCompare.h"
#include "SvnStatus.h"
#include "ShellProps.h"
#include "Archive.h"

#include <QCoreApplication>
#include <QAbstractFileIconProvider>
#include <QFileIconProvider>
#include <QHash>
#include <QPixmap>
#include <QPointer>
#ifdef Q_OS_WIN
#include "ShellIcon.h"
#include <windows.h>
#endif
#include <QDateTime>
#include <QDir>
#include <QLocale>

using C = DisplayConfig;

namespace {
/// Qt's own icon provider for file lists, with the Type text of a file kept per extension. QFileSystemModel
/// asks for it again for every file in the folder each time the folder changes, on the GUI thread, and Qt
/// finds it in the MIME database, reading the start of the file when the name is not enough: deleting
/// 4000 files from a folder on screen kept the window busy for seconds. Files without an extension, folders
/// and drives ask Qt each time. The first file of an extension decides its text. GUI thread only (Qt calls
/// type() only from there).
class TypeCache : public QAbstractFileIconProvider
{
public:
    QString type(const QFileInfo& info) const override
    {
        const QString suffix = info.isFile() ? info.suffix().toLower() : QString();
        if (suffix.isEmpty()) return QAbstractFileIconProvider::type(info);
        auto it = m_types.constFind(suffix);
        if (it == m_types.constEnd()) it = m_types.insert(suffix, QAbstractFileIconProvider::type(info));
        return it.value();
    }

private:
    mutable QHash<QString, QString> m_types;   // extension (lower case) -> Type text
};
}

FileModel::FileModel(QObject* parent)
    : QFileSystemModel(parent)
{
    static TypeCache types;   // one for every list: the texts are the same everywhere
    setIconProvider(&types);
    m_iconPool.setMaxThreadCount(2);   // the shell does not get faster with more threads; keeps the disk calm
    m_iconPool.setExpiryTimeout(-1);   // keep the threads (and their COM setup)
    m_placeholder = QFileIconProvider().icon(QAbstractFileIconProvider::File);
    connect(FolderSize::notifier(), &FolderSize::Notifier::changed, this, &FileModel::folderSizeChanged);
    connect(SvnStatus::notifier(), &SvnStatus::Notifier::changed, this, &FileModel::svnChanged);
    connect(ShellProps::notifier(), &ShellProps::Notifier::changed, this, &FileModel::propsChanged);
#ifdef Q_OS_WIN
    setAsyncIcons(perFileIconSuffixes(), [](const QString& path) {
        QList<QImage> out;
        const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
        for (bool large : {false, true}) {
            if (void* h = ShellIcon::load(native, large)) {
                const QImage img = QImage::fromHICON(static_cast<HICON>(h));
                ShellIcon::destroy(h);
                if (!img.isNull()) out << img;
            }
        }
        return out;
    });
#endif
}

static QString s_sizeFormat = QStringLiteral("auto");

void setSizeColumnFormat(const QString& format)
{
    s_sizeFormat = (format == QLatin1String("bytes") || format == QLatin1String("kb")) ? format : QStringLiteral("auto");
}

QString sizeColumnFormat() { return s_sizeFormat; }

QString sizeColumnText(qint64 bytes, int col)
{
    const QString f = col == C::SizeBytes ? QStringLiteral("bytes")
                    : col == C::SizeKB    ? QStringLiteral("kb")
                                          : s_sizeFormat;
    if (f == QLatin1String("bytes")) return QLocale().toString(bytes);
    if (f == QLatin1String("kb")) return QLocale().toString((bytes + 1023) / 1024) + QStringLiteral(" KB");
    return FolderSize::sizeText(bytes);
}

// The Size columns of a folder: its "Get Folder Size" result, "..." while that runs, else nothing.
QString folderSizeText(const QString& path, int col)
{
    FolderSize::Result r;
    if (FolderSize::cached(path, &r)) return sizeColumnText(r.bytes, col);
    if (FolderSize::isPending(path)) return QStringLiteral("\u2026");
    return QString();
}

// The SVN columns of a local item ("" outside a working copy, and until svn answered)
QString svnText(const QString& path, int col)
{
    SvnStatus::Entry e;
    if (!SvnStatus::lookup(path, &e)) return QString();
    switch (col) {
    case C::SvnStatus:   return SvnStatus::statusText(e);
    case C::SvnRevision: return e.revision >= 0 ? QString::number(e.revision) : QString();
    case C::SvnLastRev:  return e.lastRevision >= 0 ? QString::number(e.lastRevision) : QString();
    case C::SvnAuthor:   return e.author;
    case C::SvnDate:     return e.date.isValid() ? QLocale().toString(e.date, QLocale::ShortFormat) : QString();
    }
    return QString();
}

// Sorting by a Windows property: numbers and dates as such, the rest as text; files without a value last
static int propCompare(const QString& a, const QDateTime& ma, const QString& b, const QDateTime& mb, int col)
{
    QVariant ka, kb;
    const QString ta = ShellProps::value(a, ma, col - C::ColumnCount, &ka);
    const QString tb = ShellProps::value(b, mb, col - C::ColumnCount, &kb);
    if (ta.isEmpty() != tb.isEmpty()) return ta.isEmpty() ? 1 : -1;
    if (ka.typeId() == QMetaType::Double && kb.typeId() == QMetaType::Double)
        return ka.toDouble() < kb.toDouble() ? -1 : kb.toDouble() < ka.toDouble() ? 1 : 0;
    if (ka.typeId() == QMetaType::QDateTime && kb.typeId() == QMetaType::QDateTime)
        return ka.toDateTime() < kb.toDateTime() ? -1 : kb.toDateTime() < ka.toDateTime() ? 1 : 0;
    return naturalCompare(ta, tb);
}

// Sorting by an SVN column: numbers and dates as such, the rest as text
static int svnCompare(const QString& a, const QString& b, int col)
{
    SvnStatus::Entry x, y;
    const bool hx = SvnStatus::lookup(a, &x), hy = SvnStatus::lookup(b, &y);
    if (hx != hy) return hx ? -1 : 1;   // known ones first
    if (!hx) return 0;
    const auto num = [](qint64 p, qint64 q) { return p < q ? -1 : p > q ? 1 : 0; };
    switch (col) {
    case C::SvnRevision: return num(x.revision, y.revision);
    case C::SvnLastRev:  return num(x.lastRevision, y.lastRevision);
    case C::SvnDate:     return x.date < y.date ? -1 : y.date < x.date ? 1 : 0;
    case C::SvnAuthor:   return naturalCompare(x.author, y.author);
    default:             return naturalCompare(SvnStatus::statusText(x), SvnStatus::statusText(y));
    }
}

qint64 folderSizeOf(const QString& path)
{
    FolderSize::Result r;
    return FolderSize::cached(path, &r) ? r.bytes : -1;
}

// Windows property values arrived for these files: their rows repaint the property columns
void FileModel::propsChanged(const QStringList& paths)
{
    if (C::totalColumns() <= C::ColumnCount) return;
    for (const QString& p : paths) {
        const QModelIndex i = index(p);
        if (i.isValid()) emit dataChanged(i.siblingAtColumn(C::ColumnCount), i.siblingAtColumn(C::totalColumns() - 1));
    }
}

// New SVN results for a folder: its rows repaint their SVN columns
void FileModel::svnChanged(const QString& folder)
{
    const QModelIndex parent = index(folder);
    if (!parent.isValid()) return;
    const int rows = rowCount(parent);
    if (rows > 0) emit dataChanged(index(0, C::SvnStatus, parent), index(rows - 1, C::SvnDate, parent));
}

void FileModel::folderSizeChanged(const QString& path)
{
    if (Vfs::isVirtual(path)) return;
    const QModelIndex i = index(path);
    if (i.isValid()) emit dataChanged(i.siblingAtColumn(0), i.siblingAtColumn(columnCount(i.parent()) - 1));
}

FileModel::~FileModel()
{
    m_iconPool.clear();        // not started yet: dropped
    m_iconPool.waitForDone();  // running: their results go nowhere (queued to a deleted object)
}

QStringList FileModel::perFileIconSuffixes()
{
    return {"exe", "lnk", "ico", "cur", "ani", "url", "scr", "cpl", "msc", "appref-ms", "dll"};
}

void FileModel::setAsyncIcons(const QStringList& suffixes, IconLoader loader)
{
    m_iconSuffixes.clear();
    for (const QString& s : suffixes) m_iconSuffixes.insert(s.toLower());
    m_loader = std::move(loader);
    m_icons.clear();
}

QVariant FileModel::asyncIcon(const QModelIndex& idx) const
{
    const QFileInfo fi = fileInfo(idx);   // cached by the model, no disk access
    const QString path = fi.absoluteFilePath();
    const QString key = path + QLatin1Char('|') + QString::number(fi.lastModified().toMSecsSinceEpoch());
    if (const QIcon* icon = m_icons.object(key)) return *icon;
    if (!m_pending.contains(key)) {
        m_pending.insert(key);
        QPointer<const FileModel> self(this);
        IconLoader loader = m_loader;
        // The rows painted last are the ones on screen now: they go first.
        m_iconPool.start([self, loader, path, key] {
            const QList<QImage> images = loader(path);
            QMetaObject::invokeMethod(const_cast<FileModel*>(self.data()), [self, path, key, images] {
                if (!self) return;
                auto* m = const_cast<FileModel*>(self.data());
                QIcon icon;
                for (const QImage& img : images) icon.addPixmap(QPixmap::fromImage(img));
                m->m_icons.insert(key, new QIcon(icon.isNull() ? m->m_placeholder : icon));
                m->m_pending.remove(key);
                const QModelIndex i = m->index(path);
                if (i.isValid()) emit m->dataChanged(i, i, {Qt::DecorationRole});
            }, Qt::QueuedConnection);
        }, ++m_iconSeq);
    }
    return m_placeholder;
}

int FileModel::columnCount(const QModelIndex&) const { return C::totalColumns(); }

QVariant FileModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o == Qt::Horizontal && role == Qt::DisplayRole && section >= 0 && section < C::totalColumns())
        return C::columnTitle(section);
    if (o == Qt::Horizontal && role == Qt::ToolTipRole && section >= C::ColumnCount && section < C::totalColumns())
        return C::columnId(section).mid(5);   // "System.Music.Artist"
    if (o == Qt::Horizontal && role == Qt::TextAlignmentRole && section >= 0 && section < C::totalColumns())
        return int((C::rightAligned(section) ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    return QFileSystemModel::headerData(section, o, role);
}

static QString octalPerms(QFile::Permissions p)
{
    static const QFile::Permission bits[] = {QFile::ReadOwner, QFile::WriteOwner, QFile::ExeOwner,
                                             QFile::ReadGroup, QFile::WriteGroup, QFile::ExeGroup,
                                             QFile::ReadOther, QFile::WriteOther, QFile::ExeOther};
    int v = 0;
    for (QFile::Permission b : bits) v = (v << 1) | ((p & b) ? 1 : 0);
    return QStringLiteral("%1").arg(v, 4, 8, QLatin1Char('0'));
}

static QString dateText(const QDateTime& t, QLocale::FormatType f = QLocale::ShortFormat)
{
    return t.isValid() ? QLocale().toString(t, f) : QString();   // not every filesystem records every time
}

Qt::ItemFlags FileModel::flags(const QModelIndex& idx) const
{
    Qt::ItemFlags f = QFileSystemModel::flags(idx);
    if (idx.isValid() && idx.column() == 0) f |= Qt::ItemIsEditable;
    return f;
}

QVariant FileModel::data(const QModelIndex& idx, int role) const
{
    if (!idx.isValid()) return {};
    const int col = idx.column();
    if (role == Qt::DecorationRole && col == 0 && m_loader) {
        const QString name = fileName(idx);
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot > 0 && m_iconSuffixes.contains(name.mid(dot + 1).toLower()) && !isDir(idx)) return asyncIcon(idx);
    }
    if (col == C::Compare || col == C::CompareAction) return FolderCompare::cellData(filePath(idx), col, role);
    if (col >= C::Attr) {   // our own columns; QFileSystemModel knows nothing about them
        if (role == Qt::TextAlignmentRole)
            return int((C::rightAligned(col) ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
        if (role != Qt::DisplayRole) return {};
        const QFileInfo fi = fileInfo(idx);
        if (col >= C::ColumnCount)   // a Windows property: from the cache, else read in the background
            return ShellProps::value(fi.absoluteFilePath(), fi.lastModified(), col - C::ColumnCount);
        const QLocale loc;
        switch (col) {
        case C::Attr:        return Platform::attributeString(fi);
        case C::Ext:         return fi.isDir() ? QString() : fi.suffix();
        case C::Created:     return dateText(fi.birthTime());
        case C::Accessed:    return dateText(fi.lastRead());
        case C::Path:        return QDir::toNativeSeparators(fi.absoluteFilePath());
        case C::Location:    return QDir::toNativeSeparators(fi.absolutePath());
        case C::Parent:      return QFileInfo(fi.absolutePath()).fileName();
        case C::PathLength:  return fi.absoluteFilePath().size();
        case C::ModDate:     return fi.lastModified().isValid() ? loc.toString(fi.lastModified().date(), QLocale::ShortFormat) : QString();
        case C::ModTime:     return fi.lastModified().isValid() ? loc.toString(fi.lastModified().time(), QLocale::ShortFormat) : QString();
        case C::ModRelative: return Utils::relativeTime(fi.lastModified());
        case C::SizeBytes: case C::SizeKB:
            return fi.isDir() ? folderSizeText(fi.absoluteFilePath(), col) : sizeColumnText(fi.size(), col);
        case C::Owner:       return fi.owner();
        case C::Group:       return fi.group();
        case C::Perms:       return octalPerms(fi.permissions());
        case C::SvnStatus: case C::SvnRevision: case C::SvnLastRev: case C::SvnAuthor: case C::SvnDate:
            return svnText(fi.absoluteFilePath(), col);
        }
        return {};
    }
    if (col == C::Size && role == Qt::DisplayRole) {
        if (isDir(idx)) return folderSizeText(filePath(idx), col);   // empty until "Get Folder Size" ran
        return sizeColumnText(size(idx), col);   // not QFileSystemModel's own text (KiB, MiB, no choice)
    }
    return QFileSystemModel::data(idx, role);
}

// ------------------------------------------------------------------ sorting

int naturalCompare(const QString& a, const QString& b)
{
    int i = 0, j = 0;
    const int na = a.size(), nb = b.size();
    while (i < na && j < nb) {
        const QChar ca = a.at(i), cb = b.at(j);
        if (ca.isDigit() && cb.isDigit()) {
            // compare whole numbers: skip leading zeros, then longer = bigger, then digit by digit
            int si = i, sj = j;
            while (si < na && a.at(si) == u'0') ++si;
            while (sj < nb && b.at(sj) == u'0') ++sj;
            int ei = si, ej = sj;
            while (ei < na && a.at(ei).isDigit()) ++ei;
            while (ej < nb && b.at(ej).isDigit()) ++ej;
            if (ei - si != ej - sj) return (ei - si) < (ej - sj) ? -1 : 1;
            for (int k = 0; k < ei - si; ++k)
                if (a.at(si + k) != b.at(sj + k)) return a.at(si + k) < b.at(sj + k) ? -1 : 1;
            i = ei;
            j = ej;
            continue;
        }
        const QChar la = ca.toCaseFolded(), lb = cb.toCaseFolded();
        if (la != lb) {
            const int c = QString::localeAwareCompare(QString(la), QString(lb));
            if (c != 0) return c;
            return la < lb ? -1 : 1;
        }
        ++i;
        ++j;
    }
    return (na - i) == (nb - j) ? 0 : ((na - i) < (nb - j) ? -1 : 1);
}

FileSortProxy::FileSortProxy(FileModel* source, QObject* parent)
    : QSortFilterProxyModel(parent), m_fs(source)
{
    setDynamicSortFilter(true);
    setSourceModel(source);
}

void FileSortProxy::setFoldersFirst(bool on)
{
    if (on == m_foldersFirst) return;
    m_foldersFirst = on;
    invalidate();
}

template <typename T> static int cmp(const T& a, const T& b) { return a < b ? -1 : (b < a ? 1 : 0); }

bool FileSortProxy::remoteActive() const { return m_remote && sourceModel() == m_remote; }

void FileSortProxy::setRemoteActive(bool on)
{
    if (on == remoteActive()) return;
    if (on && m_remote) setSourceModel(m_remote);
    else setSourceModel(m_fs);
}

bool FileSortProxy::remoteLessThan(const QModelIndex& l, const QModelIndex& r) const
{
    const Remote::Entry& a = m_remote->entry(l.row());
    const Remote::Entry& b = m_remote->entry(r.row());
    if (m_foldersFirst && a.isDir != b.isDir)
        return sortOrder() == Qt::AscendingOrder ? a.isDir : b.isDir;
    int c = 0;
    const qint64 sa = a.isDir ? folderSizeOf(m_remote->pathAt(l.row())) : a.size;
    const qint64 sb = b.isDir ? folderSizeOf(m_remote->pathAt(r.row())) : b.size;
    auto suffix = [](const Remote::Entry& e) {
        const int dot = e.name.lastIndexOf('.');
        return (!e.isDir && dot > 0) ? e.name.mid(dot + 1) : QString();
    };
    switch (l.column()) {
    case C::Size: case C::SizeBytes: case C::SizeKB: c = cmp(sa, sb); break;
    case C::Type:       c = naturalCompare(m_remote->typeText(a), m_remote->typeText(b)); break;
    case C::Modified: case C::ModDate: case C::ModTime: case C::ModRelative:
                        c = cmp(a.modified, b.modified); break;
    case C::Accessed:   c = cmp(a.accessed, b.accessed); break;
    case C::Attr:       c = a.path.isEmpty() ? QString::compare(Remote::permString(a), Remote::permString(b))
                                             : QString::compare(a.attr, b.attr); break;
    case C::Ext:        c = naturalCompare(suffix(a), suffix(b)); break;
    case C::PathLength: c = a.path.isEmpty() ? cmp(a.name.size(), b.name.size()) : cmp(a.path.size(), b.path.size()); break;
    case C::Created:    c = cmp(a.created, b.created); break;
    case C::Path: case C::Location: case C::Parent:   // find results: by folder, then name
                        c = naturalCompare(m_remote->pathAt(l.row()).section('/', 0, -2), m_remote->pathAt(r.row()).section('/', 0, -2)); break;
    case C::Owner:      c = naturalCompare(a.owner, b.owner); break;
    case C::Group:      c = naturalCompare(a.group, b.group); break;
    case C::Perms:      c = cmp(a.perms, b.perms); break;
    case C::SvnStatus: case C::SvnRevision: case C::SvnLastRev: case C::SvnAuthor: case C::SvnDate:   // find results
                        c = svnCompare(m_remote->pathAt(l.row()), m_remote->pathAt(r.row()), l.column()); break;
    case C::Compare: case C::CompareAction:
                        c = cmp(FolderCompare::rankOf(m_remote->pathAt(l.row())), FolderCompare::rankOf(m_remote->pathAt(r.row()))); break;
    default:
        if (l.column() >= C::ColumnCount && !a.path.isEmpty())   // find results: Windows properties
            c = propCompare(a.path, a.modified, b.path, b.modified, l.column());
        break;
    }
    if (c == 0) c = naturalCompare(a.name, b.name);
    if (c == 0) c = QString::compare(a.name, b.name);
    return c < 0;
}

bool FileSortProxy::lessThan(const QModelIndex& l, const QModelIndex& r) const
{
    if (remoteActive()) return remoteLessThan(l, r);
    const QFileInfo a = m_fs->fileInfo(l), b = m_fs->fileInfo(r);
    if (m_foldersFirst && a.isDir() != b.isDir())
        // Folders stay on top in both directions (descending reverses the result of lessThan).
        return sortOrder() == Qt::AscendingOrder ? a.isDir() : b.isDir();

    int c = 0;
    // folders: their "Get Folder Size" result once there is one
    const qint64 sa = a.isDir() ? folderSizeOf(a.absoluteFilePath()) : a.size();
    const qint64 sb = b.isDir() ? folderSizeOf(b.absoluteFilePath()) : b.size();
    switch (l.column()) {
    case C::Size: case C::SizeBytes: case C::SizeKB: c = cmp(sa, sb); break;
    case C::Type:       c = naturalCompare(m_fs->type(l), m_fs->type(r)); break;
    case C::Modified: case C::ModDate: case C::ModTime: case C::ModRelative:
                        c = cmp(a.lastModified(), b.lastModified()); break;
    case C::Created:    c = cmp(a.birthTime(), b.birthTime()); break;
    case C::Accessed:   c = cmp(a.lastRead(), b.lastRead()); break;
    case C::Attr:       c = QString::compare(Platform::attributeString(a), Platform::attributeString(b)); break;
    case C::Ext:        c = naturalCompare(a.isDir() ? QString() : a.suffix(), b.isDir() ? QString() : b.suffix()); break;
    case C::Path:       c = naturalCompare(a.absoluteFilePath(), b.absoluteFilePath()); break;
    case C::Location:   c = naturalCompare(a.absolutePath(), b.absolutePath()); break;
    case C::Parent:     c = naturalCompare(QFileInfo(a.absolutePath()).fileName(), QFileInfo(b.absolutePath()).fileName()); break;
    case C::PathLength: c = cmp(a.absoluteFilePath().size(), b.absoluteFilePath().size()); break;
    case C::Owner:      c = naturalCompare(a.owner(), b.owner()); break;
    case C::Group:      c = naturalCompare(a.group(), b.group()); break;
    case C::Perms:      c = cmp(int(a.permissions()), int(b.permissions())); break;
    case C::SvnStatus: case C::SvnRevision: case C::SvnLastRev: case C::SvnAuthor: case C::SvnDate:
                        c = svnCompare(a.absoluteFilePath(), b.absoluteFilePath(), l.column()); break;
    case C::Compare: case C::CompareAction:
                        c = cmp(FolderCompare::rankOf(a.absoluteFilePath()), FolderCompare::rankOf(b.absoluteFilePath())); break;
    default:
        if (l.column() >= C::ColumnCount)
            c = propCompare(a.absoluteFilePath(), a.lastModified(), b.absoluteFilePath(), b.lastModified(), l.column());
        break;
    }
    if (c == 0) c = naturalCompare(a.fileName(), b.fileName());   // ties (and the Name column): natural order
    if (c == 0) c = QString::compare(a.fileName(), b.fileName());     // stable for names differing only in case
    return c < 0;
}

// ------------------------------------------------------------------ filter bar

void FileSortProxy::refilter()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    endFilterChange();
#else
    invalidateFilter();
#endif
}

void FileSortProxy::setFilter(const QString& text, bool filterFolders, int recursiveDepth)
{
    const QString t = text.trimmed();
    if (t == m_filter && filterFolders == m_filterFolders && recursiveDepth == m_depth) return;
    m_filter = t;
    m_filterFolders = filterFolders;
    m_depth = recursiveDepth;
    const bool keepParentsOfMatches = recursiveDepth > 0;
    m_wildcard = QRegularExpression();
    if (t.contains('*') || t.contains('?'))
        m_wildcard = QRegularExpression(QRegularExpression::wildcardToRegularExpression(t, QRegularExpression::UnanchoredWildcardConversion)
                                            .prepend('^').append('$'),
                                        QRegularExpression::CaseInsensitiveOption);
    setRecursiveFilteringEnabled(keepParentsOfMatches);   // recursive view: a folder stays if something inside matches
    refilter();
}

bool FileSortProxy::matches(const QString& name) const
{
    if (m_filter.isEmpty()) return true;
    if (m_wildcard.isValid() && !m_wildcard.pattern().isEmpty()) return m_wildcard.match(name).hasMatch();
    return name.contains(m_filter, Qt::CaseInsensitive);
}

bool FileSortProxy::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    // Compare Folders: only the kinds of items its panel shows
    if (FolderCompare::active()
        && !FolderCompare::passes(remoteActive() ? m_remote->pathAt(row) : m_fs->filePath(m_fs->index(row, 0, parent))))
        return false;
    if (m_filter.isEmpty()) return true;
    if (remoteActive()) {   // a flat list: only the names count
        const Remote::Entry& e = m_remote->entry(row);
        return (!m_filterFolders && e.isDir) || matches(e.name);
    }
    const QModelIndex idx = m_fs->index(row, 0, parent);
    const QString path = m_fs->filePath(idx);
    // the current folder and everything above it always stay
    if (m_root == path || m_root.startsWith(path.endsWith('/') ? path : path + '/')) return true;
    if (!path.startsWith(m_root.endsWith('/') ? m_root : m_root + '/')) return true;   // not shown anyway
    const bool dir = m_fs->isDir(idx);
    if (!m_filterFolders && dir) return true;
    if (matches(m_fs->fileName(idx))) return true;
    if (dir && m_depth > 0 && m_fs->canFetchMore(idx)) {   // not read yet: keep it until we know what is inside
        const QString rel = path.mid(m_root.endsWith('/') ? m_root.size() : m_root.size() + 1);
        if (rel.count('/') + 1 <= m_depth) return true;
    }
    return false;
}
