// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QPersistentModelIndex>
#include <QItemSelection>
#include <QPointer>
#include <QTimer>
#include <QTreeView>
#include <functional>

class QMimeData;
class QRubberBand;

// The detail list of a pane. Adds drag & drop of files: dragging out (to other
// panes, windows or applications) and dropping in. A drop never copies by itself;
// it emits filesDropped() so the operation goes through the job queue.
class FileView : public QTreeView
{
    Q_OBJECT
public:
    explicit FileView(QWidget* parent = nullptr);
    void setCurrentDir(const QString& dir) { m_currentDir = dir; }
    // What a row is, asked of the pane (the same for local, SFTP, archive and find results)
    using PathOf = std::function<QString(const QModelIndex& idx)>;
    using IsDir = std::function<bool(const QModelIndex& idx)>;
    void setItemTests(PathOf pathOf, IsDir isDir) { m_pathOf = std::move(pathOf); m_isDir = std::move(isDir); }

    // Hit testing: with selectByName, only the icon + name of a row count as the item;
    // the rest of the row behaves like empty space (click deselects, double-click = empty-space action).
    void setSelectByName(bool on) { m_selectByName = on; }
    bool selectByName() const { return m_selectByName; }
    QModelIndex indexAt(const QPoint& p) const override;
    QRect nameRect(const QModelIndex& idx) const;   // icon + name of a row, in viewport coordinates
    bool isBandSelecting() const { return m_banding; }
    bool startEdit(const QModelIndex& i) { return edit(i, AllEditTriggers, nullptr); }   // in-place rename

    // Alternating row colours for every Details view (Preferences > Views): on or off, and the colour
    // ("" = automatic: 5 % of the text colour into the background, so it suits light and dark themes).
    // Over a backdrop picture the stripes are half transparent.
    static void setRowColors(bool on, const QString& color);
    static QColor rowColor(const QPalette& pal, QPalette::ColorGroup g = QPalette::Active);   // the one used now
    void applyRowColors();

signals:
    // ask: dragged with the right button; the pane asks what to do (Copy here / Move here), action proposed
    void filesDropped(const QStringList& sources, const QString& targetDir, Qt::DropAction action, bool ask);
    void emptyDoubleClicked();   // double-click below / beside the rows
    void fontSizeStep(int steps);   // Ctrl+wheel: larger (+) or smaller (-) text


protected:
    void startDrag(Qt::DropActions supported) override;   // the picture follows Preferences (DragImage)
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;   // a backdrop stays put: no blitting then
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;   // Ctrl+wheel: font size
    // Rectangle selection: dragging from free space draws a rectangle; every row whose name
    // touches it is selected (Ctrl/Shift: added to the selection there was before).
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void changeEvent(QEvent* e) override;   // theme changed: the automatic row colour follows

public:
    // Shared with FileIconView: the dragged items (local paths and sftp:// URLs), and copy or move.
    static QStringList localPaths(const QMimeData* mime);
    static Qt::DropAction chooseAction(const QDropEvent* e, const QStringList& sources, const QString& target);
    // Shared with FileIconView: the steps of a drag over a file view, the drop frame, the background picture,
    // Ctrl+wheel (each function is described at its definition in FileView.cpp)
    static void dragEntered(QDragEnterEvent* e, const QString& currentDir);
    static Qt::DropAction dragMoved(QDragMoveEvent* e, const QStringList& src, const QString& target, QWidget* viewport);
    static Qt::DropAction dropped(QDropEvent* e, const QStringList& src, const QString& target, bool* ask);
    static void showHit(QPersistentModelIndex& hit, const QModelIndex& now, QWidget* viewport);
    static void dragEnded(QPersistentModelIndex& hit, QWidget* viewport);
    static void paintBackdrop(QWidget* viewport);
    static void paintHit(QWidget* viewport, const QRect& r);
    static void backdropScrolled(QWidget* viewport);
    static int fontWheelSteps(QWheelEvent* e, int* rest);
    // Where a drop on the row idx goes, for both views: a folder row (not one of those dragged), for a file
    // row in a subfolder of the recursive view its folder, else the pane's folder (currentDir).
    // hit: the row to highlight (none for the pane's folder).
    static QString dropTargetAt(const QModelIndex& idx, const QModelIndex& root, const QStringList& sources,
                                const QString& currentDir, const PathOf& pathOf, const IsDir& isDir, QModelIndex* hit);

private:
    QString dropTarget(const QPoint& pos, const QStringList& sources, QModelIndex* hit) const;

    QString m_currentDir;
    PathOf m_pathOf;
    IsDir m_isDir;
    int m_fontWheelRest = 0;   // Ctrl+wheel: parts of a notch from high-resolution wheels
    bool m_selectByName = false;
    void updateBand();
    void bandAutoScroll();
    QPoint contentOffset() const { return QPoint(horizontalOffset(), verticalOffset()); }

    bool m_banding = false;
    QPoint m_bandOrigin;            // content coordinates (viewport + scroll offset)
    QPoint m_bandLast;              // last mouse position, viewport coordinates
    QItemSelection m_bandBase;      // kept selection (Ctrl/Shift)
    QPointer<QRubberBand> m_band;
    QTimer m_bandScroll;
    QPersistentModelIndex m_hit;   // folder row under the cursor, highlighted while dragging
};
