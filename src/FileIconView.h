// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QListView>
#include <QPersistentModelIndex>
#include "InlineRename.h"
#include <QStyledItemDelegate>
#include <QTimer>
#include <functional>

class Thumbnailer;

// The other ways to show a folder besides the detail list (FileView):
//   List        small icons with names, in columns from top to bottom
//   Icons       small icons with names, in rows from left to right
//   Thumbnails  previews in a grid (images and media; others show their icon large)
// Shares model and selection with the pane's FileView, so selection, focus item and every
// command work the same in all modes. Drops behave like in FileView (they become jobs).
class FileIconView : public QListView
{
    Q_OBJECT
public:
    enum Mode { List, Icons, Thumbnails };
    // For a row: its path and a stamp that changes when the file changes ("" stamp = no preview).
    using ItemInfo = std::function<QPair<QString, QString>(const QModelIndex& idx)>;
    using IsDir = std::function<bool(const QModelIndex& idx)>;

    explicit FileIconView(QWidget* parent = nullptr);
    bool startEdit(const QModelIndex& i) { return edit(i, AllEditTriggers, nullptr); }   // in-place rename
    void setMode(Mode m);
    Mode mode() const { return m_mode; }
    void setThumbnailSize(int px);
    int thumbnailSize() const { return m_thumbSize; }
    // Thumbnails: the shape of the picture area ("square", "4:3", "3:2", "16:9"; landscape photos fill a
    // wide one instead of leaving a band above them) and the space between the thumbnails in pixels.
    void setThumbnailLayout(const QString& shape, int gap);
    QString thumbnailShape() const { return m_thumbShape; }
    int thumbnailGap() const { return m_thumbGap; }
    // the picture area of a thumbnail: thumbnailSize() wide, as high as the shape makes it
    QSize thumbnailBox() const;
    static int shapeHeight(const QString& shape, int width);
    // Thumbnails: "grid" (cells of one size, thumbnailBox()) or "rows" (every picture thumbnailSize() high and
    // as wide as its own shape, side by side with only the gap between them; rows wrap with a ragged end)
    void setThumbnailArrangement(const QString& arrangement);
    QString thumbnailArrangement() const { return m_thumbArrange; }
    bool rowsLayout() const { return m_mode == Thumbnails && m_thumbArrange == QLatin1String("rows"); }
    // the picture area of one item: thumbnailBox() in the grid; in rows its own shape, thumbnailSize() high
    // (pictures whose shape is not known yet: square). Icons (folders, files without a preview): their
    // drawn size once painted, no higher than they are (Windows icons end at 256 px: at larger sizes a row
    // of folders is lower than a row of photos instead of leaving the space above the icons empty).
    QSize pictureBox(const QModelIndex& idx) const;
    int rowStep() const;   // the height of a row of thumbnails (wheel, scroll bar, scrolling while dragging)
    // Rows: an icon (folder, file without a preview) without its transparent border, at most `height` high
    // and never enlarged, so it takes no more room than a picture; cached.
    QPixmap trimmedIcon(const QIcon& icon, int height, qreal dpr) const;
    // rows: an icon's drawn size became known (ThumbnailDelegate while painting): lay out again if it changed
    void noteIconSize(const QString& path, QSize size) const;
    // Thumbnails: one wheel notch scrolls this many rows (Preferences > View Modes); 0 = by pixels
    // (Qt's own, slow with big pictures). Touchpads that report pixels always scroll smoothly.
    void setWheelRows(int rows) { m_wheelRows = qBound(0, rows, 20); updateGeometries(); }
    int wheelRows() const { return m_wheelRows; }
    void setCurrentDir(const QString& dir) { m_currentDir = dir; }
    void setItemInfo(ItemInfo info, IsDir isDir) { m_info = std::move(info); m_isDir = std::move(isDir); }
    Thumbnailer* thumbnailer() const { return m_thumbs; }
    QPair<QString, QString> itemInfo(const QModelIndex& idx) const { return m_info ? m_info(idx) : QPair<QString, QString>(); }
    bool isFolder(const QModelIndex& idx) const { return m_isDir && m_isDir(idx); }

signals:
    void filesDropped(const QStringList& sources, const QString& targetDir, Qt::DropAction action, bool ask);
    void emptyDoubleClicked();
    void thumbnailSizeRequested(int px);   // Ctrl+wheel in thumbnails
    void fontSizeStep(int steps);           // Ctrl+wheel in list and icons: larger (+) or smaller (-) text

protected:
    void startDrag(Qt::DropActions supported) override;   // the picture follows Preferences (DragImage)
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;   // a backdrop stays put: no blitting then
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void updateGeometries() override;   // the scroll bar's arrows step one row of thumbnails
public:
    void updateGrid();   // Small Icons: the grid follows font, icon size and row spacing

private:
    QString dropTarget(const QPoint& pos, const QStringList& sources, QModelIndex* hit) const;
    // Scrolling while files are dragged near an edge. Qt's own steps a pixel more each 50 ms, too slow for
    // big thumbnails, and stops when the pointer rests (no drag events come then): this one scrolls by a
    // part of a row, faster nearer the edge, until the pointer leaves the edge zone or the drag ends.
    void updateDragScroll(const QPoint& pos);
    void stopDragScroll();
    void dragScrollStep();
    int dragScrollSpeed(int* dx, int* dy) const;   // pixels per step for m_dragPos; 0 outside the zone

    Mode m_mode = Icons;
    int m_thumbSize = 128;
    QString m_thumbShape = QStringLiteral("square");
    int m_thumbGap = 16;
    QString m_thumbArrange = QStringLiteral("grid");
    QTimer m_relayout;                // rows: shapes arrive in bursts; one new layout for many
    mutable QHash<QString, QSize> m_iconSize;       // rows: path|height -> the drawn size of its icon
    mutable QHash<QString, QPixmap> m_trimmed;      // icon pixmap|height|dpr -> without its border
    void relayoutRows();
    int m_wheelRows = 1;
    int m_wheelRest = 0;   // high-resolution wheels: parts of a notch add up
    QString m_currentDir;
    ItemInfo m_info;
    IsDir m_isDir;
    Thumbnailer* m_thumbs;
    QTimer m_repaint;                 // previews arrive in bursts: one repaint for many
    QPersistentModelIndex m_hit;      // folder under the cursor while dragging
    QTimer m_dragScroll;              // scrolls while a drag rests near an edge
    QPoint m_dragPos;                 // the pointer of the last drag event, in viewport coordinates
    QStringList m_dragSources;        // what is dragged (the folder under the pointer changes while scrolling)
    Qt::DropAction m_dragAction = Qt::IgnoreAction;   // and what the last drag event chose (move / copy)
public:
    bool isDragScrolling() const { return m_dragScroll.isActive(); }   // tests
};

// Paints the preview instead of the icon in the thumbnails mode.
class ThumbnailDelegate : public RenameDelegate   // and edits names in place
{
public:
    explicit ThumbnailDelegate(FileIconView* view) : RenameDelegate(view), m_view(view) {}
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;   // rows: per picture
    // thumbnails: the rename editor one line high in the middle of the name's place, and wide enough to edit
    // in (a narrow portrait picture's place is too small), centred on the item
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override;
private:
    FileIconView* m_view;
};
