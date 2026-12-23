// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QPointer>
#include <QDockWidget>
#include <QElapsedTimer>

class FolderTreeModel;
class QTreeView;
class Window;

// Window > Folder Tree: the folders of the computer as a tree, in a dock: at a side of a window, or
// floating as a window of its own (double-click the title, or drag it out). It follows the
// SOURCE: activating a window, clicking the other side of a dual window, switching tabs or opening a
// folder selects that folder in the tree. Clicking a folder in the tree opens it in the SOURCE pane.
// Remote folders (SFTP, archives) are not in the tree; it keeps its place then.
class FolderTreeWindow : public QDockWidget
{
    Q_OBJECT
public:
    // Opens it (docked at the left of `host`, or of the SOURCE window), or shows it again where it is.
    static FolderTreeWindow* showWindow(Window* host = nullptr);
    static void hostClosing(Window* l);              // the window it is docked in closes: it moves on
    // Layouts: the tree belongs to `l` (created there, or moved over from another window), not shown yet;
    // the window state of the layout then puts it in its place
    static FolderTreeWindow* attachTo(Window* l);
    // Restart: a window that closes notes whether the tree is open ("window/folderTree" in QSettings);
    // the first window of the next run brings it back (before its window state puts it in its place)
    static void rememberOpen();
    static void restoreAtStart(Window* first);
    static void resetStartForTests() { s_startDone = false; }
    static FolderTreeWindow* instance() { return s_instance; }
    static void sourceChanged();                     // Window: the SOURCE pane may have changed

    QString currentPath() const;                     // the folder selected in the tree
    QString followedPath() const { return m_target; }   // the SOURCE folder it was last told about
    QTreeView* view() const { return m_view; }

private:
    explicit FolderTreeWindow(QWidget* parent);
    ~FolderTreeWindow() override;
    void follow();                 // selects the SOURCE folder
    void reveal();                 // expands and scrolls to m_target as far as it is loaded
    void keepInView();             // rows arrived: m_target back into view (only shortly after reveal)
    void showLevel(const QModelIndex& idx);   // sideways: the row and two levels above it in view
    void openInSource(const QString& path);
    void drivesChanged();          // the drive scan: network drives became reachable or not

    static QPointer<FolderTreeWindow> s_instance;
    static bool s_startDone;
    FolderTreeModel* m_model;
    QTreeView* m_view;
    QString m_target;
    bool m_syncing = false;        // the tree is being moved to the SOURCE folder: no navigation back
    bool m_pending = false;        // follow() is already queued
    QElapsedTimer m_keepSince;     // since the tree last went to m_target: rows loading above it push it away
    bool m_keepQueued = false;     // a scroll back to it is queued
};
