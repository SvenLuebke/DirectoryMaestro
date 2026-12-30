// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "DisplayConfig.h"

#include <QStringList>
#include <QTimer>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QVariantMap>
#include <QWidget>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QToolButton;
class QModelIndex;
class FileView;
class FileIconView;
class QAbstractItemView;
class PathBar;
class QStackedWidget;
class QHBoxLayout;
class QAction;
class FileModel;
class FileSortProxy;
class RemoteModel;

/// One file display: path bar + detail list. Knows nothing about windows or tabs.
/// The list is a FileModel (QFileSystemModel) behind a FileSortProxy; every index the
/// view hands out is a proxy index.
// Each function is described at its definition in FilePane.cpp.
class FilePane : public QWidget
{
    Q_OBJECT
public:
    /// a locked tab: returns true when it took the navigation elsewhere (a new tab)
    void setLockGuard(std::function<bool(const QString& path)> g) { m_lockGuard = std::move(g); }
    struct Stats {
        int selDirs = 0, totDirs = 0, selFiles = 0, totFiles = 0;
        qint64 selBytes = 0, totBytes = 0;
    };

    explicit FilePane(const QString& path, QWidget* parent = nullptr);
    ~FilePane() override;

    QString path() const { return m_path; }
    bool compareColumnShown() const { return m_compareShown; }   // the Compare columns are there for a comparison
    QStringList selectedPaths() const;
    QModelIndexList selectedRowIndexes() const;
    QStringList selectedOrCurrentPaths() const;
    QStringList shownFolders() const;
    QString pasteTarget() const;
    QString currentItemPath() const;
    bool currentIsDir() const;
    bool isFolder(const QString& path) const;
    // Remote folders (sftp://user@host/path): the list comes from a RemoteModel, loaded in the background.

    bool isRemote() const { return m_isRemote; }   // shown through the remote model: a server or an archive
    bool isArchive() const;
    bool isResults() const;
    bool isServer() const { return m_isRemote && !isArchive(); }
    void showDisconnected(const QString& server);
    bool isLoading() const;
    QString remoteError() const;
    /// The path field's look for the active (SOURCE) pane and the others ("" = system colours)
    struct PathColors { QString activeBorder, activeBack, inactiveBorder, inactiveBack; };
    static void setPathColors(const PathColors& c);
    static PathColors pathColors();
    static QColor pathColor(bool active, bool background);
    bool isActive() const { return m_active; }   // the SOURCE pane of its window
    Stats stats() const;
    /// What the filter bar hides right now (zero when the bar is closed or "Show everything" is on).
    struct FilterStats {
        int files = 0, dirs = 0;          // shown
        int hidFiles = 0, hidDirs = 0;    // filtered out
        qint64 hidBytes = 0;
        bool active = false;              // a filter text is set
        bool showEverything = false;
    };
    FilterStats filterStats() const;
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    void setActive(bool on);
    void setPathBars(const QList<class QToolBar*>& bars, bool before);
    QList<class QToolBar*> pathBars() const;

    void applyDisplay(const DisplayConfig& cfg, bool applyRecursiveDefault = false);
    void applyDefaults(const DisplayConfig& cfg);
    DisplayConfig display() const;
    void sortBy(const QString& columnId, int order = -1);
    bool isRecursive() const { return m_recursive; }
    void setRecursive(bool on);
    bool foldersFirst() const;
    void setFoldersFirst(bool on);

    // Item actions (used by the item.* commands and the double-click handler)

    void openCurrent();
    void toggleExpandCurrent();

    FileView* view() const { return m_view; }        // the detail list (also holds the shared selection)
    FileIconView* iconView() const { return m_iconView; }
    QAbstractItemView* currentView() const;
    /// "details", "list", "icons" (small icons) or "thumbnails"; per pane, new panes use the default
    /// from Preferences, layouts keep it.
    QString viewMode() const { return m_viewMode; }
    void setViewMode(const QString& mode);
    void setThumbnailSize(int px);
    void setFontSize(int pt);
    int fontSize() const { return m_fontSize; }
    PathBar* pathBar() const { return m_pathBar; }
    void editPath();
    void showPathButtons();
    void keepFailedPath(const QString& typed);
    bool editingPath() const;
    class QMenu* historyMenu(QWidget* parent);
    void showHistoryMenu();

    // Filter bar (opened by typing the filter key, "*" by default): narrows the list while typing.

    void openFilterBar(const QString& initial = {}, bool focus = true);
    void closeFilterBar();
    bool filterPinned() const;
    void setFilterPinned(bool on);
    static QStringList filterHistory();
    static void setFilterHistory(const QStringList& texts);
    void setFilterText(const QString& text);
    QString filterText() const;
    bool filterBarVisible() const;

    bool runMouseAction(const QString& target, const QString& button);
    DisplayConfig::Action actionFor(const QString& target, const QString& button, const QModelIndex& idx) const;
    static QString buttonName(Qt::MouseButton b);

public slots:
    void goTo(const QString& path);
    void goUp();
    void goBack();
    void goForward();
    void refresh();
    void selectAll();
    void selectPath(const QString& path);
    int currentRow() const;
    int topRow(int* offset = nullptr) const;
    void selectRow(int row, int top = -1, int topOffset = 0);
    /// Opens the name editor on the current item (F2 / file.rename). False: nothing to edit (no current
    /// item, inside an archive). A changed name runs file.rename with {"path", "name"}.
    bool startRename(const QString& text = {});
    bool slowRenamePending() const { return m_slowTimer.isActive(); }   // "click, pause, click" is waiting
    bool isRenaming() const;
    void invertSelection();
    void clearSelection();
    int selectMatching(const QString& pattern, bool select = true, int kind = 0);

signals:
    void pathChanged(const QString& path);
    void remoteLoaded();   ///< a remote folder was read (or failed: see remoteError())
    void statsChanged();
    void currentItemChanged();   ///< the focused item moved
    void readAgain();            ///< the folder was read again (F5, after a job): its files may have changed
    void activated();   ///< user focused / clicked into this pane
    void jobEnqueued(); ///< a drop started a copy/move job
    void recursiveChanged(bool on);
    void viewModeChanged(const QString& mode);
    void foldersFirstChanged(bool on);
    /// A double-click (or Enter) asks for a configured command. The owner runs it with this pane as SOURCE.
    /// If nobody is connected, the pane handles item.open, item.toggleExpand and nav.up itself.
    void commandRequested(const QString& command, const QVariantMap& args);

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;
    void mousePressEvent(QMouseEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    bool m_active = false;
    void slowClickEvent(QAbstractItemView* v, QEvent* ev);
    QTimer m_slowTimer;
    QTimer m_serverTimer;   ///< reads a server folder again (DisplayConfig::serverRefreshSeconds; stopped: off)
    std::function<bool(const QString&)> m_lockGuard;
    QPersistentModelIndex m_slowIdx;
    QPoint m_slowPress;
    bool m_slowArmed = false;
    bool rightButtonEvent(QAbstractItemView* v, QEvent* ev);
    void dropFiles(const QStringList& sources, const QString& target, Qt::DropAction action, bool ask);
    QPointer<QAbstractItemView> m_rightView;   ///< pressed with the right button here: menu on release, drag on moving
    QPoint m_rightPress;
    QString m_rightTarget;                     ///< "file", "folder" or "empty" under the press
private:
    bool navigate(const QString& path, bool record);
    void goWhenReachable(const QString& path, const QString& root, bool record);
    int m_pendingRow = -1;       ///< selectRow while the folder is read: picked again when it is loaded
    int m_pendingTop = -1;       ///< selectRow's row for the top of the list (with m_pendingTopOffset)
    int m_pendingTopOffset = 0;
    bool m_pendingShown = false;  ///< the place was shown once: topRow reads the list itself again
    bool m_pendingLoaded = false; ///< the folder was read while the list was not on screen: done when it is
    bool showPendingRow();
    QString m_pendingPath;       ///< selectPath while its folder is read: picked when it is loaded (local or remote)
    bool pickPendingPath();
    QModelIndex indexOfPath(const QString& path) const;
    QModelIndex sourceIndexOfPath(const QString& path) const;
    void selectFolderLeft(const QString& from);
    void pendingLoaded();
    void clearPendingRow();
    int m_navGen = 0;            ///< raised by every navigation: a late network answer is dropped
    bool m_netChecked = false;   ///< navigate() after the share answered: no second check
    bool m_netWaiting = false;   ///< a network check is out (its banner may be showing)
    void onItemActivated(const QModelIndex& idx);
    void runAction(const DisplayConfig::Action& a);
    void scheduleStats(bool totalsChanged = true);
    void updateFilterCounts();
    void rememberFilter();
    void fillFilterHistory();
    void applyColumns(const QList<DisplayConfig::ColumnSpec>& cols);
    void expandChildren(const QModelIndex& parent, int first, int last, int level);
    void processExpandQueue();
    void stopExpanding();
    int levelOf(const QModelIndex& proxyIdx) const;
    void forEachVisibleRow(const std::function<void(const QModelIndex&)>& fn) const;
    void showHeaderMenu(const QPoint& pos);
    // A row's facts, for either model (local folders, or server / archive / find results): the only code
    // besides the folder handling itself that asks which model is shown. Code that works with rows uses these.
    QString pathOf(const QModelIndex& proxyIdx) const;
    bool isDirIndex(const QModelIndex& proxyIdx) const;
    QString pathOfSource(const QModelIndex& src) const;
    bool isDirSource(const QModelIndex& src) const;
    qint64 sizeOfSource(const QModelIndex& src) const;
    bool navigateRemote(const QString& url, bool record);
    void showVirtual(const QString& path, bool record, const QString& waitText);
    void openArchiveFile(const QString& path);
    void setRemoteMode(bool on);
    void showBanner(const QString& text, bool error);
    void setBannerAction(const QString& label, std::function<void()> run);
    void openRemoteFile(const QString& url);
    void record(const QString& p);
    void setRootIndex(const QModelIndex& idx);

    class PathEdit* m_pathEdit;
    PathBar* m_pathBar;
    QStackedWidget* m_pathStack;   ///< the folder buttons, or the text field while typing a path
    QWidget* m_pathFrame = nullptr;     ///< the coloured frame around the path and m_pathTools (setActive)
    QHBoxLayout* m_pathRow = nullptr;   ///< its layout: the path, m_pathSep, m_pathTools
    QWidget* m_pathSep = nullptr;       ///< the line between the path (with its drop-down) and the buttons
    QWidget* m_pathTools = nullptr;     ///< holds the window's bars beside the path (setPathBars)
    void updatePathSeparator();
    QString m_failedPath;          ///< a path typed that could not be opened: stays in the field until another folder opens
    QWidget* m_filterBar;
    QComboBox* m_filterCombo;
    QLineEdit* m_filterEdit;   ///< the combo's editor
    QCheckBox* m_showAll;
    QToolButton* m_filterPin;   ///< checked: the filter stays when an item is opened (another folder, a file)
    QLabel *m_fbFiles, *m_fbDirs, *m_fbHiddenFiles, *m_fbHiddenDirs;
    QString m_filterKey = QStringLiteral("*");
    bool m_filterFolders = true;
    bool m_filterCloseOnAction = true;
    bool m_selectFolderLeft = true;   ///< going up selects the subfolder left (DisplayConfig::selectFolderLeft)
    FileView* m_view;
    FileIconView* m_iconView;
    QStackedWidget* m_viewStack;
    QString m_viewMode = QStringLiteral("details");
    FileModel* m_model;
    FileSortProxy* m_proxy;
    RemoteModel* m_remote;
    class QFrame* m_bannerBox;   ///< the bar above the list: m_banner, then m_bannerAction and the close button beside it
    QLabel* m_banner;          ///< "Connecting to ...", or why a remote folder could not be read
    class QToolButton* m_bannerAction = nullptr;   ///< a button for what can be done about the message ("Open as Drive")
    QString m_bannerActionFor;     ///< the message it belongs to: another message hides it
    std::function<void()> m_bannerRun;
    bool m_isRemote = false;
    QList<DisplayConfig::ColumnSpec> m_folderColumns;  ///< the columns of folders (kept while find results are shown)
    QList<DisplayConfig::ColumnSpec> m_resultColumns;  ///< the columns of find results; empty: the folder ones with Location
    bool m_resultColumnsShown = false;                 ///< the header shows the columns of find results
    DisplayConfig m_defaults;                          ///< the saved settings last given to the pane (applyDefaults)
    QList<DisplayConfig::ColumnSpec> headerColumns() const;
    void updateCompareColumn();
    bool compareBoxClick(QEvent* ev);
    bool m_compareShown = false;   ///< the Compare column is shown for a comparison (not one of the configured columns)
    bool m_compareFiltered = false;   ///< the list was filtered for a comparison (FolderCompare::passes)
    bool m_compareTree = false;       ///< the recursive view was turned on for a comparison of subfolders
    bool m_following = false;         ///< scrolled or opened by the other list of a comparison: not reported back
    void reportCompareScroll();
    void scrollAlong(const QObject* source, const QStringList& paths, const QList<int>& tops);
    void reportCompareExpanded(const QModelIndex& folder, bool open);
    void expandAlong(const QObject* source, const QString& folder, bool open);
    bool m_recursiveBefore = false;   ///< the recursive view before that: back to it afterwards, and what is saved
    void showColumnSet();
    QString m_path;
    QStringList m_history;
    int m_histPos = -1;
    bool m_showHidden = false;
    bool m_recursive = false;
    int m_depth = 3;
    int m_fontSize = 0;
    QTimer* m_fontSave = nullptr;   ///< Ctrl+wheel: the size becomes the default a moment after the last notch
    QMap<QString, DisplayConfig::Action> m_mouse;   ///< see DisplayConfig::mouse
    QList<DisplayConfig::FileType> m_fileTypes;      ///< see DisplayConfig::fileTypes
    QTimer m_statsTimer;
    QTimer m_refilterTimer;
    /// recursive view: folders waiting to be opened, worked off in short slices (a drive root has
    /// tens of thousands); the folders themselves are read by QFileSystemModel's own worker thread
    struct PendingExpand { QPersistentModelIndex idx; int level; };
    QList<PendingExpand> m_expandQueue;
    QTimer m_expandTimer;
    int m_expandedFolders = 0;
    qint64 m_expandBannerAt = 0;
    bool m_expandBanner = false;
public:
    bool isExpandingRecursive() const { return !m_expandQueue.isEmpty(); }   // tests
    int recursiveFolderCount() const { return m_expandedFolders; }
private:
    mutable bool m_totalsDirty = true;      ///< folder totals are cached; selection stats are cheap
    mutable int m_totDirs = 0, m_totFiles = 0;
    mutable qint64 m_totBytes = 0;
};
