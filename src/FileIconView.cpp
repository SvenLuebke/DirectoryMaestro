#include "FileIconView.h"
#include <QScrollBar>
#include "DragImage.h"
#include "FileView.h"
#include "Thumbnails.h"
#include "Backdrop.h"

#include <QDragEnterEvent>
#include <QMimeData>
#include <QPainter>
#include <QStyle>
#include <QWheelEvent>

FileIconView::FileIconView(QWidget* parent)
    : QListView(parent), m_thumbs(new Thumbnailer(this))
{
    setObjectName("fileIconView");
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setSelectionBehavior(QAbstractItemView::SelectRows);   // whole rows, like the detail list (selectedRows())
    setSelectionRectVisible(true);     // drag from free space: rectangle selection
    setDragEnabled(true);
    setAcceptDrops(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDropIndicatorShown(false);
    setResizeMode(QListView::Adjust);
    setUniformItemSizes(true);
    setLayoutMode(QListView::Batched); // big folders lay out in steps instead of freezing
    setBatchSize(500);
    setFrameShape(QFrame::NoFrame);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setTextElideMode(Qt::ElideMiddle);
    setItemDelegate(new ThumbnailDelegate(this));
    m_repaint.setSingleShot(true);
    m_repaint.setInterval(40);
    connect(&m_repaint, &QTimer::timeout, viewport(), qOverload<>(&QWidget::update));
    connect(m_thumbs, &Thumbnailer::ready, this, [this] { if (!m_repaint.isActive()) m_repaint.start(); });
    setMode(Icons);
}

void FileIconView::setMode(Mode m)
{
    m_mode = m;
    const int small = style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
    switch (m) {
    case List:
        setUniformItemSizes(false);   // each column as wide as its longest name
        setViewMode(QListView::ListMode);
        setFlow(QListView::TopToBottom);
        setWrapping(true);
        setWordWrap(false);
        setIconSize(QSize(small, small));
        setSpacing(1);
        break;
    case Icons:
        setUniformItemSizes(true);
        setViewMode(QListView::ListMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setWordWrap(false);
        setIconSize(QSize(small, small));
        setSpacing(2);
        break;
    case Thumbnails:
        setUniformItemSizes(true);
        setViewMode(QListView::IconMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setWordWrap(true);
        setMovement(QListView::Static);   // IconMode would let items be dragged around
        setIconSize(QSize(m_thumbSize, m_thumbSize));
        setSpacing(6);
        break;
    }
    setDragDropMode(QAbstractItemView::DragDrop);   // setViewMode() changes it
    updateGrid();
}

void FileIconView::setThumbnailSize(int px)
{
    px = qBound(48, px, 512);
    if (px == m_thumbSize) return;
    m_thumbSize = px;
    if (m_mode == Thumbnails) setMode(Thumbnails);
}

void FileIconView::updateGrid()
{
    const QFontMetrics fm = fontMetrics();
    switch (m_mode) {
    case List:
        setGridSize(QSize());
        break;
    case Icons:   // equal columns so the names line up
    {
        const auto* d = qobject_cast<const RenameDelegate*>(itemDelegate());
        const int air = d && d->rowSpacing >= 0 ? 2 * d->rowSpacing : 6;   // Preferences > View Modes > Row spacing
        setGridSize(QSize(qMax(160, fm.averageCharWidth() * 24), qMax(iconSize().height(), fm.height()) + air));
        break;
    }
    case Thumbnails:
        setGridSize(QSize(m_thumbSize + 24, m_thumbSize + 2 * fm.lineSpacing() + 16));
        break;
    }
}

// ------------------------------------------------------------------ previews

void ThumbnailDelegate::initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const
{
    RenameDelegate::initStyleOption(option, index);
    if (option->icon.isNull()) {   // no icon theme (some Linux desktops): the style's own folder / file icon
        option->features |= QStyleOptionViewItem::HasDecoration;
        option->icon = m_view->style()->standardIcon(m_view->isFolder(index) ? QStyle::SP_DirIcon : QStyle::SP_FileIcon);
    }
    if (m_view->mode() != FileIconView::Thumbnails) return;
    const int size = m_view->thumbnailSize();
    option->decorationSize = QSize(size, size);
    const QPair<QString, QString> info = m_view->itemInfo(index);
    if (info.second.isEmpty()) return;   // folders, remote files: their icon
    const QImage img = m_view->thumbnailer()->get(info.first, info.second, size);
    if (!img.isNull()) {
        // drawn centred in a square of the full size (never blown up), so the names line up
        option->icon = QIcon(QPixmap::fromImage(img));
    }
}

// ------------------------------------------------------------------ mouse

void FileIconView::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && !indexAt(e->position().toPoint()).isValid()) {
        emit emptyDoubleClicked();
        e->accept();
        return;
    }
    QListView::mouseDoubleClickEvent(e);
}

void FileIconView::wheelEvent(QWheelEvent* e)
{
    if (m_mode == Thumbnails && (e->modifiers() & Qt::ControlModifier)) {
        const int steps = e->angleDelta().y() / 120;
        if (steps != 0) emit thumbnailSizeRequested(qBound(48, m_thumbSize + steps * 16, 512));
        e->accept();
        return;
    }
    if (e->modifiers() & Qt::ControlModifier) {   // list and icons: the font size
        m_wheelRest += e->angleDelta().y();
        const int steps = m_wheelRest / 120;
        m_wheelRest -= steps * 120;
        if (steps != 0) emit fontSizeStep(steps);
        e->accept();
        return;
    }
    // Thumbnails scroll per pixel (IconMode), so a notch moved only a few pixels: scroll whole rows.
    if (m_mode == Thumbnails && m_wheelRows > 0 && e->modifiers() == Qt::NoModifier && e->pixelDelta().isNull()
        && gridSize().height() > 0) {
        m_wheelRest += e->angleDelta().y();
        const int notches = m_wheelRest / 120;
        m_wheelRest -= notches * 120;
        QScrollBar* sb = verticalScrollBar();
        sb->setValue(sb->value() - notches * m_wheelRows * gridSize().height());
        e->accept();
        return;
    }
    QListView::wheelEvent(e);
}

void FileIconView::updateGeometries()
{
    QListView::updateGeometries();
    // rows: the arrows step one row; by pixels: a notch (3 steps) moves about half a row, smoothly
    if (m_mode == Thumbnails && gridSize().height() > 0)
        verticalScrollBar()->setSingleStep(m_wheelRows > 0 ? gridSize().height() : qMax(8, gridSize().height() / 6));
}

// ------------------------------------------------------------------ drag & drop (like FileView)

QString FileIconView::dropTarget(const QPoint& pos, const QStringList& sources, QModelIndex* hit) const
{
    *hit = QModelIndex();
    const QModelIndex idx = indexAt(pos);
    if (idx.isValid() && m_isDir && m_isDir(idx)) {
        const QString p = itemInfo(idx).first;
        if (!p.isEmpty() && !sources.contains(p)) { *hit = idx; return p; }
    }
    return m_currentDir;
}

void FileIconView::startDrag(Qt::DropActions supported)
{
    DragImage::startDrag(this, supported, defaultDropAction());
}

void FileIconView::dragEnterEvent(QDragEnterEvent* e)
{
    QListView::dragEnterEvent(e);
    const QStringList src = FileView::localPaths(e->mimeData());
    if (src.isEmpty()) { e->ignore(); return; }
    e->setDropAction(FileView::chooseAction(e, src, m_currentDir));
    e->accept();
}

void FileIconView::dragMoveEvent(QDragMoveEvent* e)
{
    QListView::dragMoveEvent(e);
    const QStringList src = FileView::localPaths(e->mimeData());
    if (src.isEmpty()) { e->ignore(); return; }
    QModelIndex hit;
    const QString target = dropTarget(e->position().toPoint(), src, &hit);
    const Qt::DropAction a = FileView::chooseAction(e, src, target);
    if (a == Qt::IgnoreAction) { e->ignore(); DragImage::hideDropLabel(); return; }
    DragImage::showDropLabel(viewport()->mapToGlobal(e->position().toPoint()), a, target);
    e->setDropAction(a);
    e->accept();
    if (QModelIndex(m_hit) != hit) { m_hit = hit; viewport()->update(); }
}

void FileIconView::dragLeaveEvent(QDragLeaveEvent* e)
{
    QListView::dragLeaveEvent(e);
    DragImage::hideDropLabel();
    m_hit = QModelIndex();
    viewport()->update();
}

void FileIconView::dropEvent(QDropEvent* e)
{
    // Never QListView::dropEvent: the model would copy/move on the GUI thread.
    const QStringList src = FileView::localPaths(e->mimeData());
    bool handled = false;
    if (!src.isEmpty()) {
        QModelIndex hit;
        const QString target = dropTarget(e->position().toPoint(), src, &hit);
        const Qt::DropAction a = FileView::chooseAction(e, src, target);
        if (a != Qt::IgnoreAction) {
            emit filesDropped(src, target, a);
            e->setDropAction((e->possibleActions() & Qt::CopyAction) ? Qt::CopyAction : a);
            e->accept();
            handled = true;
        }
    }
    if (!handled) e->ignore();
    DragImage::hideDropLabel();
    m_hit = QModelIndex();
    viewport()->update();
    stopAutoScroll();
    setState(NoState);
}

void FileIconView::scrollContentsBy(int dx, int dy)
{
    QListView::scrollContentsBy(dx, dy);
    if (Backdrop::get(Backdrop::FileDisplay).isOn()) viewport()->update();   // the moved picture is drawn again in place
}

void FileIconView::paintEvent(QPaintEvent* e)
{
    if (const Backdrop::Spec bd = Backdrop::get(Backdrop::FileDisplay); bd.isOn()) {
        QPainter p(viewport());
        Backdrop::paint(p, viewport()->rect(), bd, viewport()->palette().color(viewport()->backgroundRole()));
    }
    QListView::paintEvent(e);
    if (m_hit.isValid()) {
        QPainter p(viewport());
        p.setPen(QPen(palette().color(QPalette::Highlight), 2));
        p.drawRect(visualRect(m_hit).adjusted(1, 1, -1, -1));
    }
}
