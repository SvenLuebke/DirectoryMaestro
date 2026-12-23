// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QCache>
#include <QFileSystemModel>
#include <QIcon>
#include <QImage>
#include <QSet>
#include <QThreadPool>
#include <functional>
#include <QRegularExpression>
#include <QSortFilterProxyModel>

// QFileSystemModel plus our own columns (see DisplayConfig::Column for the logical order).
class FileModel : public QFileSystemModel
{
    Q_OBJECT
public:
    explicit FileModel(QObject* parent = nullptr);
    ~FileModel() override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    QVariant data(const QModelIndex& idx, int role = Qt::DisplayRole) const override;
    // names can be edited in place; the change goes to file.rename, never to setData (the model stays read-only)
    Qt::ItemFlags flags(const QModelIndex& idx) const override;

    // Files with an icon of their own (.exe, .lnk, .ico, ... on Windows) get it from a worker thread:
    // reading it can take long (big executables, network drives, virus scanners), and Qt would do that
    // on the GUI thread while painting. Until it is there a generic file icon is shown; loaded icons
    // are cached. The loader returns the icon in one or more sizes. Without a loader (the default
    // outside Windows) every icon comes from QFileSystemModel as usual.
    using IconLoader = std::function<QList<QImage>(const QString& path)>;
    void setAsyncIcons(const QStringList& suffixes, IconLoader loader);
    static QStringList perFileIconSuffixes();   // exe, lnk, ico, ...
    int pendingIcons() const { return int(m_pending.size()); }

private:
    void folderSizeChanged(const QString& path);
    void svnChanged(const QString& folder);
    void propsChanged(const QStringList& paths);
    QVariant asyncIcon(const QModelIndex& idx) const;

    QSet<QString> m_iconSuffixes;
    IconLoader m_loader;
    mutable QCache<QString, QIcon> m_icons{4000};
    mutable QSet<QString> m_pending;
    mutable int m_iconSeq = 0;
    mutable QThreadPool m_iconPool;
    QIcon m_placeholder;
};

// Sorts any column (QFileSystemModel itself can only sort its own four), with
// natural name order ("file2" before "file10") and optional folders-first.
// Works for the flat list and for the recursive view (each level is sorted).
// Natural, case-insensitive order: "file2" < "File3" < "file10". Own code instead of
// QCollator, whose numeric mode is not available on every platform/locale backend.
int naturalCompare(const QString& a, const QString& b);

class RemoteModel;

// The text of a size in one of the Size columns: "Size (bytes)" exact, "Size (KB)" in KB, and "Size" as
// Preferences > Columns says ("auto" = 1.2 MB, "bytes" = 1,234,567, "kb" = 1,206 KB). Local, remote and
// archive folders, files and folder sizes all use it, so the units are the same everywhere.
QString sizeColumnText(qint64 bytes, int col);
void setSizeColumnFormat(const QString& format);
QString sizeColumnFormat();

// Folder rows in the Size columns: the "Get Folder Size" result (FolderSize), "..." while it runs.
QString folderSizeText(const QString& path, int col);
qint64 folderSizeOf(const QString& path);   // -1: not calculated
QString svnText(const QString& path, int col);   // the SVN columns of a local item (SvnStatus)

class FileSortProxy : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit FileSortProxy(FileModel* source, QObject* parent = nullptr);

    FileModel* fileModel() const { return m_fs; }
    // Remote folders: the proxy switches its source between the FileModel and a RemoteModel.
    void setRemoteModel(RemoteModel* m) { m_remote = m; }
    void setRemoteActive(bool on);
    bool remoteActive() const;
    void setFoldersFirst(bool on);
    bool foldersFirst() const { return m_foldersFirst; }

    // Filter bar: only entries below rootPath whose name matches stay visible. Plain text matches
    // anywhere in the name (case-insensitive); with * or ? it is a wildcard pattern for the whole name.
    // The folder itself and its parents are never filtered (the view's root must stay valid).
    // recursiveDepth > 0 (recursive view): a folder stays when something inside it matches; folders
    // within that depth that are not read yet stay until they are, so their content can be checked.
    void setFilter(const QString& text, bool filterFolders, int recursiveDepth);
    void refilter();
    QString filterText() const { return m_filter; }
    void setRootPath(const QString& path) { m_root = path; }
    bool matches(const QString& fileName) const;

protected:
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:

    bool remoteLessThan(const QModelIndex& left, const QModelIndex& right) const;

    FileModel* m_fs;
    RemoteModel* m_remote = nullptr;
    bool m_foldersFirst = true;
    QString m_filter;
    QRegularExpression m_wildcard;     // valid only for patterns with * or ?
    bool m_filterFolders = true;
    QString m_root;
    int m_depth = 0;
};
