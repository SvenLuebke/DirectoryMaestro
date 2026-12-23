// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "PathBar.h"
#include "FindResults.h"
#include "Archive.h"
#include "Async.h"
#include "FileModel.h"
#include "FileView.h"
#include "DragImage.h"
#include "Sftp.h"

#include <QDir>
#include <QDropEvent>
#include <QDirIterator>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QToolButton>
#include <algorithm>

static constexpr int kMaxMenuEntries = 2000;

PathBar::PathBar(QWidget* parent)
    : QFrame(parent)
{
    setObjectName("pathBar");
    setCursor(Qt::IBeamCursor);   // the free space turns into the text field
    setAcceptDrops(true);         // files onto a folder button (the buttons pass drags on to here)
    // The path never sets the pane's minimum width (it would hold the window wide, more or less for every
    // folder): what does not fit goes into the "«" menu, and the last folder's name is shortened.
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_lay = new QHBoxLayout(this);
    m_lay->setContentsMargins(4, 0, 4, 0);   // the first and last button clear of the rounded corners
    m_lay->setSpacing(0);
    m_overflow = new QToolButton(this);
    m_overflow->setObjectName("crumbOverflow");
    m_overflow->setText(QStringLiteral("\u00ab"));
    m_overflow->setAutoRaise(true);
    m_overflow->setCursor(Qt::ArrowCursor);
    m_overflow->setToolTip(tr("Folders further up"));
    m_overflow->hide();
    connect(m_overflow, &QToolButton::clicked, this, [this] {
        auto* m = new QMenu(this);
        m->setAttribute(Qt::WA_DeleteOnClose);
        m->setObjectName("crumbOverflowMenu");
        for (int i = int(m_crumbs.size()) - 1; i >= 0; --i) {
            if (!m_crumbs[i].first->isHidden()) continue;
            const QString p = m_segments[i].path;
            QAction* a = m->addAction(style()->standardIcon(QStyle::SP_DirIcon), m_segments[i].label);
            a->setData(p);
            connect(a, &QAction::triggered, this, [this, p] { emit navigateRequested(p); });
        }
        m_menu = m;
        emit menuShown(m);
        m->popup(m_overflow->mapToGlobal(QPoint(0, m_overflow->height())));
    });
    m_lay->addWidget(m_overflow);
    m_lay->addStretch(1);
    m_history = new QToolButton(this);   // inside the field, at its right end (the text field has its own)
    m_history->setObjectName("pathHistory");
    m_history->setIcon(historyIcon(palette()));
    m_history->setIconSize(QSize(16, 16));
    m_history->setAutoRaise(true);
    m_history->setFocusPolicy(Qt::NoFocus);
    m_history->setCursor(Qt::ArrowCursor);
    m_history->setToolTip(tr("Folders visited lately (Alt+Down)"));
    connect(m_history, &QToolButton::clicked, this, &PathBar::historyRequested);
    m_lay->addWidget(m_history);
}

/// The small down chevron of the history button at the path field's right end, in the palette's
/// text colour. One look for both: the breadcrumb bar's button and the text field's trailing action
/// (FilePane). 16 x 16, drawn at twice the size for sharp high-dpi screens.
QIcon PathBar::historyIcon(const QPalette& pal)
{
    const int s = 16;
    QPixmap px(s * 2, s * 2);
    px.setDevicePixelRatio(2);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    QColor c = pal.color(QPalette::WindowText);
    c.setAlphaF(0.75);
    p.setPen(QPen(c, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF m(s / 2.0, s / 2.0 + 1.5);   // the tip
    p.drawPolyline(QPolygonF{m + QPointF(-4, -3.5), m, m + QPointF(4, -3.5)});
    return QIcon(px);
}

QList<PathBar::Segment> PathBar::segments(const QString& rawPath)
{
    QList<Segment> out;
    if (FindResults::isResults(rawPath)) {   // find results: the folder searched, then the results
        const QString root = FindResults::root(rawPath);
        if (!root.isEmpty()) out = segments(root);
        out.append({Vfs::fileName(rawPath), rawPath});
        return out;
    }
    if (Remote::isRemote(rawPath)) {   // sftp://user@host/a/b: the server is the first step
        const Remote::Location l = Remote::Location::parse(rawPath);
        if (!l.isValid()) return out;
        out.append({l.display(), l.url(QStringLiteral("/"))});
        QString acc;
        for (const QString& part : l.path.split('/', Qt::SkipEmptyParts)) {
            acc += '/' + part;
            out.append({part, l.url(acc)});
        }
        return out;
    }
    const QString p = QDir::fromNativeSeparators(rawPath);
    if (p.isEmpty()) return out;
    QString rest;
    if (p.startsWith(QLatin1String("//"))) {                     // UNC: //server/share is one step
        const int a = p.indexOf('/', 2);
        const int b = a < 0 ? -1 : p.indexOf('/', a + 1);
        const QString root = b < 0 ? p : p.left(b);
        out.append({QDir::toNativeSeparators(root), root});
        rest = b < 0 ? QString() : p.mid(b + 1);
    } else if (p.size() >= 2 && p.at(1) == ':' && p.at(0).isLetter()) {   // C:/...
        out.append({p.left(2).toUpper(), p.left(2).toUpper() + '/'});
        rest = p.mid(3);
    } else if (p.startsWith('/')) {
        out.append({QStringLiteral("/"), QStringLiteral("/")});
        rest = p.mid(1);
    } else {
        rest = p;
    }
    QString acc = out.isEmpty() ? QString() : out.last().path;
    for (const QString& part : rest.split('/', Qt::SkipEmptyParts)) {
        acc = acc.isEmpty() ? part : (acc.endsWith('/') ? acc + part : acc + '/' + part);
        out.append({part, acc});
    }
    return out;
}

void PathBar::setPath(const QString& path)
{
    if (path == m_path && !m_crumbs.isEmpty()) return;
    m_path = path;
    rebuild();
}

void PathBar::rebuild()
{
    for (auto& c : m_crumbs) { delete c.first; delete c.second; }
    m_crumbs.clear();
    m_segments = segments(m_path);
    int pos = 1;   // after the overflow button
    for (const Segment& s : std::as_const(m_segments)) {
        auto* folder = new QToolButton(this);
        folder->setObjectName("crumb");
        folder->setText(s.label);
        folder->setAutoRaise(true);
        folder->setCursor(Qt::ArrowCursor);
        folder->setToolTip(Remote::isRemote(s.path) ? s.path : QDir::toNativeSeparators(s.path));
        folder->setProperty("dirPath", s.path);
        const QString p = s.path;
        connect(folder, &QToolButton::clicked, this, [this, p] { emit navigateRequested(p); });
        auto* arrow = new QToolButton(this);
        arrow->setObjectName("crumbArrow");
        arrow->setArrowType(Qt::RightArrow);
        arrow->setAutoRaise(true);
        arrow->setCursor(Qt::ArrowCursor);
        arrow->setFixedWidth(16);
        arrow->setToolTip(tr("Folders in %1").arg(Remote::isRemote(s.path) ? s.path : QDir::toNativeSeparators(s.path)));
        arrow->setProperty("dirPath", s.path);
        connect(arrow, &QToolButton::clicked, this, [this, p, arrow] { openFolderMenu(p, arrow); });
        m_lay->insertWidget(pos++, folder);
        m_lay->insertWidget(pos++, arrow);
        m_crumbs.append(qMakePair(folder, arrow));
    }
    if (!m_crumbs.isEmpty()) {
        QFont f = m_crumbs.last().first->font();
        f.setBold(true);   // the folder shown
        m_crumbs.last().first->setFont(f);
    }
    fitWidth();
}

// Leftmost folders go into the "«" menu while the path is wider than the bar; a last folder still too wide
// gets its name shortened in the middle.
void PathBar::fitWidth()
{
    const int avail = width() - 24 - m_history->sizeHint().width();   // keep some free space to click into
    int used = 0;
    int firstShown = int(m_crumbs.size());
    for (int i = int(m_crumbs.size()) - 1; i >= 0; --i) {
        const int w = m_crumbs[i].first->sizeHint().width() + m_crumbs[i].second->sizeHint().width();
        if (i < int(m_crumbs.size()) - 1 && used + w > avail - m_overflow->sizeHint().width()) break;
        used += w;
        firstShown = i;
    }
    for (int i = 0; i < m_crumbs.size(); ++i) {
        m_crumbs[i].first->setVisible(i >= firstShown);
        m_crumbs[i].second->setVisible(i >= firstShown);
    }
    m_overflow->setVisible(firstShown > 0);
    if (m_crumbs.isEmpty()) return;
    // the last folder alone is still too wide: its name shortened in the middle (the tooltip has the path)
    QToolButton* last = m_crumbs.last().first;
    const QString full = m_segments.last().label;
    last->setText(full);
    const int room = width() - 4 - m_history->sizeHint().width() - m_crumbs.last().second->sizeHint().width()
                     - (firstShown > 0 ? m_overflow->sizeHint().width() : 0);
    if (last->sizeHint().width() > room) {
        const int padding = last->sizeHint().width() - last->fontMetrics().horizontalAdvance(full);
        last->setText(last->fontMetrics().elidedText(full, Qt::ElideMiddle, qMax(0, room - padding)));
    }
}

void PathBar::resizeEvent(QResizeEvent* e)
{
    QFrame::resizeEvent(e);
    fitWidth();
}

/// The folder button at pos (in the bar), also when the pointer is on its arrow; null on free space, on "«"
/// and on the history button.
QToolButton* PathBar::folderAt(const QPoint& pos) const
{
    for (const auto& c : m_crumbs)
        if (!c.first->isHidden() && (c.first->geometry().contains(pos) || c.second->geometry().contains(pos)))
            return c.first;
    return nullptr;
}

/// The folder button a drag is over is shown pressed (folder null: none).
void PathBar::showDropFolder(QToolButton* folder)
{
    if (m_dropFolder == folder) return;
    if (m_dropFolder) m_dropFolder->setDown(false);
    m_dropFolder = folder;
    if (folder) folder->setDown(true);
}

/// Files dragged onto the bar: taken over a folder button (see dragMoveEvent).
void PathBar::dragEnterEvent(QDragEnterEvent* e)
{
    dragMoveEvent(e);
}

/// Files dragged over the bar: over a folder button they would go into that folder, with copy or move chosen
/// as on the file list (FileView::dragMoved: the label at the pointer, Ctrl / Shift); the button shows
/// pressed. Elsewhere on the bar nothing can be dropped.
void PathBar::dragMoveEvent(QDragMoveEvent* e)
{
    const QStringList src = FileView::localPaths(e->mimeData());
    QToolButton* folder = src.isEmpty() ? nullptr : folderAt(e->position().toPoint());
    if (!folder) {
        e->ignore(QRect(e->position().toPoint(), QSize(1, 1)));   // ask again on every move
        showDropFolder(nullptr);
        DragImage::hideDropLabel();
        return;
    }
    const bool can = FileView::dragMoved(e, src, folder->property("dirPath").toString(), this) != Qt::IgnoreAction;
    if (can) e->accept(QRect(e->position().toPoint(), QSize(1, 1)));
    showDropFolder(can ? folder : nullptr);
}

/// The drag left the bar: no button pressed, no label.
void PathBar::dragLeaveEvent(QDragLeaveEvent* e)
{
    QFrame::dragLeaveEvent(e);
    QPersistentModelIndex none;
    FileView::dragEnded(none, this);
    showDropFolder(nullptr);
}

/// Files dropped on a folder button: filesDropped with that folder (the pane runs it as a drop on its list).
void PathBar::dropEvent(QDropEvent* e)
{
    const QStringList src = FileView::localPaths(e->mimeData());
    QToolButton* folder = src.isEmpty() ? nullptr : folderAt(e->position().toPoint());
    const QString target = folder ? folder->property("dirPath").toString() : QString();
    bool ask = false;
    const Qt::DropAction a = folder ? FileView::dropped(e, src, target, &ask) : Qt::IgnoreAction;
    if (!folder) e->ignore();
    QPersistentModelIndex none;
    FileView::dragEnded(none, this);
    showDropFolder(nullptr);
    if (a != Qt::IgnoreAction) emit filesDropped(src, target, a, ask);
}

void PathBar::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) { emit editRequested(); e->accept(); return; }
    QFrame::mousePressEvent(e);
}

void PathBar::openFolderMenu(const QString& folder, QWidget* below)
{
    const int gen = ++m_menuGen;   // a newer click wins over a slow folder
    const bool hidden = m_showHidden;
    QPointer<QWidget> anchor(below);
    // Reading a folder can block (network, sleeping disks): never on the GUI thread.
    Async::run(this,
        [folder, hidden] {
            QStringList names;
            if (Remote::isRemote(folder)) {
                const Remote::Location l = Remote::Location::parse(folder);
                QString err;
                QList<Remote::Entry> entries;
                if (auto c = Remote::Connection::shared(l, &err); c && c->list(l.path.isEmpty() ? c->home() : l.path, &entries, &err))
                    for (const Remote::Entry& e : std::as_const(entries))
                        if (e.isDir && (hidden || !e.name.startsWith('.')) && names.size() < kMaxMenuEntries) names << e.name;
                std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) { return naturalCompare(a, b) < 0; });
                return names;
            }
            QString archive, inner;
            if (!QFileInfo(folder).isDir() && Archive::split(folder, &archive, &inner)) {   // folders inside an archive
                QString err;
                QList<Remote::Entry> entries;
                if (Archive::list(archive, inner, &entries, &err))
                    for (const Remote::Entry& e : std::as_const(entries))
                        if (e.isDir && (hidden || !e.name.startsWith('.')) && names.size() < kMaxMenuEntries) names << e.name;
                std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) { return naturalCompare(a, b) < 0; });
                return names;
            }
            QDir::Filters f = QDir::Dirs | QDir::NoDotAndDotDot;
            if (hidden) f |= QDir::Hidden;
            QDirIterator it(folder, f);
            while (it.hasNext() && names.size() < kMaxMenuEntries) { it.next(); names << it.fileName(); }
            std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) { return naturalCompare(a, b) < 0; });
            return names;
        },
        [this, gen, folder, anchor](QStringList names) {
            if (gen != m_menuGen) return;
            auto* m = new QMenu(this);
            m->setAttribute(Qt::WA_DeleteOnClose);
            m->setObjectName("crumbMenu");
            // the folder of the path that continues from here is shown in bold
            const QList<Segment> segs = segments(m_path);
            QString next;
            for (int i = 0; i + 1 < segs.size(); ++i)
                if (segs[i].path == folder || QDir::cleanPath(segs[i].path) == QDir::cleanPath(folder)) next = segs[i + 1].label;
            const QIcon icon = style()->standardIcon(QStyle::SP_DirIcon);
            for (const QString& n : std::as_const(names)) {
                const QString p = Remote::isRemote(folder) ? Remote::join(folder, n) : Vfs::join(folder, n);
                QAction* a = m->addAction(icon, n);
                a->setObjectName(n);
                a->setData(p);
                if (n == next) { QFont f = a->font(); f.setBold(true); a->setFont(f); }
                connect(a, &QAction::triggered, this, [this, p] { emit navigateRequested(p); });
            }
            if (names.isEmpty()) m->addAction(tr("(no folders)"))->setEnabled(false);
            else if (names.size() >= kMaxMenuEntries) m->addAction(tr("(more folders not listed)"))->setEnabled(false);
            if (m_menu) m_menu->close();
            m_menu = m;
            emit menuShown(m);
            const QPoint at = anchor ? anchor->mapToGlobal(QPoint(0, anchor->height())) : QCursor::pos();
            m->popup(at);
        });
}
