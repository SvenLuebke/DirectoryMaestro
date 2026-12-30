// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QHash>
#include <QJsonObject>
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
class ComparePanel;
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

/// A window: an independent top-level window. Every bar around the content
/// (including the "menu bar") is a configurable, movable QToolBar.
///
/// Source/destination works across windows: the window that was
/// activated last is the SOURCE, the one activated before it is the DEST.
/// (A window in dual-pane layout uses its own other pane as destination instead.)
// Each function is described at its definition in Window.cpp.
class Window : public QMainWindow
{
    Q_OBJECT
public:
    enum Role { NoRole, SourceRole, DestRole };

    static Window* openNew(const QString& path);
    static void reloadAllToolbars();

    FolderTab* currentTab() const;
    FolderTab* currentTab(int side) const;
    FilePane* source() const;
    FilePane* dest() const;
    /// Dual layout: two sides, each a row of tabs of its own. Both use the same TabArea / FolderTab /
    /// FilePane code; the window only tracks which side is active (SOURCE, coloured path field).
    bool isDual() const { return m_dual; }
    void setDual(bool on);
    int activeSide() const { return m_activeSide; }
    void setActiveSide(int side);
    int sideOf(const FolderTab* t) const;
    void folderToOther();
    void swapPanes();
    bool syncNavigation() const { return m_syncNav; }
    void setSyncNavigation(bool on);
    void setPathBars(const QList<QJsonObject>& bars);
    QList<FolderTab*> allTabs() const;
    Role role() const;
    void markActive();

    void newTab(const QString& path, int side = -1);
    void adoptTab(FolderTab* t, int index, int side = -1);
    FolderTab* releaseTab(FolderTab* t);
    bool moveTabTo(FolderTab* t, Window* dest, int index = -1);
    Window* detachTab(FolderTab* t, const QPoint& globalPos);
    static QMimeData* tabMimeData(FolderTab* t);
    void closeCurrentTab();
    void setShowHidden(bool on);
    bool showHidden() const { return m_showHidden; }
    /// View > Preview Pane: a dock showing the focused item of the SOURCE pane
    PreviewPane* preview() const { return m_preview; }
    QDockWidget* previewDock() const { return m_previewDock; }
    void setPreviewVisible(bool on);
    void updatePreview(bool again = false);
    void reloadToolbars();
    Q_INVOKABLE void showMessage(const QString& text, int ms = 4000);
    void showJobs();
    /// Find (Ctrl+F): the find panel docked at the bottom; opened, it looks in the source folder
    FindPanel* findPanel() const { return m_find; }
    QDockWidget* findDock() const { return m_findDock; }
    FindPanel* showFind();
    QDockWidget* compareDock() const { return m_compareDock; }
    ComparePanel* comparePanel() const { return m_compare; }
    ComparePanel* showCompare(const QString& left, const QString& right);
    void syncFindFolder(bool force = false);
    FilePane* showResults(const QString& url);
    void openToolbarEditor();
    void openPreferences(const QString& page = {});
    void runCommand(const QString& id, const QVariantMap& args);
    TabArea* tabs() const { return m_sides[m_activeSide]; }    // the active side's tabs
    TabArea* tabs(int side) const { return m_sides[side == 1 ? 1 : 0]; }
    bool moveTabToSide(FolderTab* t, int side, int index = -1);
    static void applyDisplayToAll(const DisplayConfig& cfg);
    static QList<Window*> all() { return s_all; }
    static Window* sourceWindow() { return s_mru.value(0, nullptr); }   // the SOURCE window (activated last)
    static QList<Window*> recentFirst() { return s_mru; }   // all windows, the one activated last first
    QString expandTitle(const QString& pattern) const;
    static QString titleTemplate();
    static QString statusTemplate();
    StatusInfo statusInfo() const;
    StatusInfo statusInfo(int side) const;
    /// every side has a status bar of its own under its file display (the right one shown in dual layout);
    /// messages (showMessage) appear in the active side's. -1: the active side
    StatusBarWidget* statusSections(int side = -1) const { return m_side[side < 0 ? m_activeSide : side == 1 ? 1 : 0].sections; }
    QStatusBar* statusBarOf(int side = -1) const { return m_side[side < 0 ? m_activeSide : side == 1 ? 1 : 0].bar; }

    // Used by ToolbarBuilder / CommandRegistry

    QMenu* createPopupMenu() override;
    void registerAction(QAction* a);
    void claimShortcut(QAction* a, const QString& sequence);
    void registerConfigToolbar(QToolBar* tb) { m_configBars << tb; }
    QList<QToolBar*> configBars() const;
    // the configured places (ToolbarBuilder::barPlacement) the bars were put in last: saved with the window state
    QString barPlacement() const { return m_barPlacement; }
    void setBarPlacement(const QString& key) { m_barPlacement = key; }
    void applyToolbarLock();
    bool restoreWindowState(const QByteArray& state, const QString& placedBy);
    void updateWindowTitle();
    void updateAdminNote();
    void registerDriveBar(QToolBar* tb) { m_driveBars << tb; }
    void refillDrives();

protected:
    bool event(QEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;

private:
    void setDockCorners();
    Window();
    ~Window() override;
    void updateStatus();
    void updateRole();
    void syncCheckedActions();
    void startTabDrag(int side, int index);
    void onTabMouse(int side, int index, const QString& button);
    void closeTabAt(int side, int index);
    void sideEmptied(int side);
    void updateActiveMarks();
    void requestFreeSpace(int side, const QString& path);
    void updateSideStatus(int side);
    void showSide1(bool on);
    void placePathActions(FolderTab* t, int side);
    void updatePathActions(const DisplayConfig* cfg = nullptr);
    void followOtherSide(FolderTab* t, const QString& path);
    static void updateAllRoles();

    static QList<Window*> s_all;   ///< every open window
    static QList<Window*> s_mru;   ///< most recently activated first
    static bool s_lockToolbars;    ///< DisplayConfig::lockToolbars
    static QString s_title;        ///< cached title template ("" = not loaded yet)
    static QString s_statusDef;    ///< cached status bar definition

    TabArea* m_sides[2];
    QSplitter* m_split;
    int m_activeSide = 0;
    bool m_dual = false;
    QDockWidget* m_jobsDock;
    QDockWidget* m_findDock;
    FindPanel* m_find;
    ComparePanel* m_compare;
    QDockWidget* m_compareDock;
    QString m_findSynced;   ///< the SOURCE folder last put into the find panel
    QDockWidget* m_previewDock;
    PreviewPane* m_preview;
    bool m_showHidden = false;

    /// a side: its tabs above its status bar, in a column of m_split. Free space is looked up on a worker
    /// thread (statfs can block on network mounts).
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
    QString m_barPlacement;
    QList<QPointer<QToolBar>> m_driveBars;
    class QLabel* m_adminLabel = nullptr;
    class QToolButton* m_adminEnd = nullptr;
    bool m_adminShown = false;   // the two above are in the left status bar (only while administrator mode is on)
    QList<QAction*> m_actions;
    QList<QJsonObject> m_pathBars;                // the bars beside every path field ("area": "path"; setPathBars)
    bool m_syncNav = false;                       // synchronized navigation (layout.syncNavigation)
    bool m_pathButtonsInner = false;              // DisplayConfig::pathButtonsInner, as last applied
    QHash<const FolderTab*, QString> m_seenPath;  // each tab's last folder: what a change is compared with
    QHash<const FolderTab*, QString> m_syncExpect;   // where the window itself sent a tab: not followed back
    QSet<QString> m_usedShortcuts;
};
