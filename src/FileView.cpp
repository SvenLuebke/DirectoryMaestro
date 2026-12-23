// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "InlineRename.h"
#include "FileView.h"
#include "FindResults.h"
#include "DragImage.h"
#include "Archive.h"
#include "ArchiveMime.h"
#include "Platform.h"
#include "Backdrop.h"
#include <QHeaderView>
#include <QApplication>

#include <QDir>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QRubberBand>
#include <QScrollBar>
#include "FadingScrollBar.h"
#include <QStyle>
#include <QUrl>
#include <QWheelEvent>


FileView::FileView(QWidget* parent)
    : QTreeView(parent)
{
    FadingScrollBar::install(this);
    m_bandScroll.setInterval(30);
    connect(&m_bandScroll, &QTimer::timeout, this, &FileView::bandAutoScroll);
    applyRowColors();
}

namespace {
bool g_rowsOn = true;
QString g_rowColor;   // "" = automatic
}

void FileView::setRowColors(bool on, const QString& color)
{
    g_rowsOn = on;
    g_rowColor = QColor::isValidColorName(color) ? color : QString();
    for (QWidget* w : QApplication::allWidgets())
        if (auto* v = qobject_cast<FileView*>(w)) v->applyRowColors();
}

/// The colour of every second row in the Details view for palette `pal`: the own colour from Preferences
/// while it suits the palette, else 5 % of the text colour mixed into the background. An own colour that is
/// clearly nearer the text's lightness than the background's (a light one chosen in light mode, now under
/// light text in dark mode) gives way to the automatic one. Half transparent over a backdrop picture.
/// Used by applyRowColors, and by Preferences for the automatic shade it shows.
QColor FileView::rowColor(const QPalette& pal, QPalette::ColorGroup g)
{
    QColor c;
    const QColor b = pal.color(g, QPalette::Base), t = pal.color(g, QPalette::Text);
    const QColor own = g_rowColor.isEmpty() ? QColor() : QColor::fromString(g_rowColor);
    if (own.isValid() && qAbs(own.lightness() - t.lightness()) + 40 >= qAbs(own.lightness() - b.lightness())) {
        c = own;
    } else {
        const qreal k = 0.05;
        c = QColor::fromRgbF(b.redF() + (t.redF() - b.redF()) * k, b.greenF() + (t.greenF() - b.greenF()) * k,
                             b.blueF() + (t.blueF() - b.blueF()) * k);
    }
    if (Backdrop::get(Backdrop::FileDisplay).isOn()) c.setAlphaF(c.alphaF() * 0.5);   // the picture shows through
    return c;
}

void FileView::applyRowColors()
{
    setAlternatingRowColors(g_rowsOn);
    if (!g_rowsOn) return;
    QPalette p = palette();
    for (QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
        p.setColor(g, QPalette::AlternateBase, rowColor(QApplication::palette(this), g));
    setPalette(p);
}

void FileView::changeEvent(QEvent* e)
{
    QTreeView::changeEvent(e);
    if (e->type() == QEvent::ApplicationPaletteChange || e->type() == QEvent::StyleChange) applyRowColors();
}

QStringList FileView::localPaths(const QMimeData* mime)
{
    // items inside an archive: never ask for the URLs, that would unpack them (ArchiveMimeData)
    QStringList out = ArchiveMimeData::pathsIn(mime);
    if (!out.isEmpty()) return out;
    if (!mime || !mime->hasUrls()) return out;
    for (const QUrl& u : mime->urls()) {
        if (u.isLocalFile()) {
            out << QDir::cleanPath(u.toLocalFile());   // "sub/" from some programs: "sub"
        } else if (u.scheme() == QLatin1String("sftp") && !u.host().isEmpty()) {   // from a remote folder
            Remote::Location l;
            l.host = u.host();
            l.user = u.userName();
            l.port = qMax(0, u.port());
            l.path = u.path();
            out << l.url();
        }
    }
    return out;
}

QString FileView::dropTargetAt(const QModelIndex& idx, const QModelIndex& root, const QStringList& sources,
                               const QString& currentDir, const PathOf& pathOf, const IsDir& isDir, QModelIndex* hit)
{
    *hit = QModelIndex();
    if (!idx.isValid() || !pathOf || !isDir) return currentDir;
    // local paths compared cleaned ("C:/a/" is "C:/a"); sftp:// and archive paths as they are
    auto norm = [](const QString& p) { return Vfs::isVirtual(p) ? p : QDir::cleanPath(p); };
    const QModelIndex first = idx.siblingAtColumn(0);
    if (isDir(first)) {
        const QString p = norm(pathOf(first));
        bool isSource = false;
        for (const QString& src : sources) isSource |= norm(src) == p;   // a folder can't be dropped onto itself
        if (!p.isEmpty() && !isSource) { *hit = first; return p; }
    } else if (first.parent().isValid() && first.parent() != root) {
        *hit = first.parent();   // a file in an opened subfolder: highlight and use its folder
        return norm(pathOf(first.parent()));
    }
    return currentDir;
}

QString FileView::dropTarget(const QPoint& pos, const QStringList& sources, QModelIndex* hit) const
{
    return dropTargetAt(indexAt(pos), rootIndex(), sources, m_currentDir, m_pathOf, m_isDir, hit);
}

// Default like Windows Explorer: move within one filesystem, copy across filesystems.
// Ctrl forces copy, Shift forces move.
Qt::DropAction FileView::chooseAction(const QDropEvent* e, const QStringList& sources, const QString& target)
{
    if (target.isEmpty() || FindResults::isResults(target)) return Qt::IgnoreAction;   // find results are no folder
    Qt::DropAction want;
    if (e->modifiers() & Qt::ControlModifier) {
        want = Qt::CopyAction;
    } else if (e->modifiers() & Qt::ShiftModifier) {
        want = Qt::MoveAction;
    } else {
        bool same = true;
        for (const QString& s : sources) {
            if (Archive::isInside(s)) same = false;   // out of an archive is always a copy
            else if (Remote::isRemote(s) || Remote::isRemote(target)) same = same && Remote::sameServer(s, target);
            else same = same && Platform::sameFilesystem(QFileInfo(s).absolutePath(), target);
        }
        want = same ? Qt::MoveAction : Qt::CopyAction;
    }
    const Qt::DropActions possible = e->possibleActions();
    if (!(possible & want))
        want = (possible & Qt::CopyAction) ? Qt::CopyAction : (possible & Qt::MoveAction) ? Qt::MoveAction : Qt::IgnoreAction;
    return want;
}

/// Whether the drag over a file view now is held with the right button (set on entering and moving: at the
/// drop the button is already up). Read by dropped, cleared by dragEnded.
static bool s_rightDrag = false;

void FileView::startDrag(Qt::DropActions supported)
{
    DragImage::startDrag(this, supported, defaultDropAction());
}

/// A drag comes into a file view (both views): accepted with copy or move into the pane's folder when it
/// carries files, else ignored. The view calls its base class first (its drag state).
void FileView::dragEntered(QDragEnterEvent* e, const QString& currentDir)
{
    const QStringList src = localPaths(e->mimeData());
    if (src.isEmpty()) { e->ignore(); return; }
    s_rightDrag = e->buttons() & Qt::RightButton;
    e->setDropAction(chooseAction(e, src, currentDir));
    e->accept();
}

/// A drag moves over a file view (both views) with the files src, which would go to target: copy, move or
/// nothing; the label at the pointer says it, the cursor shows it. Returns the action.
Qt::DropAction FileView::dragMoved(QDragMoveEvent* e, const QStringList& src, const QString& target, QWidget* viewport)
{
    s_rightDrag = s_rightDrag || (e->buttons() & Qt::RightButton);
    const Qt::DropAction a = chooseAction(e, src, target);
    if (a == Qt::IgnoreAction) { e->ignore(); DragImage::hideDropLabel(); return a; }
    DragImage::showDropLabel(viewport->mapToGlobal(e->position().toPoint()), a, target);
    e->setDropAction(a);   // shows the copy/move cursor
    e->accept();
    return a;
}

/// The drop of src on target (both views): the action to run (the view emits filesDropped), or IgnoreAction.
/// *ask: it was dragged with the right button, so the pane asks first (the action is only the proposal).
/// The drag source is told "copied": the job does the real work, and a "move" answer would make the source
/// (even our own list) try to delete the originals itself. Never the base class's dropEvent: the model would
/// copy or move on the GUI thread.
Qt::DropAction FileView::dropped(QDropEvent* e, const QStringList& src, const QString& target, bool* ask)
{
    *ask = s_rightDrag || (e->buttons() & Qt::RightButton);
    const Qt::DropAction a = src.isEmpty() ? Qt::IgnoreAction : chooseAction(e, src, target);
    if (a == Qt::IgnoreAction) { e->ignore(); return a; }
    e->setDropAction((e->possibleActions() & Qt::CopyAction) ? Qt::CopyAction : a);
    e->accept();
    return a;
}

/// The folder under the pointer while dragging becomes now (none: invalid), framed by paintHit.
void FileView::showHit(QPersistentModelIndex& hit, const QModelIndex& now, QWidget* viewport)
{
    if (QModelIndex(hit) == now) return;
    hit = now;
    viewport->update();
}

/// The drag left the view or was dropped: no label, no frame.
void FileView::dragEnded(QPersistentModelIndex& hit, QWidget* viewport)
{
    DragImage::hideDropLabel();
    s_rightDrag = false;
    hit = QModelIndex();
    viewport->update();
}

/// The background picture of the file display (if one is set), under the view's own painting.
void FileView::paintBackdrop(QWidget* viewport)
{
    if (const Backdrop::Spec bd = Backdrop::get(Backdrop::FileDisplay); bd.isOn()) {
        QPainter p(viewport);
        Backdrop::paint(p, viewport->rect(), bd, viewport->palette().color(viewport->backgroundRole()));
    }
}

/// The frame around the folder a drop would go into (r: its rectangle; empty: none).
void FileView::paintHit(QWidget* viewport, const QRect& r)
{
    if (r.isEmpty()) return;
    QPainter p(viewport);
    p.setPen(QPen(viewport->palette().color(QPalette::Highlight), 2));
    p.drawRect(r.adjusted(1, 1, -1, -1));
}

/// After scrolling: a background picture stays in place, so the whole view is drawn again.
void FileView::backdropScrolled(QWidget* viewport)
{
    if (Backdrop::get(Backdrop::FileDisplay).isOn()) viewport->update();
}

/// Ctrl+wheel for the font size (both views): whole notches, larger (+) or smaller (-); rest keeps the parts
/// of a notch from high-resolution wheels. Returns 0 without Ctrl (the event is then left to the view);
/// with Ctrl the event is accepted.
int FileView::fontWheelSteps(QWheelEvent* e, int* rest)
{
    if (!(e->modifiers() & Qt::ControlModifier)) return 0;
    *rest += e->angleDelta().y();
    const int steps = *rest / 120;
    *rest -= steps * 120;
    e->accept();
    return steps;
}

void FileView::dragEnterEvent(QDragEnterEvent* e)
{
    QTreeView::dragEnterEvent(e);   // sets the view's drag state
    dragEntered(e, m_currentDir);
}

void FileView::dragMoveEvent(QDragMoveEvent* e)
{
    QTreeView::dragMoveEvent(e);    // keeps edge auto-scrolling working
    const QStringList src = localPaths(e->mimeData());
    if (src.isEmpty()) { e->ignore(); return; }
    QModelIndex hit;
    const QString target = dropTarget(e->position().toPoint(), src, &hit);
    if (dragMoved(e, src, target, viewport()) != Qt::IgnoreAction) showHit(m_hit, hit, viewport());
}

void FileView::dragLeaveEvent(QDragLeaveEvent* e)
{
    QTreeView::dragLeaveEvent(e);
    dragEnded(m_hit, viewport());
}

void FileView::dropEvent(QDropEvent* e)
{
    const QStringList src = localPaths(e->mimeData());
    QModelIndex hit;
    const QString target = src.isEmpty() ? QString() : dropTarget(e->position().toPoint(), src, &hit);
    bool ask = false;
    if (const Qt::DropAction a = dropped(e, src, target, &ask); a != Qt::IgnoreAction) emit filesDropped(src, target, a, ask);
    dragEnded(m_hit, viewport());
    stopAutoScroll();
    setState(NoState);
}

void FileView::scrollContentsBy(int dx, int dy)
{
    QTreeView::scrollContentsBy(dx, dy);
    backdropScrolled(viewport());
}

void FileView::paintEvent(QPaintEvent* e)
{
    paintBackdrop(viewport());
    QTreeView::paintEvent(e);
    if (m_hit.isValid()) {   // the whole row
        QRect r = visualRect(m_hit);
        r.setLeft(0);
        r.setRight(viewport()->width() - 1);
        paintHit(viewport(), r);
    }
}

void FileView::wheelEvent(QWheelEvent* e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        if (const int steps = fontWheelSteps(e, &m_fontWheelRest)) emit fontSizeStep(steps);
        return;
    }
    QTreeView::wheelEvent(e);
}

void FileView::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && !indexAt(e->position().toPoint()).isValid()) {
        emit emptyDoubleClicked();
        e->accept();
        return;
    }
    QTreeView::mouseDoubleClickEvent(e);
}

QRect FileView::nameRect(const QModelIndex& idx) const
{
    // From the start of the name cell (after the tree indentation) over icon and text.
    const QModelIndex name = idx.siblingAtColumn(0);
    const QRect cell = visualRect(name);
    const int icon = iconSize().isValid() ? iconSize().width()
                                          : style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, this);
    const int margin = style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, this) + 1;
    const int width = margin + icon + 2 * margin + fontMetrics().horizontalAdvance(name.data().toString()) + 2 * margin;
    int extra = 0;
    if (auto* d = qobject_cast<RenameDelegate*>(itemDelegate())) extra = d->margin;   // air left of the icon
    return QRect(cell.left(), cell.top(), qMin(cell.width(), width + extra), cell.height());
}

/// The item at p in the viewport. "Only the name selects" (Preferences > Mouse): only over the name (nameRect).
/// Otherwise anywhere in the row, also in the empty space right of the last column (the columns are not
/// stretched to the edge).
QModelIndex FileView::indexAt(const QPoint& p) const
{
    QModelIndex idx = QTreeView::indexAt(p);
    if (!m_selectByName) {
        const int end = header()->length() - header()->offset();   // the right end of the last column
        if (!idx.isValid() && p.x() >= end && end > 0) idx = QTreeView::indexAt(QPoint(end - 1, p.y()));
        return idx;
    }
    if (!idx.isValid()) return idx;
    const QRect r = nameRect(idx);
    return (p.x() >= r.left() && p.x() <= r.right()) ? idx : QModelIndex();
}

// ------------------------------------------------------------------ rectangle selection

void FileView::mousePressEvent(QMouseEvent* e)
{
    QTreeView::mousePressEvent(e);   // focus, clearing the selection on a plain click, ...
    const bool multi = selectionMode() == ExtendedSelection || selectionMode() == MultiSelection;
    if (e->button() != Qt::LeftButton || !multi || indexAt(e->position().toPoint()).isValid()) return;
    m_banding = true;
    m_bandLast = e->position().toPoint();
    m_bandOrigin = m_bandLast + contentOffset();
    const bool keep = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);
    if (!keep) selectionModel()->clearSelection();
    m_bandBase = selectionModel()->selection();
    if (!m_band) m_band = new QRubberBand(QRubberBand::Rectangle, viewport());
}

void FileView::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_banding) { QTreeView::mouseMoveEvent(e); return; }
    m_bandLast = e->position().toPoint();
    updateBand();
    // past the top/bottom edge: keep scrolling while the mouse stays there
    const bool outside = m_bandLast.y() < 0 || m_bandLast.y() >= viewport()->height();
    if (outside && !m_bandScroll.isActive()) m_bandScroll.start();
    else if (!outside) m_bandScroll.stop();
    e->accept();
}

void FileView::mouseReleaseEvent(QMouseEvent* e)
{
    if (!m_banding || e->button() != Qt::LeftButton) { QTreeView::mouseReleaseEvent(e); return; }
    m_banding = false;
    m_bandScroll.stop();
    if (m_band) m_band->hide();
    m_bandBase = {};
    setState(NoState);
    e->accept();
}

void FileView::bandAutoScroll()
{
    if (!m_banding) { m_bandScroll.stop(); return; }
    QScrollBar* sb = verticalScrollBar();
    const int y = m_bandLast.y();
    const int step = y < 0 ? qMin(-1, y / 2) : qMax(1, (y - viewport()->height()) / 2 + 1);
    const int before = sb->value();
    sb->setValue(before + step * (verticalScrollMode() == ScrollPerItem ? 1 : 4));
    if (sb->value() != before) updateBand();
}

void FileView::updateBand()
{
    if (!model() || !selectionModel()) return;
    const QPoint off = contentOffset();
    const QRect band = QRect(m_bandOrigin - off, m_bandLast).normalized();   // viewport coordinates
    if (m_band) {
        m_band->setGeometry(band.intersected(viewport()->rect().adjusted(-1, -1, 1, 1)));
        m_band->show();
    }
    // Every visible row (expanded folders included) whose name touches the rectangle.
    QItemSelection sel;
    const int lastCol = qMax(0, model()->columnCount(rootIndex()) - 1);
    QModelIndex runStart, runEnd;
    auto flush = [&] {
        if (runStart.isValid()) sel.select(runStart, runEnd.siblingAtColumn(lastCol));
        runStart = runEnd = QModelIndex();
    };
    for (QModelIndex i = model()->index(0, 0, rootIndex()); i.isValid(); i = indexBelow(i)) {
        const QRect r = nameRect(i);
        if (r.top() > band.bottom()) break;   // rows are in order: nothing further down can touch
        if (r.intersects(band)) {
            if (runStart.isValid() && runEnd.parent() == i.parent() && runEnd.row() + 1 == i.row()) runEnd = i;
            else { flush(); runStart = runEnd = i; }
        } else {
            flush();
        }
    }
    flush();
    QItemSelection all = m_bandBase;
    all.merge(sel, QItemSelectionModel::Select);
    if (all != selectionModel()->selection())
        selectionModel()->select(all, QItemSelectionModel::ClearAndSelect);
}
