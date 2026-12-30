// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "RemoteModel.h"
#include "Utils.h"
#include "ArchiveMime.h"
#include "Archive.h"
#include "Async.h"
#include "DisplayConfig.h"
#include "FileModel.h"
#include "FolderSize.h"
#include "FolderCompare.h"
#include "SvnStatus.h"
#include "ShellProps.h"
#include "FindResults.h"
#include <QDir>
#include <QFileInfo>
#include <QHash>

#include <QCoreApplication>
#include <QFileIconProvider>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QUrl>

using C = DisplayConfig;

RemoteModel::RemoteModel(QObject* parent)
    : QAbstractTableModel(parent)
{
    QFileIconProvider p;
    m_dirIcon = p.icon(QAbstractFileIconProvider::Folder);
    m_fileIcon = p.icon(QAbstractFileIconProvider::File);
    // find results: new SVN results repaint the SVN columns
    connect(SvnStatus::notifier(), &SvnStatus::Notifier::changed, this, [this] {
        if (isResults() && rowCount() > 0) emit dataChanged(index(0, C::SvnStatus), index(rowCount() - 1, C::SvnDate));
    });
    connect(ShellProps::notifier(), &ShellProps::Notifier::changed, this, [this] {
        if (isResults() && rowCount() > 0 && C::totalColumns() > C::ColumnCount)
            emit dataChanged(index(0, C::ColumnCount), index(rowCount() - 1, C::totalColumns() - 1));
    });
    m_linkDirIcon = m_dirIcon;
    // a running search into the find results shown: the new rows are added at once
    connect(FindResults::notifier(), &FindResults::Notifier::appended, this, [this](const QString& url) {
        if (url != m_url || m_loading) return;
        const QList<Remote::Entry> all = FindResults::entries(url);
        if (all.size() <= m_all.size()) return;
        const QList<Remote::Entry> more = all.mid(m_all.size());
        beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + more.size()) - 1);
        m_all += more;
        m_rows += more;
        endInsertRows();
        emit loaded(m_url);   // the pane counts again
    });
    connect(FindResults::notifier(), &FindResults::Notifier::changed, this, [this](const QString& url) {
        if (url != m_url || m_loading) return;
        m_all = FindResults::entries(url);
        applyRows();
        emit loaded(m_url);
    });
    // a folder of this listing got its size (or lost it): repaint and re-sort that row
    connect(FolderSize::notifier(), &FolderSize::Notifier::changed, this, [this](const QString& path) {
        if ((!Vfs::isVirtual(path) && !isResults()) || m_rows.isEmpty()) return;
        for (int row = 0; row < m_rows.size(); ++row)
            if (m_rows.at(row).isDir && pathAt(row) == path)
                emit dataChanged(index(row, 0), index(row, columnCount() - 1));
    });
}

void RemoteModel::load(const QString& url)
{
    const int gen = ++m_generation;
    m_loading = true;
    m_error.clear();
    if (url != m_url) {   // a reload keeps the old rows until the new ones are there (no flicker)
        beginResetModel();
        m_all.clear();
        m_rows.clear();
        endResetModel();
    }
    const bool again = url == m_url;
    m_url = url;
    struct Result { QString url, error; QList<Remote::Entry> entries; int known = -1; };
    if (FindResults::isResults(url)) {
        // find results: shown as stored; read again (F5, after file operations): the files are looked
        // at anew, the ones that are gone drop out
        const QList<Remote::Entry> stored = FindResults::entries(url);
        Async::run(this, [url, stored, again] {
            Result r;
            r.url = url;
            if (!FindResults::exists(url)) {
                r.error = tr("These find results are gone (they are kept until Directory Maestro closes)");
                return r;
            }
            if (!again) { r.entries = stored; return r; }
            r.known = int(stored.size());
            for (const Remote::Entry& e : stored) {
                Remote::Entry now = FindResults::entryFor(e.path, e.note);
                if (!now.name.isEmpty()) r.entries << now;
            }
            return r;
        }, [this, gen](Result r) {
            if (gen != m_generation) return;
            m_loading = false;
            if (!r.error.isEmpty()) {
                m_error = r.error;
                beginResetModel();
                m_all.clear();
                m_rows.clear();
                endResetModel();
                emit failed(m_url, r.error);
                return;
            }
            if (r.known >= 0) {   // re-read: what a running search added meanwhile stays
                r.entries += FindResults::entries(r.url).mid(r.known);
                FindResults::replace(r.url, r.entries);
            } else {
                r.entries = FindResults::entries(r.url);   // all that arrived up to now
            }
            m_all = r.entries;
            applyRows();
            emit loaded(m_url);
        });
        return;
    }
    Async::run(this, [url] {
        Result r;
        QString archive, inner;
        if (!Remote::isRemote(url)) {   // a folder inside an archive
            if (!Archive::split(url, &archive, &inner)) { r.error = tr("Not an archive Directory Maestro can open: %1").arg(url); return r; }
            r.url = inner.isEmpty() ? archive : Vfs::join(archive, inner);
            if (!Archive::list(archive, inner, &r.entries, &r.error) && r.error.isEmpty()) r.error = tr("Cannot read the archive");
            return r;
        }
        Remote::Location loc = Remote::Location::parse(url);
        if (!loc.isValid()) { r.error = tr("Not a valid sftp:// address"); return r; }
        auto c = Remote::Connection::shared(loc, &r.error);
        if (!c) return r;
        if (loc.path.isEmpty()) loc.path = c->home();
        else if (loc.path.startsWith('~')) loc.path = c->home() + loc.path.mid(1);
        r.url = loc.url();
        if (!c->list(loc.path, &r.entries, &r.error)) {
            if (!c->isAlive()) {   // dropped meanwhile (sleep, network change): one fresh try
                Remote::Connection::dropShared(loc);
                r.error.clear();
                c = Remote::Connection::shared(loc, &r.error);
                if (c && c->list(loc.path, &r.entries, &r.error)) return r;
            }
            if (r.error.isEmpty()) r.error = tr("Cannot read the folder");
        }
        return r;
    }, [this, gen](Result r) {
        if (gen != m_generation) return;   // the pane went elsewhere meanwhile
        m_loading = false;
        if (!r.url.isEmpty()) m_url = r.url;
        if (!r.error.isEmpty() && r.entries.isEmpty()) {
            m_error = r.error;
            beginResetModel();
            m_all.clear();
            m_rows.clear();
            endResetModel();
            emit failed(m_url, r.error);
            return;
        }
        m_all = r.entries;
        applyRows();
        emit loaded(m_url);
    });
}

void RemoteModel::setShowHidden(bool on)
{
    if (on == m_showHidden) return;
    m_showHidden = on;
    applyRows();
}

/// Two entries that show the same (every field compared).
static bool sameEntry(const Remote::Entry& a, const Remote::Entry& b)
{
    return a.name == b.name && a.path == b.path && a.note == b.note && a.attr == b.attr && a.created == b.created
        && a.isDir == b.isDir && a.isLink == b.isLink && a.size == b.size && a.modified == b.modified
        && a.accessed == b.accessed && a.perms == b.perms && a.owner == b.owner && a.group == b.group;
}

/// Shows m_all (without hidden files unless they are wanted) by changing the rows shown in place: the ones that
/// are gone are removed, changed ones updated, new ones added at the end (the view sorts). So a folder read
/// again keeps the selection, the focused item and the scroll position. changed() tells whether anything changed.
void RemoteModel::applyRows()
{
    QList<Remote::Entry> next;
    QHash<QString, int> nextAt;   // key -> index in next
    for (const Remote::Entry& e : std::as_const(m_all))
        if (m_showHidden || isResults() || !e.name.startsWith('.')) {
            nextAt.insert(keyOf(e), int(next.size()));
            next << e;
        }
    m_changed = false;
    // gone: removed, runs of neighbouring rows at once, from the end
    for (int row = int(m_rows.size()) - 1; row >= 0; --row) {
        if (nextAt.contains(keyOf(m_rows.at(row)))) continue;
        int first = row;
        while (first > 0 && !nextAt.contains(keyOf(m_rows.at(first - 1)))) --first;
        beginRemoveRows({}, first, row);
        m_rows.remove(first, row - first + 1);
        endRemoveRows();
        m_changed = true;
        row = first;
    }
    // still there: updated where they changed
    QSet<QString> shown;
    for (int row = 0; row < m_rows.size(); ++row) {
        const QString key = keyOf(m_rows.at(row));
        shown.insert(key);
        const Remote::Entry& now = next.at(nextAt.value(key));
        if (sameEntry(m_rows.at(row), now)) continue;
        m_rows[row] = now;
        emit dataChanged(index(row, 0), index(row, columnCount() - 1));
        m_changed = true;
    }
    // new: added at the end
    QList<Remote::Entry> added;
    for (const Remote::Entry& e : std::as_const(next))
        if (!shown.contains(keyOf(e))) added << e;
    if (!added.isEmpty()) {
        beginInsertRows({}, int(m_rows.size()), int(m_rows.size() + added.size()) - 1);
        m_rows += added;
        endInsertRows();
        m_changed = true;
    }
}

int RemoteModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }
int RemoteModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : C::totalColumns(); }

QString RemoteModel::pathAt(int row) const
{
    const Remote::Entry& e = m_rows.at(row);
    if (!e.path.isEmpty()) return e.path;   // find results
    return isArchive() ? Vfs::join(m_url, e.name) : Remote::join(m_url, e.name);
}

bool RemoteModel::isArchive() const { return !m_url.isEmpty() && !Remote::isRemote(m_url) && !isResults(); }
bool RemoteModel::isResults() const { return FindResults::isResults(m_url); }

QString RemoteModel::typeText(const Remote::Entry& e) const
{
    if (e.isDir) return tr("Folder");
    static QMimeDatabase db;
    const QMimeType t = db.mimeTypeForFile(e.name, QMimeDatabase::MatchExtension);
    if (t.isDefault()) {
        const int dot = e.name.lastIndexOf('.');
        return dot > 0 ? tr("%1 File").arg(e.name.mid(dot + 1)) : tr("File");
    }
    return t.comment();
}

QVariant RemoteModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o == Qt::Horizontal && role == Qt::DisplayRole && section >= 0 && section < C::totalColumns())
        return C::columnTitle(section);
    if (o == Qt::Horizontal && role == Qt::TextAlignmentRole && section >= 0 && section < C::totalColumns())
        return int((C::rightAligned(section) ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    return {};
}

QVariant RemoteModel::data(const QModelIndex& idx, int role) const
{
    if (!idx.isValid() || idx.row() >= m_rows.size()) return {};
    const Remote::Entry& e = m_rows.at(idx.row());
    const int col = idx.column();
    if (col == C::Compare || col == C::CompareAction) return FolderCompare::cellData(pathAt(idx.row()), col, role);
    if (!e.path.isEmpty()) {   // find results: local files from many folders
        if (role == Qt::DecorationRole && col == C::Name) return localIcon(e);
        if (role == Qt::ToolTipRole && col == C::Name)
            return e.note.isEmpty() ? QDir::toNativeSeparators(e.path)
                                    : QDir::toNativeSeparators(e.path) + '\n' + tr("Line %1").arg(e.note);
        if (role == Qt::DisplayRole || role == Qt::EditRole) {
            const QLocale loc;
            const QString folder = QFileInfo(e.path).absolutePath();
            switch (col) {
            case C::Attr:       return e.attr;
            case C::Created:    return e.created.isValid() ? loc.toString(e.created, QLocale::ShortFormat) : QString();
            case C::Path:       return QDir::toNativeSeparators(e.path);
            case C::Location:   return QDir::toNativeSeparators(folder);
            case C::Parent:     return QFileInfo(folder).fileName();
            case C::PathLength: return int(e.path.size());
            case C::Perms:      return QString();
            case C::SvnStatus: case C::SvnRevision: case C::SvnLastRev: case C::SvnAuthor: case C::SvnDate:
                return svnText(e.path, col);   // find results are local items
            default:
                if (col >= C::ColumnCount)   // Windows properties of the local item
                    return ShellProps::value(e.path, e.modified, col - C::ColumnCount);
                break;
            }
        }
    }
    if (role == Qt::DecorationRole && col == C::Name) {
        if (e.isDir) return m_dirIcon;
        static QMimeDatabase db;
        const QMimeType t = db.mimeTypeForFile(e.name, QMimeDatabase::MatchExtension);
        const QIcon themed = QIcon::fromTheme(t.iconName(), QIcon::fromTheme(t.genericIconName()));
        return themed.isNull() ? m_fileIcon : themed;
    }
    if (role == Qt::TextAlignmentRole)
        return int((C::rightAligned(col) ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    if (role == Qt::ToolTipRole && e.isLink && col == C::Name) return tr("Link");
    if (role != Qt::DisplayRole && role != Qt::EditRole) return {};
    const QLocale loc;
    const int dot = e.name.lastIndexOf('.');
    const QString suffix = (!e.isDir && dot > 0) ? e.name.mid(dot + 1) : QString();
    const bool archive = isArchive();
    const Remote::Location l = archive ? Remote::Location() : Remote::Location::parse(m_url);
    switch (col) {
    case C::Name:        return e.name;
    case C::Size:        return e.isDir ? folderSizeText(pathAt(idx.row()), col) : sizeColumnText(e.size, col);
    case C::Type:        return typeText(e);
    case C::Modified:    return e.modified.isValid() ? loc.toString(e.modified, QLocale::ShortFormat) : QString();
    case C::Attr:        return Remote::permString(e);
    case C::Ext:         return suffix;
    case C::Created:     return QString();   // SFTP has no creation time
    case C::Accessed:    return e.accessed.isValid() ? loc.toString(e.accessed, QLocale::ShortFormat) : QString();
    case C::Path:        return pathAt(idx.row());
    case C::Location:    return m_url;
    case C::Parent:      return Vfs::fileName(m_url);
    case C::PathLength:  return archive ? int(pathAt(idx.row()).size()) : int(Remote::join(l.path, e.name).size());
    case C::ModDate:     return e.modified.isValid() ? loc.toString(e.modified.date(), QLocale::ShortFormat) : QString();
    case C::ModTime:     return e.modified.isValid() ? loc.toString(e.modified.time(), QLocale::ShortFormat) : QString();
    case C::ModRelative: return Utils::relativeTime(e.modified);
    case C::SizeBytes: case C::SizeKB:
        return e.isDir ? folderSizeText(pathAt(idx.row()), col) : sizeColumnText(e.size, col);
    case C::Owner:       return e.owner;
    case C::Group:       return e.group;
    case C::Perms:       return QStringLiteral("%1").arg(e.perms, 4, 8, QLatin1Char('0'));
    }
    return {};
}

Qt::ItemFlags RemoteModel::flags(const QModelIndex& idx) const
{
    const bool writable = !isArchive();   // archives are read-only
    if (!idx.isValid()) return writable && !isResults() ? Qt::ItemIsDropEnabled : Qt::NoItemFlags;   // find results are no folder
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemNeverHasChildren;
    if (writable && m_rows.at(idx.row()).isDir) f |= Qt::ItemIsDropEnabled;
    if (writable && idx.column() == 0) f |= Qt::ItemIsEditable;   // in-place rename (file.rename does it)
    return f;
}

QStringList RemoteModel::mimeTypes() const { return {QStringLiteral("text/uri-list")}; }

QMimeData* RemoteModel::mimeData(const QModelIndexList& indexes) const
{
    QList<QUrl> urls;
    QStringList inArchive;
    QSet<int> rows;
    for (const QModelIndex& i : indexes) {
        if (!i.isValid() || rows.contains(i.row())) continue;
        rows.insert(i.row());
        if (isResults()) { urls << QUrl::fromLocalFile(pathAt(i.row())); continue; }
        if (isArchive()) {   // paths inside the archive: unpacked only when another program asks
            inArchive << pathAt(i.row());
            continue;
        }
        const Remote::Location l = Remote::Location::parse(pathAt(i.row()));
        QUrl u;
        u.setScheme(QStringLiteral("sftp"));
        u.setHost(l.host);
        if (!l.user.isEmpty()) u.setUserName(l.user);
        if (l.port > 0) u.setPort(l.port);
        u.setPath(l.path);
        urls << u;
    }
    if (isArchive()) return new ArchiveMimeData(inArchive);
    auto* m = new QMimeData;
    m->setUrls(urls);
    return m;
}

QIcon RemoteModel::localIcon(const Remote::Entry& e) const
{
    if (e.isDir) return m_dirIcon;
    // the same icon for every file of a type, except types with an icon per file (.exe, .lnk, ...)
    static const QStringList perFile = FileModel::perFileIconSuffixes();
    const QString suffix = QFileInfo(e.name).suffix().toLower();
    const QString key = perFile.contains(suffix) ? e.path : QStringLiteral("*.") + suffix;
    auto it = m_localIcons.constFind(key);
    if (it != m_localIcons.constEnd()) return it.value();
    static QFileIconProvider provider;
    QIcon icon = provider.icon(QFileInfo(e.path));
    if (icon.isNull()) icon = m_fileIcon;
    if (m_localIcons.size() > 5000) m_localIcons.clear();
    m_localIcons.insert(key, icon);
    return icon;
}
