// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FolderTreeWindow.h"
#include "FilePane.h"
#include "Window.h"
#include "ContextMenu.h"
#include "MountWatcher.h"
#include "Platform.h"

#include <QDir>
#include <QScrollBar>
#include <QFileSystemModel>
#include <QSet>
#include <QHeaderView>
#include <QSettings>
#include <QTimer>
#include <QTreeView>


QPointer<FolderTreeWindow> FolderTreeWindow::s_instance;

#ifdef Q_OS_WIN
static constexpr Qt::CaseSensitivity kCase = Qt::CaseInsensitive;
#else
static constexpr Qt::CaseSensitivity kCase = Qt::CaseSensitive;
#endif

// The drive letter's root ("O:/") of a path on a drive, else empty
static QString driveRoot(const QString& path)
{
#ifdef Q_OS_WIN
    if (path.size() >= 2 && path.at(1) == u':' && path.at(0).isLetter()) return path.left(2).toUpper() + u'/';
#else
    Q_UNUSED(path)
#endif
    return {};
}

// The tree's folders, with one difference to Qt's model: a network drive whose server is not known to
// answer is greyed and cannot be opened. The first access to an unreachable share makes Windows try to
// reconnect it and wait for the time-out (2-3 s), and Qt's model does some of its checks on the GUI
// thread: the window froze. The drive scan (MountWatcher, in a worker) finds out which drives answer;
// until then and while a server does not answer, the tree leaves the drive alone.
class FolderTreeModel : public QFileSystemModel
{
public:
    using QFileSystemModel::QFileSystemModel;

    // the drive scan's result: which network drives wait (not reachable, or not scanned yet).
    // True when that changed.
    bool updateWaiting()
    {
        QSet<QString> waiting;
#ifdef Q_OS_WIN
        QSet<QString> reachable;
        for (const VolumeInfo& v : MountWatcher::instance().volumes())
            if (v.kind == VolumeInfo::Network) reachable.insert(driveRoot(v.rootPath));
        for (const QFileInfo& d : QDir::drives()) {   // drive letters only: no disk access
            const QString root = driveRoot(d.filePath());
            if (!root.isEmpty() && Platform::isNetworkPath(root) && !reachable.contains(root)) waiting.insert(root);
        }
#endif
        if (waiting == m_waiting) return false;
        m_waiting = waiting;
        return true;
    }
    bool waits(const QString& path) const { return !m_waiting.isEmpty() && m_waiting.contains(driveRoot(path)); }
    bool waits(const QModelIndex& i) const
    { return !m_waiting.isEmpty() && i.isValid() && !i.parent().isValid() && waits(filePath(i)); }

    Qt::ItemFlags flags(const QModelIndex& i) const override
    {
        const Qt::ItemFlags f = QFileSystemModel::flags(i);
        return waits(i) ? f & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable) : f;
    }
    bool hasChildren(const QModelIndex& i) const override { return !waits(i) && QFileSystemModel::hasChildren(i); }
    bool canFetchMore(const QModelIndex& i) const override { return !waits(i) && QFileSystemModel::canFetchMore(i); }
    void fetchMore(const QModelIndex& i) override { if (!waits(i)) QFileSystemModel::fetchMore(i); }
    // the view asks again whether the drives can be opened (their rows stay)
    void drivesRedone() { emit layoutAboutToBeChanged(); emit layoutChanged(); }
    QVariant data(const QModelIndex& i, int role) const override
    {
        if (role == Qt::ToolTipRole && waits(i))
            return FolderTreeWindow::tr("Network drive: not reachable (yet). It opens once its server answers.");
        return QFileSystemModel::data(i, role);
    }

private:
    QSet<QString> m_waiting;   // drive roots, "O:/"
};

FolderTreeWindow::FolderTreeWindow(QWidget* parent)
    : QDockWidget(tr("Folder Tree"), parent)
{
    setObjectName("folderTree");   // the window keeps where it is docked with its window state
    setAttribute(Qt::WA_DeleteOnClose);
    m_model = new FolderTreeModel(this);
    m_model->updateWaiting();   // before the first rows: network drives wait for the drive scan
    m_model->setFilter(QDir::AllDirs | QDir::Drives | QDir::NoDotAndDotDot);
    m_model->setRootPath(QString());   // every drive (Windows) / the root folder
    m_view = new QTreeView(this);
    m_view->setObjectName("folderTreeView");
    m_view->setModel(m_model);
    for (int c = 1; c < m_model->columnCount(); ++c) m_view->hideColumn(c);
    m_view->setHeaderHidden(true);
    m_view->setUniformRowHeights(true);
    m_view->setAnimated(false);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);   // long names scroll sideways
    m_view->header()->setStretchLastSection(false);
    setWidget(m_view);

    // right-click: the folder's menu (ContextMenu::showForTreeFolder); the folder shown stays as it is
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const QModelIndex idx = m_view->indexAt(pos);
        Window* l = Window::sourceWindow();
        if (!idx.isValid() || !l || m_model->waits(idx)) return;   // a waiting drive: nothing to open
        ContextMenu::showForTreeFolder(l, QDir::cleanPath(m_model->filePath(idx)));
    });
    // a folder chosen in the tree (click or keys) opens in the SOURCE pane
    connect(m_view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& cur) {
        if (!m_syncing && cur.isValid()) openInSource(m_model->filePath(cur));
    });
    // folders load in the background: keep opening the way to the SOURCE folder as they arrive
    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString& dir) {
        const QString d = QDir::cleanPath(dir);
        if (!m_target.isEmpty() && (m_target.startsWith(d, kCase) || d.isEmpty())) reveal();
    });
    // other folders keep loading after the tree reached the folder; their rows push it out of view
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &FolderTreeWindow::keepInView);
    connect(m_model, &QAbstractItemModel::layoutChanged, this, &FolderTreeWindow::keepInView);
    // scrolling by hand ends that
    connect(m_view->verticalScrollBar(), &QAbstractSlider::actionTriggered, this, [this] { m_keepSince.invalidate(); });
    connect(&MountWatcher::instance(), &MountWatcher::volumesChanged, this, &FolderTreeWindow::drivesChanged);
    MountWatcher::instance().refresh();
}

FolderTreeWindow::~FolderTreeWindow() = default;

FolderTreeWindow* FolderTreeWindow::showWindow(Window* host)
{
    if (!host) host = Window::sourceWindow();
    if (!s_instance) {
        if (!host) return nullptr;
        attachTo(host);
        host->resizeDocks({s_instance}, {260}, Qt::Horizontal);
    }
    s_instance->show();
    s_instance->raise();
    if (s_instance->isFloating()) s_instance->activateWindow();
    return s_instance;
}

FolderTreeWindow* FolderTreeWindow::attachTo(Window* l)
{
    if (!s_instance) {
        s_instance = new FolderTreeWindow(l);
        l->addDockWidget(Qt::LeftDockWidgetArea, s_instance);
        s_instance->follow();
    } else if (auto* from = qobject_cast<Window*>(s_instance->parentWidget()); from != l) {
        if (from) from->removeDockWidget(s_instance);
        s_instance->setParent(l);
        l->addDockWidget(Qt::LeftDockWidgetArea, s_instance);
    }
    return s_instance;
}

void FolderTreeWindow::hostClosing(Window* l)
{
    FolderTreeWindow* w = s_instance;
    if (!w || w->parentWidget() != l) return;
    Window* next = nullptr;
    for (Window* o : Window::all())
        if (o != l) { next = o; break; }
    if (!next) return;   // the last window: the tree goes with it
    const bool floating = w->isFloating();
    const QRect geo = w->geometry();
    const Qt::DockWidgetArea area = l->dockWidgetArea(w);
    const bool shown = !w->isHidden();   // the closing window is already hidden: not isVisible()
    l->removeDockWidget(w);
    w->setParent(next);
    next->addDockWidget(area == Qt::NoDockWidgetArea ? Qt::LeftDockWidgetArea : area, w);
    if (floating) {
        w->setFloating(true);
        w->setGeometry(geo);
    }
    w->setVisible(shown);
}

void FolderTreeWindow::sourceChanged()
{
    FolderTreeWindow* w = s_instance;
    if (!w || w->m_pending) return;
    // called on every status update: one look per event loop pass is enough
    w->m_pending = true;
    QTimer::singleShot(0, w, [w] {
        w->m_pending = false;
        w->follow();
    });
}

QString FolderTreeWindow::currentPath() const
{
    const QModelIndex i = m_view->currentIndex();
    return i.isValid() ? QDir::cleanPath(m_model->filePath(i)) : QString();
}

void FolderTreeWindow::follow()
{
    Window* l = Window::sourceWindow();
    FilePane* p = l ? l->source() : nullptr;
    if (!p || p->isRemote() || p->path().contains(QLatin1String("://"))) return;
    const QString path = QDir::cleanPath(p->path());
    if (path == m_target && currentPath().compare(path, kCase) == 0) return;
    m_target = path;
    reveal();
}

void FolderTreeWindow::reveal()
{
    if (m_model->waits(m_target)) return;   // on a network drive not known to answer: later (drivesChanged)
    const QModelIndex idx = m_model->index(m_target);
    if (!idx.isValid()) return;
    m_syncing = true;
    for (QModelIndex up = idx.parent(); up.isValid(); up = up.parent()) m_view->expand(up);
    m_view->setCurrentIndex(idx);
    m_view->scrollTo(idx, QAbstractItemView::PositionAtCenter);
    showLevel(idx);
    m_syncing = false;
    m_keepSince.start();
}

// Sideways: scrollTo() moves only when the row is out of view entirely, so after a deep folder a shallow
// one stays cut off at the left. The row from its branch arrow on, with two levels of context; all the
// way left when it fits.
void FolderTreeWindow::showLevel(const QModelIndex& idx)
{
    QScrollBar* h = m_view->horizontalScrollBar();
    const QRect r = m_view->visualRect(idx);
    if (!r.isValid()) return;
    const int ind = m_view->indentation();
    const int start = h->value() + r.x() - ind;   // where the row's arrow starts, in content coordinates
    const int end = h->value() + r.x() + qMin(r.width(), m_view->fontMetrics().horizontalAdvance(idx.data().toString()) + 40);
    h->setValue(end <= m_view->viewport()->width() ? 0 : qMax(0, start - 2 * ind));
}

void FolderTreeWindow::keepInView()
{
    if (m_keepQueued || !m_keepSince.isValid() || m_keepSince.elapsed() > 3000) return;
    m_keepQueued = true;
    QTimer::singleShot(50, this, [this] {   // once per burst of rows, after the view laid them out
        m_keepQueued = false;
        const QModelIndex cur = m_view->currentIndex();
        if (!m_keepSince.isValid() || !cur.isValid()
            || QDir::cleanPath(m_model->filePath(cur)).compare(m_target, kCase) != 0)
            return;
        if (!m_view->viewport()->rect().contains(m_view->visualRect(cur))) {
            m_view->scrollTo(cur, QAbstractItemView::PositionAtCenter);
            showLevel(cur);
        }
    });
}

void FolderTreeWindow::openInSource(const QString& path)
{
    Window* l = Window::sourceWindow();
    FilePane* p = l ? l->source() : nullptr;
    if (!p || QDir::cleanPath(p->path()).compare(QDir::cleanPath(path), kCase) == 0) return;
    m_target = QDir::cleanPath(path);
    p->goTo(path);
}

bool FolderTreeWindow::s_startDone = false;

void FolderTreeWindow::rememberOpen()
{
    QSettings().setValue("window/folderTree", s_instance && !s_instance->isHidden());
}

void FolderTreeWindow::restoreAtStart(Window* first)
{
    if (s_startDone) return;   // later windows: the tree stays closed when it was closed
    s_startDone = true;
    if (QSettings().value("window/folderTree").toBool() && !s_instance) attachTo(first);
}

void FolderTreeWindow::drivesChanged()
{
    if (!m_model->updateWaiting()) return;
    m_model->drivesRedone();
    if (!m_target.isEmpty() && !m_model->waits(m_target)) reveal();   // the folder followed may be there now
}
