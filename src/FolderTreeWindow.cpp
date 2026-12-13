#include "FolderTreeWindow.h"
#include "FilePane.h"
#include "Window.h"
#include "ContextMenu.h"

#include <QDir>
#include <QFileSystemModel>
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

FolderTreeWindow::FolderTreeWindow(QWidget* parent)
    : QDockWidget(tr("Folder Tree"), parent)
{
    setObjectName("folderTree");   // the window keeps where it is docked with its window state
    setAttribute(Qt::WA_DeleteOnClose);
    m_model = new QFileSystemModel(this);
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
        if (!idx.isValid() || !l) return;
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
    const QModelIndex idx = m_model->index(m_target);
    if (!idx.isValid()) return;
    m_syncing = true;
    for (QModelIndex up = idx.parent(); up.isValid(); up = up.parent()) m_view->expand(up);
    m_view->setCurrentIndex(idx);
    m_view->scrollTo(idx);
    m_syncing = false;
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
