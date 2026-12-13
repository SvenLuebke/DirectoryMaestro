#pragma once
#include <QElapsedTimer>
#include <QList>
#include <QMainWindow>
#include <QPointer>
#include <QSet>
#include <QToolBar>
#include <QVariantMap>

struct DisplayConfig;
struct StatusInfo;
class StatusBarWidget;

class QAction;
class QDockWidget;
class FindPanel;
class QLabel;
class QMenu;
class QMimeData;
class QProgressBar;
class QSplitter;
class QStatusBar;
class TabArea;
class FilePane;
class FolderTab;
class PreviewPane;

// A window: an independent top-level window. Every bar around the content
// (including the "menu bar") is a configurable, movable QToolBar.
//
// Source/destination works across windows: the window that was
// activated last is the SOURCE, the one activated before it is the DEST.
// (A window in dual-pane layout uses its own other pane as destination instead.)
class Window : public QMainWindow
{
    Q_OBJECT
public:
    enum Role { NoRole, SourceRole, DestRole };

    static Window* openNew(const QString& path);
    static void reloadAllToolbars();

    FolderTab* currentTab() const;              // of the active side
    FolderTab* currentTab(int side) const;      // 0 = left, 1 = right
    FilePane* source() const;   // the pane file operations take their files from (active side)
    FilePane* dest() const;     // where they go: the other side in dual layout, else the DEST window's source pane
    // Dual layout: two sides, each a row of tabs of its own. Both use the same TabArea / FolderTab /
    // FilePane code; the window only tracks which side is active (SOURCE, coloured path field).
    bool isDual() const { return m_dual; }
    void setDual(bool on);          // off keeps the right side's tabs for the next time
    int activeSide() const { return m_activeSide; }
    void setActiveSide(int side);
    int sideOf(const FolderTab* t) const;   // -1: not a tab of this window
    QList<FolderTab*> allTabs() const;
    Role role() const;
    void markActive();          // makes this window the SOURCE (called when the window is activated)

    void newTab(const QString& path, int side = -1);               // side < 0: the active side
    void adoptTab(FolderTab* t, int index, int side = -1);         // index < 0: at the end
    FolderTab* releaseTab(FolderTab* t);                            // closes the window if it was the last tab
    bool moveTabTo(FolderTab* t, Window* dest, int index = -1);     // drag & drop between windows
    Window* detachTab(FolderTab* t, const QPoint& globalPos);       // tab -> new window of its own
    static QMimeData* tabMimeData(FolderTab* t);                    // what a tab drag carries
    void closeCurrentTab();
    void setShowHidden(bool on);
    bool showHidden() const { return m_showHidden; }
    // View > Preview Pane: a dock showing the focused item of the SOURCE pane
    PreviewPane* preview() const { return m_preview; }
    QDockWidget* previewDock() const { return m_previewDock; }
    void setPreviewVisible(bool on);
    void updatePreview();
    void reloadToolbars();
    Q_INVOKABLE void showMessage(const QString& text, int ms = 4000);
    void showJobs();
    // Find (Ctrl+F): the find panel docked at the bottom; opened, it looks in the source folder
    FindPanel* findPanel() const { return m_find; }
    QDockWidget* findDock() const { return m_findDock; }
    FindPanel* showFind();
    void syncFindFolder(bool force = false);   // the find folder follows the SOURCE folder unless "Keep" is on
    // Shows find results (FindResults, "find:<n>") in a tab: the current one if it shows find results
    // already, else another unlocked find-results tab of this window, else a new tab. Returns its pane.
    FilePane* showResults(const QString& url);
    void openToolbarEditor();
    void openPreferences(const QString& page = {});
    void runCommand(const QString& id, const QVariantMap& args);
    TabArea* tabs() const { return m_sides[m_activeSide]; }    // the active side's tabs
    TabArea* tabs(int side) const { return m_sides[side == 1 ? 1 : 0]; }
    bool moveTabToSide(FolderTab* t, int side, int index = -1);   // left <-> right in this window
    static void applyDisplayToAll(const DisplayConfig& cfg);   // after the preferences were saved
    static QList<Window*> all() { return s_all; }
    static Window* sourceWindow() { return s_mru.value(0, nullptr); }   // the SOURCE window (activated last)
    // Fills in a title template (same codes as the status bar: {dir}, {name}, {tab}, {tabs}, {tf}, {ls}...).
    QString expandTitle(const QString& pattern) const;
    static QString titleTemplate();
    static QString statusTemplate();    // the status bar definition in use
    // current values for the status bar / title codes: of the active side, or of side 0 (left) / 1 (right)
    StatusInfo statusInfo() const;
    StatusInfo statusInfo(int side) const;
    // every side has a status bar of its own under its file display (the right one shown in dual layout);
    // messages (showMessage) appear in the active side's. -1: the active side
    StatusBarWidget* statusSections(int side = -1) const { return m_side[side < 0 ? m_activeSide : side == 1 ? 1 : 0].sections; }
    QStatusBar* statusBarOf(int side = -1) const { return m_side[side < 0 ? m_activeSide : side == 1 ? 1 : 0].bar; }

    // Used by ToolbarBuilder / CommandRegistry
    QMenu* createPopupMenu() override;   // bars to show/hide + Customize (Alt+right-click on a bar)
    void registerAction(QAction* a);
    void claimShortcut(QAction* a, const QString& sequence);
    void registerConfigToolbar(QToolBar* tb) { m_configBars << tb; }
    void applyToolbarLock();
    void updateWindowTitle();   // the title template, with the administrator note in front
    void updateAdminNote();   // movable / floatable as Lock Toolbars says
    void registerDriveBar(QToolBar* tb) { m_driveBars << tb; }

protected:
    bool event(QEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void paintEvent(QPaintEvent* e) override;   // the window backdrop (Backdrop.h)
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;

private:
    Window();
    ~Window() override;
    void updateStatus();
    void updateRole();
    void syncCheckedActions();
    void startTabDrag(int side, int index);
    void onTabMouse(int side, int index, const QString& button);
    void closeTabAt(int side, int index);
    void sideEmptied(int side);     // its last tab left: dual off, or the window closes
    void updateActiveMarks();   // checkable buttons that mirror per-pane state (recursive view)
    void requestFreeSpace(int side, const QString& path);
    void updateSideStatus(int side);   // its sections, and its free space when that is getting old
    void showSide1(bool on);           // the right side's tabs and status bar
    static void updateAllRoles();

    static QList<Window*> s_all;   // every open window
    static QList<Window*> s_mru;   // most recently activated first
    static bool s_lockToolbars;    // DisplayConfig::lockToolbars
    static QString s_title;        // cached title template ("" = not loaded yet)
    static QString s_statusDef;    // cached status bar definition

    TabArea* m_sides[2];
    QSplitter* m_split;
    int m_activeSide = 0;
    bool m_dual = false;
    QDockWidget* m_jobsDock;
    QDockWidget* m_findDock;
    FindPanel* m_find;
    QString m_findSynced;   // the SOURCE folder last put into the find panel
    QDockWidget* m_previewDock;
    PreviewPane* m_preview;
    bool m_showHidden = false;

    // a side: its tabs above its status bar, in a column of m_split. Free space is looked up on a worker
    // thread (statfs can block on network mounts).
    struct Side {
        QWidget* column = nullptr;
        QStatusBar* bar = nullptr;   // under the file display, not under the side toolbars
        StatusBarWidget* sections = nullptr;
        QString freePath;
        QElapsedTimer freeAge;
        qint64 freeAvail = -1, freeTotal = 0;
        QString diskRoot, diskLabel, fileSystem;
        int freeGen = 0;
    };
    Side m_side[2];

    QList<QPointer<QToolBar>> m_configBars;
    QList<QPointer<QToolBar>> m_driveBars;
    class QLabel* m_adminLabel = nullptr;
    class QToolButton* m_adminEnd = nullptr;
    QList<QAction*> m_actions;
    QSet<QString> m_usedShortcuts;
};
