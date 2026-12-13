#pragma once
#include <QPersistentModelIndex>
#include <QItemSelection>
#include <QPointer>
#include <QTimer>
#include <QTreeView>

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
    void filesDropped(const QStringList& sources, const QString& targetDir, Qt::DropAction action);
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

private:
    QString dropTarget(const QPoint& pos, const QStringList& sources, QModelIndex* hit) const;

    QString m_currentDir;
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
