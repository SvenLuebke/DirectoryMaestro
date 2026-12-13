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
    void filesDropped(const QStringList& sources, const QString& targetDir, Qt::DropAction action);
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

    Mode m_mode = Icons;
    int m_thumbSize = 128;
    int m_wheelRows = 1;
    int m_wheelRest = 0;   // high-resolution wheels: parts of a notch add up
    QString m_currentDir;
    ItemInfo m_info;
    IsDir m_isDir;
    Thumbnailer* m_thumbs;
    QTimer m_repaint;                 // previews arrive in bursts: one repaint for many
    QPersistentModelIndex m_hit;      // folder under the cursor while dragging
};

// Paints the preview instead of the icon in the thumbnails mode.
class ThumbnailDelegate : public RenameDelegate   // and edits names in place
{
public:
    explicit ThumbnailDelegate(FileIconView* view) : RenameDelegate(view), m_view(view) {}
protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override;
private:
    FileIconView* m_view;
};
