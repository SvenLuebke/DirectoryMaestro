#pragma once
#include "DisplayConfig.h"

#include <QStringList>
#include <QTimer>
#include <QPersistentModelIndex>
#include <QVariantMap>
#include <QWidget>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QModelIndex;
class FileView;
class FileIconView;
class QAbstractItemView;
class PathBar;
class QStackedWidget;
class FileModel;
class FileSortProxy;
class RemoteModel;

// One file display: path bar + detail list. Knows nothing about windows or tabs.
// The list is a FileModel (QFileSystemModel) behind a FileSortProxy; every index the
// view hands out is a proxy index.
class FilePane : public QWidget
{
    Q_OBJECT
public:
    // a locked tab: returns true when it took the navigation elsewhere (a new tab)
    void setLockGuard(std::function<bool(const QString& path)> g) { m_lockGuard = std::move(g); }
    struct Stats {
        int selDirs = 0, totDirs = 0, selFiles = 0, totFiles = 0;
        qint64 selBytes = 0, totBytes = 0;
    };

    explicit FilePane(const QString& path, QWidget* parent = nullptr);

    QString path() const { return m_path; }
    QStringList selectedPaths() const;
    QStringList selectedOrCurrentPaths() const;   // falls back to the focused item
    // Where Paste puts files: the folder shown; in the recursive view the selected folder (one), or
    // the folder the selected / focused item is in
    QString pasteTarget() const;
    QString currentItemPath() const;              // the focused item ("" if none)
    bool currentIsDir() const;                    // the focused item is a folder
    bool isFolder(const QString& path) const;     // a folder (local, or a row of the remote folder shown)
    // Remote folders (sftp://user@host/path): the list comes from a RemoteModel, loaded in the background.
    bool isRemote() const { return m_isRemote; }   // shown through the remote model: a server or an archive
    bool isArchive() const;                        // inside an archive (read-only)
    bool isResults() const;                        // showing find results (find:<n>), local files from many folders
    bool isServer() const { return m_isRemote && !isArchive(); }
    bool isLoading() const;                       // a remote folder is being read
    QString remoteError() const;                  // why the remote folder could not be read ("" if it could)
    static QString displayPath(const QString& path);
    // The path field's look for the active (SOURCE) pane and the others ("" = system colours)
    struct PathColors { QString activeBorder, activeBack, inactiveBorder, inactiveBack; };
    static void setPathColors(const PathColors& c);
    static PathColors pathColors();
    // the colours in use ("" resolved): border and background, active or not
    static QColor pathColor(bool active, bool background);
    bool isActive() const { return m_active; }   // native separators for local paths, URLs as they are
    Stats stats() const;
    // What the filter bar hides right now (zero when the bar is closed or "Show everything" is on).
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

    // Display format. applyDisplay() sets columns, sorting, double-click actions and the
    // recursive depth; with applyRecursiveDefault it also switches the recursive view on/off.
    void applyDisplay(const DisplayConfig& cfg, bool applyRecursiveDefault = false);
    DisplayConfig display() const;                // the pane's current columns/sort + its actions
    void sortBy(const QString& columnId, int order = -1);   // order: 0 asc, 1 desc, -1 toggle if same column
    bool isRecursive() const { return m_recursive; }
    void setRecursive(bool on);
    bool foldersFirst() const;
    void setFoldersFirst(bool on);

    // Item actions (used by the item.* commands and the double-click handler)
    void openCurrent();          // folder: go into it, file: open with the default application
    void toggleExpandCurrent();  // recursive view: expand/collapse the focused folder; else like openCurrent()

    FileView* view() const { return m_view; }        // the detail list (also holds the shared selection)
    FileIconView* iconView() const { return m_iconView; }
    QAbstractItemView* currentView() const;           // the one shown now
    // "details", "list", "icons" (small icons) or "thumbnails"; per pane, new panes use the default
    // from Preferences, layouts keep it.
    QString viewMode() const { return m_viewMode; }
    void setViewMode(const QString& mode);
    void setThumbnailSize(int px);
    // Text size of the file display in points (0 = the normal font); Ctrl+wheel changes it
    void setFontSize(int pt);
    int fontSize() const { return m_fontSize; }
    PathBar* pathBar() const { return m_pathBar; }
    void editPath();             // shows the path as text, selected, ready to type over (Ctrl+L, click on free space)
    void showPathButtons();      // back to the folder buttons
    void keepFailedPath(const QString& typed);   // the path field keeps a path that did not open
    bool editingPath() const;
    // The folders visited lately (RecentFolders), newest first, the shown one checked; a click goes there.
    // The arrow at the end of the path field and Alt+Down open it.
    class QMenu* historyMenu(QWidget* parent);
    void showHistoryMenu();

    // Filter bar (opened by typing the filter key, "*" by default): narrows the list while typing.
    void openFilterBar(const QString& initial = {});
    void closeFilterBar();                       // clears the filter too
    void setFilterText(const QString& text);
    QString filterText() const;
    bool filterBarVisible() const;

    // Runs the configured action of `button` ("double", "middle", "right", "back", "forward") for
    // `target` ("folder", "file", "empty"). Returns false if nothing is configured for it.
    bool runMouseAction(const QString& target, const QString& button);
    DisplayConfig::Action actionFor(const QString& target, const QString& button, const QModelIndex& idx) const;
    static QString buttonName(Qt::MouseButton b);   // "" for the left button and unknown ones

public slots:
    void goTo(const QString& path);
    void goUp();
    void goBack();
    void goForward();
    void refresh();
    void selectAll();
    void selectPath(const QString& path);
    // Opens the name editor on the current item (F2 / file.rename). False: nothing to edit (no current
    // item, inside an archive). A changed name runs file.rename with {"path", "name"}.
    bool startRename(const QString& text = {});   // text: what the editor starts with ("" = the name)
    bool slowRenamePending() const { return m_slowTimer.isActive(); }   // "click, pause, click" is waiting
    bool isRenaming() const;   // makes it the current item (local folders; also once loaded)
    void invertSelection();
    void clearSelection();
    // Select (or deselect) the shown items whose name matches a wildcard pattern ("*.txt;*.md",
    // case-insensitive; "" = all). kind: 0 everything, 1 files only, 2 folders only. Returns how many.
    int selectMatching(const QString& pattern, bool select = true, int kind = 0);

signals:
    void pathChanged(const QString& path);
    void remoteLoaded();   // a remote folder was read (or failed: see remoteError())
    void statsChanged();
    void currentItemChanged();   // the focused item moved
    void activated();   // user focused / clicked into this pane
    void jobEnqueued(); // a drop started a copy/move job
    void recursiveChanged(bool on);
    void viewModeChanged(const QString& mode);
    void foldersFirstChanged(bool on);
    // A double-click (or Enter) asks for a configured command. The owner runs it with this pane as SOURCE.
    // If nobody is connected, the pane handles item.open, item.toggleExpand and nav.up itself.
    void commandRequested(const QString& command, const QVariantMap& args);

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;
    void mousePressEvent(QMouseEvent* e) override;

private:
    bool m_active = false;
    void slowClickEvent(QAbstractItemView* v, QEvent* ev);
    QTimer m_slowTimer;
    std::function<bool(const QString&)> m_lockGuard;
    QPersistentModelIndex m_slowIdx;
    QPoint m_slowPress;
    bool m_slowArmed = false;
private:
    bool navigate(const QString& path, bool record);
    // A folder on a network share: the share is asked on a worker thread first ("Connecting to ..." after a
    // moment), then navigate() runs; a server that does not answer never blocks the window.
    void goWhenReachable(const QString& path, const QString& root, bool record);
    int m_navGen = 0;            // raised by every navigation: a late network answer is dropped
    bool m_netChecked = false;   // navigate() after the share answered: no second check
    bool m_netWaiting = false;   // a network check is out (its banner may be showing)
    void onItemActivated(const QModelIndex& idx);
    void runAction(const DisplayConfig::Action& a);
    void scheduleStats(bool totalsChanged = true);
    void updateFilterCounts();
    void rememberFilter();
    void applyColumns(const QList<DisplayConfig::ColumnSpec>& cols);
    void expandChildren(const QModelIndex& parent, int first, int last, int level);
    void processExpandQueue();   // a slice of the recursive view's work, so the window stays usable
    void stopExpanding();
    int levelOf(const QModelIndex& proxyIdx) const;   // root = 0, its rows = 1, ...; -1 outside the root
    void forEachVisibleRow(const std::function<void(const QModelIndex&)>& fn) const;
    void showHeaderMenu(const QPoint& pos);
    QString pathOf(const QModelIndex& proxyIdx) const;
    bool isDirIndex(const QModelIndex& proxyIdx) const;
    bool navigateRemote(const QString& url, bool record);
    void showVirtual(const QString& path, bool record, const QString& waitText);
    void openArchiveFile(const QString& path);
    void setRemoteMode(bool on);
    void showBanner(const QString& text, bool error);
    void setBannerAction(const QString& label, std::function<void()> run);   // for the message shown now
    void openRemoteFile(const QString& url);
    void record(const QString& p);
    void setRootIndex(const QModelIndex& idx);

    class PathEdit* m_pathEdit;
    PathBar* m_pathBar;
    QStackedWidget* m_pathStack;   // the folder buttons, or the text field while typing a path
    QString m_failedPath;          // a path typed that could not be opened: stays in the field until another folder opens
    QWidget* m_filterBar;
    QComboBox* m_filterCombo;
    QLineEdit* m_filterEdit;   // the combo's editor
    QCheckBox* m_showAll;
    QLabel *m_fbFiles, *m_fbDirs, *m_fbHiddenFiles, *m_fbHiddenDirs;
    QString m_filterKey = QStringLiteral("*");
    bool m_filterFolders = true;
    FileView* m_view;
    FileIconView* m_iconView;
    QStackedWidget* m_viewStack;
    QString m_viewMode = QStringLiteral("details");
    FileModel* m_model;
    FileSortProxy* m_proxy;
    RemoteModel* m_remote;
    QLabel* m_banner;          // "Connecting to ...", or why a remote folder could not be read
    class QToolButton* m_bannerAction = nullptr;   // a button for what can be done about the message ("Open as Drive")
    QString m_bannerActionFor;     // the message it belongs to: another message hides it
    std::function<void()> m_bannerRun;
    bool m_isRemote = false;
    bool m_locationAdded = false;   // find results: the Location column was added for them
    QString m_path;
    QStringList m_history;
    int m_histPos = -1;
    bool m_showHidden = false;
    bool m_recursive = false;
    int m_depth = 3;
    int m_fontSize = 0;
    QTimer* m_fontSave = nullptr;   // Ctrl+wheel: the size becomes the default a moment after the last notch
    QMap<QString, DisplayConfig::Action> m_mouse;   // see DisplayConfig::mouse
    QList<DisplayConfig::FileType> m_fileTypes;      // see DisplayConfig::fileTypes
    QTimer m_statsTimer;
    QTimer m_refilterTimer;
    // recursive view: folders waiting to be opened, worked off in short slices (a drive root has
    // tens of thousands); the folders themselves are read by QFileSystemModel's own worker thread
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
    mutable bool m_totalsDirty = true;      // folder totals are cached; selection stats are cheap
    mutable int m_totDirs = 0, m_totFiles = 0;
    mutable qint64 m_totBytes = 0;
};
