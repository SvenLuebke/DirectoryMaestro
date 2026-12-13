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
#include <QtMath>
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
    m_relayout.setSingleShot(true);
    m_relayout.setInterval(250);
    connect(&m_relayout, &QTimer::timeout, this, &FileIconView::relayoutRows);
    connect(m_thumbs, &Thumbnailer::aspectReady, this, [this] { if (rowsLayout() && !m_relayout.isActive()) m_relayout.start(); });
    m_dragScroll.setInterval(30);
    connect(&m_dragScroll, &QTimer::timeout, this, &FileIconView::dragScrollStep);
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
    {
        const bool rows = m_thumbArrange == QLatin1String("rows");
        setUniformItemSizes(!rows);   // rows: every item its own width (ThumbnailDelegate::sizeHint)
        setViewMode(QListView::IconMode);
        setFlow(QListView::LeftToRight);
        setWrapping(true);
        setWordWrap(true);
        setMovement(QListView::Static);   // IconMode would let items be dragged around
        setIconSize(rows ? QSize(m_thumbSize, m_thumbSize) : thumbnailBox());
        // rows: no grid, so the spacing is the space between the pictures (with the 4 px of the items' own
        // margins it is the gap set in Preferences)
        setSpacing(rows ? qMax(0, m_thumbGap - 4) : qMin(6, m_thumbGap));
        break;
    }
    }
    setDragDropMode(QAbstractItemView::DragDrop);   // setViewMode() changes it
    // setMovement(Static) also refuses drops on the viewport, where Qt delivers them (setDragDropMode only
    // sets the view itself): without this nothing could be dropped onto a folder or into the folder shown
    viewport()->setAcceptDrops(true);
    updateGrid();
}

void FileIconView::setThumbnailSize(int px)
{
    px = qBound(48, px, 512);
    if (px == m_thumbSize) return;
    m_thumbSize = px;
    if (m_mode == Thumbnails) setMode(Thumbnails);
}

int FileIconView::shapeHeight(const QString& shape, int width)
{
    if (shape == QLatin1String("4:3")) return width * 3 / 4;
    if (shape == QLatin1String("3:2")) return width * 2 / 3;
    if (shape == QLatin1String("16:9")) return width * 9 / 16;
    return width;   // square
}

QSize FileIconView::thumbnailBox() const
{
    return QSize(m_thumbSize, shapeHeight(m_thumbShape, m_thumbSize));
}

void FileIconView::setThumbnailLayout(const QString& shape, int gap)
{
    gap = qBound(0, gap, 48);
    if (shape == m_thumbShape && gap == m_thumbGap) return;
    m_thumbShape = shape;
    m_thumbGap = gap;
    if (m_mode == Thumbnails) setMode(Thumbnails);
}

void FileIconView::setThumbnailArrangement(const QString& arrangement)
{
    const QString a = arrangement == QLatin1String("rows") ? arrangement : QStringLiteral("grid");
    if (a == m_thumbArrange) return;
    m_thumbArrange = a;
    if (m_mode == Thumbnails) setMode(Thumbnails);
}

QSize FileIconView::pictureBox(const QModelIndex& idx) const
{
    if (!rowsLayout()) return thumbnailBox();
    const int h = m_thumbSize;
    const QPair<QString, QString> info = itemInfo(idx);
    const qreal a = info.second.isEmpty() ? 0 : m_thumbs->aspect(info.first, info.second);   // asks for it
    if (a <= 0) {
        // an icon: as large as it is drawn without its border, once painted; square until then. At least
        // half the height wide (room for the name), and some height, so a row of tiny icons keeps a shape.
        const QSize s = m_iconSize.value(info.first + '|' + QString::number(h));
        if (s.isEmpty()) return QSize(h, h);
        return QSize(qBound(h / 2, s.width(), 3 * h), qBound(qMin(h, 32), s.height(), h));
    }
    // panoramas and very tall pictures are kept within 3:1 and 1:2 (drawn smaller in that area)
    return QSize(qBound(h / 2, qRound(h * a), 3 * h), h);
}

QPixmap FileIconView::trimmedIcon(const QIcon& icon, int height, qreal dpr) const
{
    // rendered at twice the height (the Windows folder icon comes at 256 px), so the part left after
    // cutting the border is still at least as large as wanted where the icon has it
    const QPixmap src = icon.pixmap(QSize(2 * height, 2 * height), dpr);
    if (src.isNull()) return {};
    const QString key = QString::number(src.cacheKey()) + '|' + QString::number(height) + '|' + QString::number(dpr);
    if (auto it = m_trimmed.constFind(key); it != m_trimmed.constEnd()) return *it;
    const QImage img = src.toImage().convertToFormat(QImage::Format_ARGB32);
    int left = img.width(), right = -1, top = img.height(), bottom = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(line[x]) > 16) {
                left = qMin(left, x); right = qMax(right, x);
                top = qMin(top, y); bottom = qMax(bottom, y);
            }
    }
    QImage out = right < 0 ? img : img.copy(QRect(QPoint(left, top), QPoint(right, bottom)));
    const int maxH = qRound(height * dpr);
    if (out.height() > maxH) out = out.scaledToHeight(maxH, Qt::SmoothTransformation);   // never enlarged
    QPixmap pm = QPixmap::fromImage(out);
    pm.setDevicePixelRatio(dpr);
    if (m_trimmed.size() > 500) m_trimmed.clear();
    m_trimmed.insert(key, pm);
    return pm;
}

void FileIconView::noteIconSize(const QString& path, QSize size) const
{
    const QString key = path + '|' + QString::number(m_thumbSize);
    if (m_iconSize.value(key) == size) return;
    if (m_iconSize.size() > 20000) m_iconSize.clear();
    m_iconSize.insert(key, size);
    if (rowsLayout() && !m_relayout.isActive()) const_cast<QTimer&>(m_relayout).start();
}

int FileIconView::rowStep() const
{
    if (gridSize().isValid()) return gridSize().height();
    // rows: ThumbnailDelegate::sizeHint's height plus the spacing
    return m_thumbSize + 2 * fontMetrics().lineSpacing() + 8 + spacing();
}

void FileIconView::relayoutRows()
{
    if (!rowsLayout()) return;
    // the item at the top of the view stays where it is while the rows change around it
    QPersistentModelIndex anchor;
    int offset = 0;
    if (verticalScrollBar()->value() > 0) {
        const QRect vr = viewport()->rect();
        for (int y = vr.top(); y < vr.bottom() && !anchor.isValid(); y += 8)
            for (int x = vr.left(); x < vr.right() && !anchor.isValid(); x += 16)
                if (const QModelIndex i = indexAt(QPoint(x, y)); i.isValid()) anchor = i;
        if (anchor.isValid()) offset = visualRect(anchor).top();
    }
    // in one pass, so the anchor has its place at once (batched, it might not be laid out yet)
    const LayoutMode mode = layoutMode();
    setLayoutMode(SinglePass);
    doItemsLayout();
    setLayoutMode(mode);
    if (anchor.isValid())
        verticalScrollBar()->setValue(verticalScrollBar()->value() + visualRect(anchor).top() - offset);
    viewport()->update();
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
        if (m_thumbArrange == QLatin1String("rows")) { setGridSize(QSize()); break; }   // every item its own size
        // the picture area, two lines for the name, the style's margins (6 px at least) and the gap;
        // the default gap of 16 gives the cells they always had (square: size + 24 by size + 2 lines + 16)
        setGridSize(QSize(m_thumbSize + 8 + m_thumbGap,
                          thumbnailBox().height() + 2 * fm.lineSpacing() + qMax(6, m_thumbGap)));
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
    const QSize box = m_view->pictureBox(index);
    // made to fit a square of the area's longer side: in rows a 3:2 photo comes out exactly 1.5 x 1 of the
    // row height (not shrunk to fit a square of the height), in the grid the same as the thumbnail size
    const int size = qMax(box.width(), box.height());
    option->decorationSize = box;   // a picture that does not fit is drawn smaller
    // A picture smaller than the square (landscape photos, small images) sits on the name instead of
    // in the middle of the square, which left a gap above the name; the names of a row still line up.
    option->decorationAlignment = Qt::AlignHCenter | Qt::AlignBottom;
    const QPair<QString, QString> info = m_view->itemInfo(index);
    QImage img;
    if (!info.second.isEmpty()) img = m_view->thumbnailer()->get(info.first, info.second, size);
    if (!img.isNull()) {
        // drawn at the bottom of the picture area (never blown up), so the names line up
        option->icon = QIcon(QPixmap::fromImage(img));
        return;
    }
    // folders and files without a preview (yet): in rows the icon without its transparent border, and the
    // item as wide as that (a picture still being made keeps its picture's shape)
    if (!m_view->rowsLayout() || option->icon.isNull()) return;
    if (!info.second.isEmpty() && m_view->thumbnailer()->aspect(info.first, info.second) > 0) return;
    const qreal dpr = m_view->devicePixelRatioF();
    const QPixmap trimmed = m_view->trimmedIcon(option->icon, m_view->thumbnailSize(), dpr);
    if (trimmed.isNull()) return;
    option->icon = QIcon(trimmed);
    m_view->noteIconSize(info.first, QSize(qCeil(trimmed.width() / dpr), qCeil(trimmed.height() / dpr)));
}

QSize ThumbnailDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    if (m_view->mode() == FileIconView::Icons && m_view->gridSize().isValid()) {
        // Small Icons: Qt makes every item as wide as the FIRST item's size (uniform sizes) whatever the grid,
        // so with a long first name all names ran into each other (and with a short one all were cut short).
        // Every item is one column of the grid instead; a longer name is shortened in the middle.
        const QSize s = RenameDelegate::sizeHint(option, index);
        return QSize(m_view->gridSize().width() - 6, s.height());
    }
    if (!m_view->rowsLayout()) return RenameDelegate::sizeHint(option, index);
    // the picture's area plus 2 px on each side, and two lines for the name. Pictures are all the row height,
    // so their names line up; an icon smaller than that makes a lower item (a row only of folders is lower).
    const QSize box = m_view->pictureBox(index);
    return QSize(box.width() + 4, box.height() + 2 * m_view->fontMetrics().lineSpacing() + 8);
}

void ThumbnailDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    RenameDelegate::updateEditorGeometry(editor, option, index);
    if (m_view->mode() != FileIconView::Thumbnails) return;
    QRect r = editor->geometry();   // the place of the name below the picture (two lines high)
    const int h = editor->sizeHint().height();
    if (r.height() > h) r = QRect(r.left(), r.center().y() - h / 2, r.width(), h);
    const QRect vp = m_view->viewport()->rect();
    const int w = qMin(vp.width(), qMax(r.width(), m_view->fontMetrics().averageCharWidth() * 20));
    if (r.width() < w) {
        r = QRect(r.center().x() - w / 2, r.top(), w, r.height());
        if (r.right() > vp.right()) r.moveRight(vp.right());   // within the view
        if (r.left() < vp.left()) r.moveLeft(vp.left());
    }
    editor->setGeometry(r);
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
        && rowStep() > 0) {
        m_wheelRest += e->angleDelta().y();
        const int notches = m_wheelRest / 120;
        m_wheelRest -= notches * 120;
        QScrollBar* sb = verticalScrollBar();
        sb->setValue(sb->value() - notches * m_wheelRows * rowStep());
        e->accept();
        return;
    }
    QListView::wheelEvent(e);
}

void FileIconView::updateGeometries()
{
    QListView::updateGeometries();
    // rows: the arrows step one row; by pixels: a notch (3 steps) moves about half a row, smoothly
    if (m_mode == Thumbnails && rowStep() > 0)
        verticalScrollBar()->setSingleStep(m_wheelRows > 0 ? rowStep() : qMax(8, rowStep() / 6));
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
    stopAutoScroll();   // Qt's: our own scrolls (updateDragScroll)
    const QStringList src = FileView::localPaths(e->mimeData());
    if (src.isEmpty()) { e->ignore(); stopDragScroll(); return; }
    m_dragSources = src;
    updateDragScroll(e->position().toPoint());   // also when nothing can be dropped here: the target may be further on
    QModelIndex hit;
    const QString target = dropTarget(e->position().toPoint(), src, &hit);
    const Qt::DropAction a = FileView::chooseAction(e, src, target);
    m_dragAction = a;
    if (a == Qt::IgnoreAction) { e->ignore(); DragImage::hideDropLabel(); return; }
    DragImage::showDropLabel(viewport()->mapToGlobal(e->position().toPoint()), a, target);
    e->setDropAction(a);
    e->accept();
    if (QModelIndex(m_hit) != hit) { m_hit = hit; viewport()->update(); }
}

int FileIconView::dragScrollSpeed(int* dx, int* dy) const
{
    *dx = *dy = 0;
    const QRect r = viewport()->rect();
    // the zone: an eighth of the view, 24..80 px; the speed: a twentieth of a row (or column) per step at its
    // inner border, three times that at the edge
    auto speed = [](int dist, int zone, int base) {
        if (dist >= zone) return 0;
        const int depth = zone - qMax(0, dist);
        return base + 2 * base * depth / zone;
    };
    const QSize grid = gridSize().isValid() ? gridSize() : QSize(120, m_mode == Thumbnails ? rowStep() : 40);
    const QScrollBar* vs = verticalScrollBar();
    if (vs->maximum() > vs->minimum()) {
        const int zone = qBound(24, r.height() / 8, 80), base = qMax(4, grid.height() / 20);
        if (m_dragPos.y() - r.top() < zone && vs->value() > vs->minimum())
            *dy = -speed(m_dragPos.y() - r.top(), zone, base);
        else if (r.bottom() - m_dragPos.y() < zone && vs->value() < vs->maximum())
            *dy = speed(r.bottom() - m_dragPos.y(), zone, base);
    }
    const QScrollBar* hs = horizontalScrollBar();
    if (hs->maximum() > hs->minimum()) {   // List: columns, side by side
        const int zone = qBound(24, r.width() / 8, 80), base = qMax(4, grid.width() / 20);
        if (m_dragPos.x() - r.left() < zone && hs->value() > hs->minimum())
            *dx = -speed(m_dragPos.x() - r.left(), zone, base);
        else if (r.right() - m_dragPos.x() < zone && hs->value() < hs->maximum())
            *dx = speed(r.right() - m_dragPos.x(), zone, base);
    }
    return qAbs(*dx) + qAbs(*dy);
}

void FileIconView::updateDragScroll(const QPoint& pos)
{
    m_dragPos = pos;
    int dx, dy;
    if (!viewport()->rect().contains(pos) || dragScrollSpeed(&dx, &dy) == 0) stopDragScroll();
    else if (!m_dragScroll.isActive()) m_dragScroll.start();
}

void FileIconView::stopDragScroll()
{
    m_dragScroll.stop();
}

void FileIconView::dragScrollStep()
{
    int dx, dy;
    if (dragScrollSpeed(&dx, &dy) == 0) { stopDragScroll(); return; }
    if (dy) verticalScrollBar()->setValue(verticalScrollBar()->value() + dy);
    if (dx) horizontalScrollBar()->setValue(horizontalScrollBar()->value() + dx);
    // another item is under the resting pointer now: frame it, and say where a drop would go
    if (m_dragSources.isEmpty()) return;
    QModelIndex hit;
    const QString target = dropTarget(m_dragPos, m_dragSources, &hit);
    if (QModelIndex(m_hit) != hit) { m_hit = hit; viewport()->update(); }
    if (m_dragAction != Qt::IgnoreAction)
        DragImage::showDropLabel(viewport()->mapToGlobal(m_dragPos), m_dragAction, target);
}

void FileIconView::dragLeaveEvent(QDragLeaveEvent* e)
{
    QListView::dragLeaveEvent(e);
    stopDragScroll();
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
    stopDragScroll();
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
