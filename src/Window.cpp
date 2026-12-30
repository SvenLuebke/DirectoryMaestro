// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Layouts.h"
#include "Window.h"
#include "Icons.h"
#include "Platform.h"
#include "Archive.h"
#include "Async.h"
#include "BarMenu.h"
#include "CommandRegistry.h"
#include "DisplayConfig.h"
#include "Backdrop.h"
#include "Tray.h"
#include "PreferencesDialog.h"
#include "StatusBar.h"
#include "TabArea.h"
#include "FilePane.h"
#include "FolderTreeWindow.h"
#include "FolderTab.h"
#include "JobPanel.h"
#include "ElidedLabel.h"
#include "JobQueue.h"
#include "MountWatcher.h"
#include "ToolbarBuilder.h"
#include "ToolbarEditor.h"

#include <algorithm>
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDrag>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QDir>
#include <QHash>
#include <QFileInfo>
#include <QDockWidget>
#include <QSplitter>
#include "PreviewPane.h"
#include "ComparePanel.h"
#include "FindPanel.h"
#include "FileView.h"
#include "SingleWindow.h"
#include <QLabel>
#include <QToolButton>
#include "AdminMode.h"
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QStorageInfo>
#include "Sftp.h"
#include "MenuHover.h"
#include <QStyle>
#include <QTimer>
#include <QPainter>
#include <QToolBar>
#include <QToolButton>

QList<Window*> Window::s_all;
QList<Window*> Window::s_mru;
QString Window::s_title;
bool Window::s_lockToolbars = true;
QString Window::s_statusDef;

/// A dock title bar with room for buttons of its own: the title, then `extra` (e.g. the preview's Edit),
/// then a small icon button for each of `actions` (e.g. the Jobs dock's Clear finished), then Float and Close
/// like the standard title bar. The title is an ElidedLabel (`<dock>DockTitle`). Dragging the title and
/// double-clicking it to float or dock work as before (QDockWidget handles the mouse on a custom title bar).
static QWidget* dockTitleBar(QDockWidget* dock, QWidget* extra, const QList<QAction*>& actions = {})
{
    auto* bar = new QWidget;
    bar->setObjectName(dock->objectName() + QStringLiteral("TitleBar"));
    auto* lay = new QHBoxLayout(bar);
    lay->setContentsMargins(6, 1, 1, 1);
    lay->setSpacing(2);
    auto* title = new ElidedLabel(dock->windowTitle());
    title->setObjectName(dock->objectName() + QStringLiteral("DockTitle"));
    QObject::connect(dock, &QDockWidget::windowTitleChanged, title, &ElidedLabel::setFullText);
    lay->addWidget(title, 1);
    if (extra) lay->addWidget(extra);
    auto tool = [&](const QIcon& icon, const QString& tip, const QString& name) {
        auto* b = new QToolButton;
        b->setObjectName(name);
        b->setIcon(icon);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        const int s = dock->style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, dock);
        b->setIconSize(QSize(s, s));
        lay->addWidget(b);
        return b;
    };
    for (QAction* a : actions)   // the button follows the action (enabled, text), the click runs it
        tool(a->icon(), a->text(), a->objectName())->setDefaultAction(a);
    const auto standard = [dock](QStyle::StandardPixmap p) { return dock->style()->standardIcon(p, nullptr, dock); };
    QToolButton* flt = tool(standard(QStyle::SP_TitleBarNormalButton), Window::tr("Float or dock"), "dockFloat");
    QToolButton* cls = tool(standard(QStyle::SP_TitleBarCloseButton), Window::tr("Close"), "dockClose");
    QObject::connect(flt, &QToolButton::clicked, dock, [dock] { dock->setFloating(!dock->isFloating()); });
    QObject::connect(cls, &QToolButton::clicked, dock, &QDockWidget::close);
    auto features = [dock, flt, cls] {
        flt->setVisible(dock->features() & QDockWidget::DockWidgetFloatable);
        cls->setVisible(dock->features() & QDockWidget::DockWidgetClosable);
    };
    features();
    QObject::connect(dock, &QDockWidget::featuresChanged, bar, features);
    return bar;
}

/// Builds an empty window: the two sides (tab rows with their status bars, in a splitter), the docks for jobs,
/// find and preview, the administrator note. Tabs and toolbars come afterwards (openNew, detachTab).
Window::Window()
{
    s_all << this;
    BarMenu::installAltClick();   // Alt+click on a toolbar button: its editor (once for the app)
    s_mru << this;   // until it is activated it ranks last
    setAttribute(Qt::WA_DeleteOnClose);
    resize(900, 650);

    // Central area = tabs + status bar, so the status bar starts where the file display starts
    // (QMainWindow's own status bar would run underneath the side toolbars).
    auto* central = new QWidget(this);
    auto* centralLay = new QVBoxLayout(central);
    centralLay->setContentsMargins(0, 0, 0, 0);
    centralLay->setSpacing(0);
    // Two sides, each a tab row of its own; the right one is shown in dual layout.
    m_split = new QSplitter(Qt::Horizontal, central);
    m_split->setObjectName("sides");
    m_split->setChildrenCollapsible(false);
    const DisplayConfig startCfg = DisplayConfig::load();
    for (int side = 0; side < 2; ++side) {
        // a column per side: its tabs, and under them its own status bar
        auto* column = new QWidget(m_split);
        column->setObjectName(side == 0 ? "leftSide" : "rightSide");
        auto* colLay = new QVBoxLayout(column);
        colLay->setContentsMargins(0, 0, 0, 0);
        colLay->setSpacing(0);
        auto* area = new TabArea(column);
        area->setObjectName(side == 0 ? "leftTabs" : "rightTabs");
        colLay->addWidget(area, 1);
        connect(area, &TabArea::tabInserted, this, [this, side](QWidget* page) {
            if (auto* t = qobject_cast<FolderTab*>(page)) placePathActions(t, side);
        });
        // flat: no sunken frames around the items, thin plain lines between the sections
        StatusBarWidget* sections = nullptr;
        QStatusBar* bar = StatusBarWidget::makeBar(column, &sections);
        bar->setObjectName(side == 0 ? "windowStatus" : "rightStatus");
        sections->setObjectName(side == 0 ? "leftSections" : "rightSections");
        sections->setDefinition(statusTemplate());
        colLay->addWidget(bar);
        m_side[side].column = column;
        m_side[side].bar = bar;
        m_side[side].sections = sections;
        area->applyDisplay(startCfg);
        m_sides[side] = area;
        m_split->addWidget(column);
        connect(area, &TabArea::newTabRequested, this, [this, side] {
            setActiveSide(side);
            runCommand(Cmd::TabNew, {});
        });
        connect(area, &TabArea::barPressed, this, [this, side] { setActiveSide(side); });
        connect(area, &TabArea::tabCloseRequested, this, [this, side](int i) { closeTabAt(side, i); });
        connect(area, &TabArea::currentChanged, this, [this] {
            updateActiveMarks();
            updateStatus();   // every side's status bar shows its own tab
        });
        connect(area, &TabArea::tabMouseAction, this, [this, side](int i, const QString& b) { onTabMouse(side, i, b); });
        connect(area, &TabArea::tabDraggedOut, this, [this, side](int i) { startTabDrag(side, i); });
    }
    showSide1(false);
    centralLay->addWidget(m_split, 1);
    setCentralWidget(central);
    m_pathButtonsInner = startCfg.pathButtonsInner;   // the bars beside the path come with the toolbars (setPathBars)
    setAcceptDrops(true);   // tabs dragged from other windows

    // Administrator mode (an elevated Directory Maestro started for a limited time): a red note with the time left
    // (in the left side's status bar: that side is always shown)
    QStatusBar* adminBar = m_side[0].bar;
    m_adminLabel = new QLabel(adminBar);
    m_adminLabel->setObjectName("adminLabel");
    m_adminLabel->setStyleSheet(QStringLiteral("QLabel{background:#c62828;color:white;font-weight:bold;padding:1px 6px;border-radius:3px;}"));
    m_adminEnd = new QToolButton(adminBar);
    m_adminEnd->setObjectName("adminEnd");
    m_adminEnd->setText(tr("End"));
    m_adminEnd->setToolTip(tr("End administrator mode now (closes these administrator windows)"));
    connect(m_adminEnd, &QToolButton::clicked, this, [] { AdminMode::endNow(); });
    m_adminLabel->hide();   // put into the bar only while the mode is on (updateAdminNote)
    m_adminEnd->hide();
    connect(&AdminMode::notifier(), &AdminMode::Notifier::tick, this, &Window::updateAdminNote);
    connect(&AdminMode::notifier(), &AdminMode::Notifier::ended, this, &Window::updateAdminNote);
    updateAdminNote();

    setDockCorners();
    // Job queue lives in a dock at the bottom; hidden until the first job is started.
    m_jobsDock = new QDockWidget(tr("Jobs"), this);
    m_jobsDock->setObjectName("jobs");
    auto* jobs = new JobPanel(m_jobsDock);
    m_jobsDock->setWidget(jobs);
    m_jobsDock->setTitleBarWidget(dockTitleBar(m_jobsDock, nullptr, {jobs->clearAction()}));   // Clear finished beside Close
    addDockWidget(Qt::BottomDockWidgetArea, m_jobsDock);
    m_jobsDock->hide();

    // Find: below the file displays too, above the jobs when both are shown
    m_find = new FindPanel(this);
    m_findDock = new QDockWidget(tr("Find"), this);
    m_findDock->setObjectName("find");
    m_findDock->setWidget(m_find);
    addDockWidget(Qt::BottomDockWidgetArea, m_findDock);
    splitDockWidget(m_findDock, m_jobsDock, Qt::Vertical);
    m_findDock->hide();
    connect(m_find, &FindPanel::closeRequested, this, [this] {
        m_findDock->hide();
        if (FilePane* p = source()) p->view()->setFocus();
    });
    connect(m_findDock, &QDockWidget::visibilityChanged, this, [this](bool on) { if (!on) m_find->stop(); });
    connect(m_find, &FindPanel::keepFolderToggled, this, [this](bool on) { if (!on) syncFindFolder(true); });

    // Compare Folders: where Find is, as a tab beside it when both are open
    m_compare = new ComparePanel(this);
    m_compareDock = new QDockWidget(tr("Compare Folders"), this);
    m_compareDock->setObjectName("compare");
    m_compareDock->setWidget(m_compare);
    addDockWidget(Qt::BottomDockWidgetArea, m_compareDock);
    tabifyDockWidget(m_findDock, m_compareDock);
    m_compareDock->hide();
    connect(m_compareDock, &QDockWidget::visibilityChanged, this, [this](bool on) {
        if (!on && m_compareDock->isHidden()) m_compare->clear();   // closed (not just behind Find's tab)
    });

    m_preview = new PreviewPane;
    m_preview->applyDisplay(startCfg);
    m_previewDock = new QDockWidget(tr("Preview"), this);
    m_previewDock->setObjectName("preview");   // shown or not is kept with the window state
    m_previewDock->setWidget(m_preview);
    m_previewDock->setTitleBarWidget(dockTitleBar(m_previewDock, m_preview->editBar()));   // Edit beside the dock's buttons
    // its title: what the preview says (the name of the file or folder on screen; "Preview" while there is none)
    connect(m_preview, &PreviewPane::titleChanged, this, [this](const QString& title) {
        if (auto* t = m_previewDock->findChild<ElidedLabel*>("previewDockTitle"))
            t->setFullText(title.isEmpty() ? m_previewDock->windowTitle() : title);
    });
    addDockWidget(Qt::RightDockWidgetArea, m_previewDock);
    m_previewDock->hide();
    connect(m_previewDock, &QDockWidget::visibilityChanged, this, [this] {
        updatePreview();
        syncCheckedActions();
    });

    // Drive buttons follow the changes the MountWatcher reports (Linux: the kernel tells it; Windows: device
    // notifications and a poll in a worker thread).
    connect(&MountWatcher::instance(), &MountWatcher::volumesChanged, this, &Window::refillDrives);
}

/// Fills the window's drive bars again (ToolbarBuilder::fillDrives): the drives changed, or how they are labelled.
void Window::refillDrives()
{
    for (auto& tb : m_driveBars)
        if (tb) ToolbarBuilder::fillDrives(tb, this);
}

/// Takes the window out of the window lists; a folder tree docked here moves to another window.
Window::~Window()
{
    s_all.removeOne(this);
    s_mru.removeOne(this);
    FolderTreeWindow::hostClosing(this);   // docked here: it moves to another window
    updateAllRoles();
}

/// Builds the toolbars of every window again from the configuration (after Customize Toolbars saved).
void Window::reloadAllToolbars()
{
    for (Window* l : std::as_const(s_all)) l->reloadToolbars();
}

/// Shows the job queue dock and brings it to the front.
/// Shows the Jobs dock. Opened from hidden (and docked), it gets the height of one job (JobPanel::sizeHint),
/// so the file displays keep their room; a dock made taller stays so while it is open.
void Window::showJobs()
{
    const bool opening = m_jobsDock->isHidden();
    m_jobsDock->show();
    m_jobsDock->raise();
    if (opening && !m_jobsDock->isFloating())   // the dock's size hint: the panel's plus its title bar
        resizeDocks({m_jobsDock}, {m_jobsDock->sizeHint().height()}, Qt::Vertical);
}

/// Shows find results (FindResults, "find:<n>") in a tab: the current one if it shows find results
/// already, else another unlocked find-results tab of this window, else a new tab. Returns its pane.
FilePane* Window::showResults(const QString& url)
{
    FolderTab* use = nullptr;
    if (FolderTab* cur = currentTab(); cur && cur->source()->isResults() && !cur->isLocked()) use = cur;
    if (!use)
        for (FolderTab* t : allTabs())
            if (t->source()->isResults() && !t->isLocked()) { use = t; break; }
    if (!use) {
        newTab(url);
        return source();
    }
    const int side = sideOf(use);
    m_sides[side]->setCurrentIndex(m_sides[side]->indexOf(use));
    setActiveSide(side);
    use->source()->goTo(url);   // Back in that tab returns to the results before
    return use->source();
}

/// Opens the find panel (Ctrl+F) at the source pane's folder (the home folder without one) with the focus in
/// it; returns it. Example: window->showFind()->setPattern("*.txt", {})
FindPanel* Window::showFind()
{
    // the folder of the source pane, unless "Keep folder" is on (or it shows find results, or a
    // server / an archive, which cannot be searched)
    syncFindFolder(true);
    if (m_find->folder().isEmpty()) m_find->setFolder(QDir::homePath());
    m_findDock->show();
    m_findDock->raise();
    m_find->focusInput();
    return m_find;
}

/// Opens the Compare Folders panel (in the dock with Find) comparing `left` and `right`; while it is open the
/// file lists show the result in their Compare column. Returns it. Tools > Compare Folders
/// (CmdRun::FileCompareFolders). Example: window->showCompare("D:/a", "E:/a")
ComparePanel* Window::showCompare(const QString& left, const QString& right)
{
    const bool opening = m_compareDock->isHidden();
    m_compareDock->show();
    m_compareDock->raise();
    if (opening && !m_compareDock->isFloating())   // as low as its buttons: the file lists keep the room
        resizeDocks({m_compareDock}, {m_compareDock->sizeHint().height()}, Qt::Vertical);
    m_compare->setFolders(left, right);
    return m_compare;
}

/// While the find panel is open its folder follows the SOURCE folder (navigating, another tab or side),
/// unless "Keep" is on, a search runs, or the SOURCE is a server, an archive or find results. Only a
/// change of the SOURCE folder is taken (force: also the same one again), so a folder typed into the
/// panel stays until the window shows another one.
void Window::syncFindFolder(bool force)
{
    if (m_find->isSearching() || m_find->keepFolder()) return;
    if (!force && !m_findDock->isVisible()) return;
    FilePane* p = source();
    if (!p || p->isRemote()) return;
    if (!force && p->path() == m_findSynced) return;
    m_findSynced = p->path();
    m_find->setFolder(p->path());
}

/// Settings windows are not modal (the windows stay usable) and open once; see SingleWindow.h
void Window::openToolbarEditor()
{
    ToolbarEditor::open(this);
}

/// Opens Preferences (once; not modal), at page if given. Example: window->openPreferences("columns")
void Window::openPreferences(const QString& page)
{
    PreferencesDialog* dlg = showSingle<PreferencesDialog>([this] { return new PreferencesDialog(this); });
    if (!page.isEmpty()) dlg->showPage(page);
}

/// Runs a command, a one-line command, a function (several lines) or a program line in this window, with
/// args added; selection codes are filled first (runFunction). An unknown one shows a message.
/// Used by buttons, mouse actions and scripts. Example: window->runCommand("nav.goto", {{"path", "D:/"}})
void Window::runCommand(const QString& id, const QVariantMap& args)
{
    // everything goes through runFunction: it fills the selection codes ({f!}, {D}, ...) first
    if (CommandRegistry::instance().find(id)) { CommandRegistry::runFunction(this, {{id, args, 0}}); return; }
    if (CommandRegistry::isFunction(id)) {   // a multi-line function: every line, in order
        QList<CommandRegistry::FunctionLine> lines;
        QString err;
        if (CommandRegistry::parseFunction(id, &lines, &err)) CommandRegistry::runFunction(this, lines);
        else showMessage(err);
        return;
    }
    QString lineId;
    QVariantMap lineArgs;
    if (CommandRegistry::parseLine(id, &lineId, &lineArgs)) {   // a one-line command, "Go UP"
        for (auto it = args.cbegin(); it != args.cend(); ++it) lineArgs.insert(it.key(), it.value());
        CommandRegistry::runFunction(this, {{lineId, lineArgs, 0}});
    } else if (CommandRegistry::isExternalLine(id)) {   // a program: "echo.exe {F!}"
        CommandRegistry::runFunction(this, {{QString(Cmd::ItemExec), {{QStringLiteral("line"), id}}, 0}});
    } else showMessage(tr("Unknown command: %1").arg(id));
}

/// The window title template from Preferences ("{dir}" when none is set), cached.
QString Window::titleTemplate()
{
    if (s_title.isEmpty()) s_title = DisplayConfig::load().windowTitle;
    if (s_title.isEmpty()) s_title = QStringLiteral("{dir}");
    return s_title;
}

/// The status bar definition in use (Preferences, else the default one), cached.
QString Window::statusTemplate()
{
    if (s_statusDef.isEmpty()) s_statusDef = DisplayConfig::load().statusBar;
    if (s_statusDef.trimmed().isEmpty()) s_statusDef = StatusCodes::defaultDefinition();
    return s_statusDef;
}

/// Fills in a title template (same codes as the status bar: {dir}, {name}, {tab}, {tabs}, {tf}, {ls}...).
QString Window::expandTitle(const QString& pattern) const
{
    return StatusCodes::expandPlain(pattern, statusInfo());
}

/// current values for the status bar / title codes: of the active side, or of side 0 (left) / 1 (right)
StatusInfo Window::statusInfo() const { return statusInfo(m_activeSide); }

/// The current values for the status bar and title codes of side 0 (left) or 1 (right): folder, tab, counts,
/// selection, free space, SOURCE / DEST.
StatusInfo Window::statusInfo(int side) const
{
    side = side == 1 ? 1 : 0;
    StatusInfo in;
    const FolderTab* sideTab = currentTab(side);
    const FilePane* p = sideTab ? sideTab->source() : nullptr;
    if (p) {
        const FilePane::Stats st = p->stats();
        in.selFiles = st.selFiles; in.selDirs = st.selDirs;
        in.totFiles = st.totFiles; in.totDirs = st.totDirs;
        in.selBytes = st.selBytes; in.totBytes = st.totBytes;
        const FilePane::FilterStats fs = p->filterStats();
        in.hidFiles = fs.hidFiles; in.hidDirs = fs.hidDirs; in.hidBytes = fs.hidBytes;
        in.showEverything = fs.showEverything;
        const QString vm = p->viewMode();
        in.viewMode = vm == QLatin1String("list") ? tr("List") : vm == QLatin1String("icons") ? tr("Small Icons")
                    : vm == QLatin1String("thumbnails") ? tr("Thumbnails") : p->isRecursive() ? tr("Recursive") : tr("Details");
        const QString path = p->path();
        in.dir = Vfs::shownPath(path);
        in.name = Remote::isRemote(path) ? Remote::fileName(path) : QFileInfo(path).fileName();
        if (in.name.isEmpty()) in.name = in.dir;   // "/" or "C:\"
    }
    // dual layout: the other side is the destination; the active side is SOURCE and the other DEST while
    // this is the SOURCE window. Single layout: this window's role among the windows.
    if (m_dual) {
        const FolderTab* other = currentTab(1 - side);
        if (other && other->source()) in.dest = Vfs::shownPath(other->source()->path());
        if (role() == SourceRole) in.windowState = side == m_activeSide ? tr("SOURCE") : tr("DEST");
    } else {
        if (const FilePane* d = dest()) in.dest = Vfs::shownPath(d->path());
        switch (role()) {
        case SourceRole: in.windowState = tr("SOURCE"); break;
        case DestRole: in.windowState = tr("DEST"); break;
        default: break;
        }
    }
    in.tab = m_sides[side]->currentIndex() + 1;
    in.tabs = m_sides[side]->count();
    const Side& s = m_side[side];
    in.diskFree = s.freeAvail;
    in.diskTotal = s.freeTotal;
    in.diskRoot = s.diskRoot;
    in.diskLabel = s.diskLabel;
    in.fileSystem = s.fileSystem;
    return in;
}

/// Applies saved display settings (Preferences) to every window: title and status bar templates, every pane's
/// display, tab row options, path field colours, backdrops, toolbar lock.
void Window::applyDisplayToAll(const DisplayConfig& cfg)
{
    s_title = cfg.windowTitle;
    s_statusDef = cfg.statusBar;
    for (Window* l : std::as_const(s_all)) {
        for (const Side& s : l->m_side) s.sections->setDefinition(statusTemplate());
        l->updateStatus();
    }
    for (Window* l : std::as_const(s_all))
        for (FolderTab* t : l->allTabs()) {
            t->pane()->applyDefaults(cfg);   // a pane's own zoom, columns, sorting stay unless they changed here
            t->updateIcon();
        }
    for (Window* l : std::as_const(s_all)) {
        if (l->m_preview) l->m_preview->applyDisplay(cfg);
        for (TabArea* a : l->m_sides) a->applyDisplay(cfg);
        l->updateActiveMarks();   // the path field colours
        l->updatePathActions(&cfg);   // where the bars beside the path are
        l->update();              // the backdrops
        for (QAbstractItemView* v : l->findChildren<QAbstractItemView*>()) v->viewport()->update();
    }
    s_lockToolbars = cfg.lockToolbars;
    for (Window* l : std::as_const(s_all)) l->applyToolbarLock();
}

/// The side docks (folder tree, preview) reach down to the status bar, so the bottom docks (Find, Jobs)
/// are as wide as the file displays, single or dual pane, not across the preview. Set when the window is
/// made and again by restoreWindowState.
void Window::setDockCorners()
{
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
}

/// QMainWindow::restoreState (where the toolbars and docks sit), then the dock corners again: a saved
/// state holds them too, and one saved before they were set would put the bottom docks across the whole
/// window. Returns what restoreState returns. Every restore of a window state goes through here.
///
/// `placedBy` is the configured placement the state was saved with (barPlacement); a null string (a state
/// saved before it was kept) counts as unchanged, so an upgrade keeps the bars where they are. When the configuration places the bars otherwise now (an area or a break changed in
/// Customize Toolbars or in setup.json), the bars go where it says (ToolbarBuilder::placeBars); the docks
/// stay as saved. Bars the person dragged elsewhere under the same configuration stay where they were.
///
/// First a restore that Qt still holds back is settled. A state restored while the window was hidden and
/// maximized (openNew) waits in QMainWindowLayout for the final size, and a second restoreState soon after
/// (the session or a layout, Layouts::apply) deletes the layout items it still points to: the next layout
/// pass then crashed (pure virtual call). splitDockWidget settles it first (Qt's applyRestoredState); the
/// split itself (Find above Jobs, as the constructor makes them) is replaced by the state right after.
bool Window::restoreWindowState(const QByteArray& state, const QString& placedBy)
{
    splitDockWidget(m_findDock, m_jobsDock, Qt::Vertical);
    const bool ok = restoreState(state);
    setDockCorners();
    if (m_compare->left().isEmpty()) m_compareDock->hide();   // a saved state may show it: there is no comparison
    if (!placedBy.isNull() && placedBy != m_barPlacement) ToolbarBuilder::placeBars(this, ToolbarBuilder::loadConfig());
    return ok;
}

/// The window's toolbars made from the configuration (not the bars beside the path fields).
QList<QToolBar*> Window::configBars() const
{
    QList<QToolBar*> out;
    for (const auto& tb : m_configBars)
        if (tb) out << tb;
    return out;
}

/// movable / floatable as Lock Toolbars says
void Window::applyToolbarLock()
{
    for (auto& tb : m_configBars) {
        if (!tb) continue;
        tb->setMovable(!s_lockToolbars);
        tb->setFloatable(!s_lockToolbars);
        // a bar floating on its own would stay out of reach: back to the top
        if (s_lockToolbars && tb->isFloating()) addToolBar(Qt::TopToolBarArea, tb);
        // a bar of only drive buttons stays hidden while it has none (a restored window state may show it)
        if (tb->property("onlyDrives").toBool() && tb->property("driveCount").toInt() == 0) tb->hide();
    }
    syncCheckedActions();
}

/// Sets the checked state of the checkable buttons and menu entries from the source pane and the window:
/// Recursive View, Show Hidden, Folders First, the view modes, Preview Pane, Lock Toolbars.
void Window::syncCheckedActions()
{
    const FilePane* p = source();
    for (QAction* a : std::as_const(m_actions)) {
        const QString id = a->property("commandId").toString();
        if (id == QLatin1String(Cmd::LayoutSyncNavigation)) {
            const QSignalBlocker b(a);
            a->setChecked(m_syncNav);
        } else if (id == QLatin1String(Cmd::ViewRecursive)) {
            const QSignalBlocker b(a);
            a->setChecked(p && p->isRecursive());
        } else if (id == QLatin1String(Cmd::ViewFoldersFirst)) {
            const QSignalBlocker b(a);
            a->setChecked(p && p->foldersFirst());
        } else if (id == QLatin1String(Cmd::ViewDetails) || id == QLatin1String(Cmd::ViewList)
                   || id == QLatin1String(Cmd::ViewSmallIcons) || id == QLatin1String(Cmd::ViewThumbnails)) {
            static const QHash<QString, QString> modeOf{{Cmd::ViewDetails, "details"}, {Cmd::ViewList, "list"},
                                                        {Cmd::ViewSmallIcons, "icons"}, {Cmd::ViewThumbnails, "thumbnails"}};
            const QSignalBlocker b(a);
            a->setChecked(p && p->viewMode() == modeOf.value(id));
        } else if (id == QLatin1String(Cmd::ViewLockToolbars)) {
            const QSignalBlocker b(a);
            a->setChecked(s_lockToolbars);
        } else if (id == QLatin1String(Cmd::ViewPreview)) {
            const QSignalBlocker b(a);
            a->setChecked(m_previewDock && !m_previewDock->isHidden());
        } else if (id == QLatin1String(Cmd::ViewShowHidden)) {
            const QSignalBlocker b(a);
            a->setChecked(m_showHidden);
        }
    }
}

/// bars to show/hide + Customize (Alt+right-click on a bar)
QMenu* Window::createPopupMenu()
{
    QMenu* m = QMainWindow::createPopupMenu();
    if (!m) m = new QMenu(this);
    m->addSeparator();
    QAction* lock = m->addAction(tr("Lock Toolbars"));
    lock->setObjectName("lockToolbars");
    lock->setCheckable(true);
    lock->setChecked(s_lockToolbars);
    connect(lock, &QAction::triggered, this, [this](bool on) { runCommand(Cmd::ViewLockToolbars, {{"checked", on}}); });
    QAction* a = m->addAction(tr("Customize Toolbars..."));
    a->setObjectName("customizeToolbars");
    // Deferred: opening the dialog may rebuild the very menu this action lives in.
    connect(a, &QAction::triggered, this, [this] { QTimer::singleShot(0, this, [this] { openToolbarEditor(); }); });
    return m;
}

/// Right-clicks that nothing below handled: on the bars, BarMenu (drive buttons: the Explorer menu; a bar's
/// free space: the toolbar menu with Customize Toolbars; Alt+right-click edits). Docks, tab row: no menu.
void Window::contextMenuEvent(QContextMenuEvent* e)
{
    BarMenu::contextMenu(this, e->globalPos(), e->modifiers() & Qt::AltModifier);
    e->accept();
}

/// The window backdrop: behind everything that does not paint a background of its own (bars, tab row,
/// margins). It is placed for the whole window, so it does not move with the widgets.
void Window::paintEvent(QPaintEvent* e)
{
    if (const Backdrop::Spec bd = Backdrop::get(Backdrop::WindowFrame); bd.isOn()) {
        QPainter p(this);
        Backdrop::paint(p, rect(), bd, palette().color(backgroundRole()));
    }
    QMainWindow::paintEvent(e);
}

/// Opens a new window at path with the toolbars, the saved window size and bar positions; it becomes the
/// SOURCE window. Example: Window::openNew(QDir::homePath())
Window* Window::openNew(const QString& path)
{
    // the settings for the whole program first: the window's parts use them while they are made
    // (the icon theme: the preview's mode buttons take their pictures in its constructor)
    const DisplayConfig dc = DisplayConfig::load();
    MenuHover::setEnabled(dc.openMenusOnHover);
    dc.applyGlobal();
    auto* l = new Window;
    l->m_showHidden = dc.showHidden;   // Preferences > File Displays > Filters
    l->newTab(path);
    ToolbarBuilder::build(l);
    l->syncCheckedActions();

    QSettings s;
    FolderTreeWindow::restoreAtStart(l);   // open at the last exit: back, before the state places it
    if (s.contains("window/geometry")) l->restoreGeometry(s.value("window/geometry").toByteArray());
    if (s.contains("window/state"))    l->restoreWindowState(s.value("window/state").toByteArray(), s.value("window/barPlacement").toString());
    if (FolderTreeWindow* t = FolderTreeWindow::instance(); t && t->parentWidget() == l) t->show();
    s_lockToolbars = dc.lockToolbars;
    l->applyToolbarLock();
    ToolbarBuilder::applyVisibility(l);   // setup.json decides which bars are shown
    l->show();
    l->markActive();   // a new window becomes SOURCE; the one used before turns into DEST
    return l;
}

// ------------------------------------------------------------------ source / destination

/// Activating the window makes it the SOURCE (markActive); dialogs and floating bars don't count.
bool Window::event(QEvent* e)
{
    const bool r = QMainWindow::event(e);
    // Only windows count: dialogs and floating toolbars stealing focus must not change the roles.
    if (e->type() == QEvent::WindowActivate) markActive();
    return r;
}

/// makes this window the SOURCE (called when the window is activated)
void Window::markActive()
{
    s_mru.removeOne(this);
    s_mru.prepend(this);
    MountWatcher::instance().refresh();   // cheap, async, throttled: catches mounts we might have missed
    updateAllRoles();
}

/// Whether this window is the SOURCE (activated last), the DEST (activated before, unless the SOURCE window
/// is in dual layout and has its destination inside) or neither.
Window::Role Window::role() const
{
    Window* src = s_mru.value(0, nullptr);
    if (src == this) return SourceRole;
    const FolderTab* t = src ? src->currentTab() : nullptr;
    const bool srcDual = t && src->isDual();   // a dual-pane source keeps its destination inside its own window
    if (src && !srcDual && s_mru.value(1, nullptr) == this) return DestRole;
    return NoRole;
}

/// the title template, with the administrator note in front
void Window::updateWindowTitle()
{
    const QString t = expandTitle(titleTemplate());
    setWindowTitle(AdminMode::active() ? tr("[Administrator %1] %2").arg(AdminMode::remainingText(), t) : t);
}

/// the administrator mode note ("Administrator: 5 min left") and the title
void Window::updateAdminNote()
{
    const bool on = AdminMode::active();
    // in the status bar only while the mode is on: QStatusBar takes its height from every item, hidden ones
    // too, and the End button would make the left side's bar higher than the right one's
    if (on != m_adminShown) {
        QStatusBar* bar = m_side[0].bar;
        for (QWidget* w : {static_cast<QWidget*>(m_adminLabel), static_cast<QWidget*>(m_adminEnd)}) {
            if (on) { bar->addPermanentWidget(w); w->show(); }
            else bar->removeWidget(w);   // hides it
        }
        m_adminShown = on;
    }
    if (on) {
        const bool soon = AdminMode::msecsLeft() <= 60000;
        m_adminLabel->setText(soon ? tr("Administrator: %1 left, then this window closes").arg(AdminMode::remainingText())
                                   : tr("Administrator: %1 left").arg(AdminMode::remainingText()));
    }
    updateWindowTitle();
}

/// Shows the window's role (SOURCE / DEST, code {ls}) in both status bars and the title.
void Window::updateRole()
{
    // {ls} in the status bars (and the title) shows SOURCE / DEST
    for (int side = 0; side < 2; ++side) m_side[side].sections->setInfo(statusInfo(side));
    updateWindowTitle();
}

/// updateRole for every window; the folder tree follows the SOURCE.
void Window::updateAllRoles()
{
    for (Window* l : std::as_const(s_all)) l->updateRole();
    FolderTreeWindow::sourceChanged();   // the folder tree follows the SOURCE
}

/// The current tab of the active side (nullptr without one).
FolderTab* Window::currentTab() const { return currentTab(m_activeSide); }
/// The current tab of side 0 (left) or 1 (right).
FolderTab* Window::currentTab(int side) const { return qobject_cast<FolderTab*>(tabs(side)->currentWidget()); }

/// The side a tab is on: 0 (left), 1 (right), -1 when it is not a tab of this window.
int Window::sideOf(const FolderTab* t) const
{
    for (int side = 0; side < 2; ++side)
        if (t && m_sides[side]->indexOf(const_cast<FolderTab*>(t)) >= 0) return side;
    return -1;
}

/// Every tab of the window, the left side's first.
QList<FolderTab*> Window::allTabs() const
{
    QList<FolderTab*> out;
    for (TabArea* a : m_sides)
        for (int i = 0; i < a->count(); ++i)
            if (auto* t = qobject_cast<FolderTab*>(a->widget(i))) out << t;
    return out;
}

/// Shows or hides the right side (its tabs and status bar).
void Window::showSide1(bool on)
{
    m_sides[1]->setVisible(on);
    m_side[1].column->setVisible(on);
}

/// Dual layout on (two sides; an empty right side gets a tab at the left one's folder) or off (the right
/// side's tabs are kept, hidden, for the next time).
void Window::setDual(bool on)
{
    if (on == m_dual) { if (on) showSide1(true); return; }
    m_dual = on;
    if (on) {
        if (m_sides[1]->count() == 0) newTab(source() ? source()->path() : QDir::homePath(), 1);
        showSide1(true);
        m_split->setSizes({1, 1});
    } else {
        showSide1(false);   // its tabs stay for the next time
        m_activeSide = 0;
    }
    updateActiveMarks();
    updateStatus();
    updatePathActions();
    syncCheckedActions();
    updateAllRoles();   // other windows' SOURCE/DEST labels depend on the layout
}

/// The bars beside every path field ("area": "path"), from ToolbarBuilder::build: every pane of the
/// window gets its own copies now, and every tab that comes later (placePathActions).
void Window::setPathBars(const QList<QJsonObject>& bars)
{
    m_pathBars = bars;
    for (FolderTab* t : allTabs()) placePathActions(t, qMax(0, sideOf(t)));
}

/// Gives tab t its copies of the path bars (ToolbarBuilder::pathBar): right of its path field; on the right
/// side left of it when Preferences > Dual Pane says so (DisplayConfig::pathButtonsInner: towards the other
/// side). A bar hidden in this window stays hidden in the new copy; on the right side "Same Folder in the
/// Other Pane" shows its arrow mirrored (to the left pane). Called whenever a tab comes into a side
/// (TabArea::tabInserted), by setPathBars and when the setting changes (updatePathActions).
void Window::placePathActions(FolderTab* t, int side)
{
    QList<QToolBar*> bars;
    for (const QJsonObject& o : std::as_const(m_pathBars)) {
        QToolBar* tb = ToolbarBuilder::pathBar(o, this, t->pane());
        for (FolderTab* other : allTabs())   // shown or hidden as the window's other copies are now
            for (QToolBar* b : other->pane()->pathBars())
                if (other != t && b->objectName() == tb->objectName()) tb->setProperty("cfgVisible", b->property("cfgVisible"));
        if (side == 1)
            for (QAction* a : tb->actions())
                if (a->property("commandId") == QLatin1String(Cmd::LayoutFolderToOther)) a->setIcon(Icons::mirrored(a->icon()));
        bars << tb;
    }
    t->pane()->setPathBars(bars, side == 1 && m_pathButtonsInner);
    updatePathActions();
}

/// The path bars' buttons that only work in the dual layout (Swap Panes) are shown in it only. With the display
/// settings (cfg, when they change) also where the bars are. Called by placePathActions, setDual and
/// applyDisplayToAll.
void Window::updatePathActions(const DisplayConfig* cfg)
{
    if (cfg && cfg->pathButtonsInner != m_pathButtonsInner) {
        m_pathButtonsInner = cfg->pathButtonsInner;
        for (FolderTab* t : allTabs()) placePathActions(t, qMax(0, sideOf(t)));
        return;
    }
    for (FolderTab* t : allTabs())
        for (QToolBar* tb : t->pane()->pathBars())
            for (QAction* a : tb->actions())
                if (a->property("commandId") == QLatin1String(Cmd::LayoutSwapPanes)) a->setVisible(m_dual);
}

/// layout.folderToOther: dual layout on, and the other side's current tab goes to the SOURCE pane's folder.
void Window::folderToOther()
{
    FilePane* p = source();
    if (!p) return;
    const QString path = p->path();
    const int from = m_activeSide;
    setDual(true);   // a new right side starts at this folder already
    FolderTab* other = currentTab(1 - from);
    if (!other || Platform::pathsEqual(other->pane()->path(), path)) return;
    m_syncExpect.insert(other, path);
    other->pane()->goTo(path);
}

/// layout.swapPanes: the current tabs of both sides exchange their folders (dual layout only); the active
/// side stays. Synchronized navigation does not follow these moves.
void Window::swapPanes()
{
    if (!m_dual) return;
    FolderTab* a = currentTab(0);
    FolderTab* b = currentTab(1);
    if (!a || !b) return;
    const QString pa = a->pane()->path(), pb = b->pane()->path();
    if (Platform::pathsEqual(pa, pb)) return;
    m_syncExpect.insert(a, pb);
    m_syncExpect.insert(b, pa);
    a->pane()->goTo(pb);
    b->pane()->goTo(pa);
}

/// Synchronized navigation on or off (layout.syncNavigation); the window's buttons and menu entries follow.
void Window::setSyncNavigation(bool on)
{
    m_syncNav = on;
    for (int side = 0; side < 2; ++side)
        if (FolderTab* t = currentTab(side)) m_seenPath.insert(t, t->pane()->path());   // compared from here on
    syncCheckedActions();
}

/// Synchronized navigation: tab t went to path. While it is on in dual layout and t is its side's current
/// tab, the other side's current tab does the same step: into the same sub-folders (by name, below its own
/// folder; a message when they are not there), or out of the same folders (Up, and Back to a folder above;
/// only folders of the same name, so a step it could not follow leaves both in step again afterwards).
/// Other jumps (a drive, a bookmark) leave the other side where it is, and so do the moves the window
/// made itself (folderToOther, swapPanes, this function). Works for every kind of folder (Vfs::parentOf).
void Window::followOtherSide(FolderTab* t, const QString& path)
{
    const QString before = m_seenPath.value(t);
    m_seenPath.insert(t, path);
    if (m_syncExpect.contains(t) && Platform::pathsEqual(m_syncExpect.take(t), path)) return;   // our own move
    const int side = sideOf(t);
    if (!m_dual || !m_syncNav || before.isEmpty() || side < 0 || currentTab(side) != t) return;
    FolderTab* other = currentTab(1 - side);
    if (!other) return;
    const QString there = other->pane()->path();
    QString target;
    // down: path is below the folder before -> the names in between, below the other side's folder
    QStringList names;
    QString p = path;
    for (int i = 0; i < 64 && !p.isEmpty() && !Platform::pathsEqual(p, before); ++i) {
        names.prepend(Vfs::fileName(p));
        p = Vfs::parentOf(p);
    }
    if (!p.isEmpty() && !names.isEmpty()) {
        target = there;
        for (const QString& n : std::as_const(names)) target = Vfs::join(target, n);
        if (!Vfs::isVirtual(target) && !QFileInfo(target).isDir()) {
            showMessage(tr("Synchronized navigation: the other pane has no folder \"%1\"").arg(names.join(QLatin1Char('/'))));
            return;
        }
    } else {
        // up: the folder before is below path -> the other side leaves the same folders, deepest first, as
        // long as its own have the same names (one it did not go into, because it has none, it does not leave)
        QStringList left;   // the folders this side left, deepest first
        p = before;
        while (left.size() < 64 && !p.isEmpty() && !Platform::pathsEqual(p, path)) { left << Vfs::fileName(p); p = Vfs::parentOf(p); }
        if (p.isEmpty() || left.isEmpty()) return;   // somewhere else: the other side stays
        target = there;
        for (const QString& n : std::as_const(left)) {
            if (target.isEmpty() || !Platform::pathsEqual(Vfs::fileName(target), n)) break;
            target = Vfs::parentOf(target);
        }
        if (target.isEmpty() || Platform::pathsEqual(target, there)) return;
    }
    m_syncExpect.insert(other, target);
    other->pane()->goTo(target);
}

/// Makes side 0 or 1 the active one (SOURCE pane, coloured path field); 1 only in dual layout.
void Window::setActiveSide(int side)
{
    side = (side == 1 && m_dual) ? 1 : 0;
    if (side == m_activeSide) return;
    m_activeSide = side;
    updateActiveMarks();
    updateStatus();
    syncCheckedActions();
}

/// The current tab of the active side gets the "active" path field; every other one the inactive look.
/// The keyboard focus goes along when it is in another file display of this window: otherwise it would make
/// that side active again as soon as it comes back (for example when a dialog such as Connect to Server closes),
/// and commands would act on the side without the colour.
void Window::updateActiveMarks()
{
    for (int side = 0; side < 2; ++side) {
        FolderTab* cur = currentTab(side);
        for (int i = 0; i < m_sides[side]->count(); ++i)
            if (auto* t = qobject_cast<FolderTab*>(m_sides[side]->widget(i)))
                t->setActive(t == cur && side == m_activeSide);
    }
    FilePane* src = source();
    for (QWidget* w = QApplication::focusWidget(); src && w && w->window() == this; w = w->parentWidget())
        if (auto* p = qobject_cast<FilePane*>(w)) {
            if (p != src) src->currentView()->setFocus();
            break;
        }
}

/// Closes tab i of side (a locked tab only shows a message); the last tab of the window closes the window.
void Window::closeTabAt(int side, int i)
{
    auto* t = qobject_cast<FolderTab*>(m_sides[side]->widget(i));
    if (!t) return;
    if (t->isLocked()) {
        showMessage(tr("This tab is locked: unlock it first (right-click the tab)"));
        return;
    }
    if (allTabs().size() == 1) { close(); return; }
    m_sides[side]->removeTab(i);
    t->deleteLater();
    if (m_sides[side]->count() == 0) sideEmptied(side);
    updateActiveMarks();
    updateStatus();   // {tabs} in the title
}

/// A side lost its last tab: the right side's tabs move left if the left one is empty; with no tab left the
/// window closes, else dual layout goes off.
void Window::sideEmptied(int side)
{
    if (side == 0) {   // the right side's tabs move over (also hidden ones): the window keeps one side
        while (m_sides[1]->count() > 0) {
            auto* t = qobject_cast<FolderTab*>(m_sides[1]->widget(0));
            m_sides[1]->removeTab(0);
            m_sides[0]->insertTab(-1, t, t->title());
            const int i = m_sides[0]->indexOf(t);
            m_sides[0]->setTabIcon(i, t->isLocked() ? Icons::get("builtin:lock") : t->icon());
        }
        m_sides[0]->setCurrentIndex(0);
    }
    if (m_sides[0]->count() == 0) {
        QTimer::singleShot(0, this, [this] { close(); });   // deferred: we may be inside a drag of this window
        return;
    }
    if (m_dual) setDual(false);
}

/// Moves tab t to the other side of this window (at index, -1 = the end) and makes that side active. False
/// when it can't: not a tab here, the same side, no dual layout, or the left side's last tab.
bool Window::moveTabToSide(FolderTab* t, int side, int index)
{
    const int from = sideOf(t);
    if (from < 0 || from == side || (side == 1 && !m_dual)) return false;
    if (from == 0 && m_sides[0]->count() == 1) return false;   // the left side keeps a tab
    m_sides[from]->removeTab(m_sides[from]->indexOf(t));
    QObject::disconnect(t, nullptr, this, nullptr);
    adoptTab(t, index, side);
    setActiveSide(side);
    if (m_sides[from]->count() == 0) sideEmptied(from);
    return true;
}
/// The pane file operations take their files from: the current tab of the active side (nullptr without one).
FilePane* Window::source() const { auto* t = currentTab(); return t ? t->source() : nullptr; }

/// Where file operations put them: the other side in dual layout, else the DEST window's source pane; nullptr
/// when there is none.
FilePane* Window::dest() const
{
    if (!currentTab()) return nullptr;
    if (m_dual) {
        FolderTab* other = currentTab(1 - m_activeSide);
        return other ? other->source() : nullptr;
    }
    for (Window* l : std::as_const(s_mru))   // most recently used other window
        if (l != this) return l->source();
    return nullptr;
}

// ------------------------------------------------------------------ tabs, actions, toolbars

/// A new tab at path on side (-1 = the active side), made current. Example: window->newTab("D:/", 1)
void Window::newTab(const QString& path, int side)
{
    adoptTab(new FolderTab(path, m_showHidden), -1, side);
}

/// Puts an existing tab (new, or taken from another window or side) into side (-1 = the active one) at index
/// (-1 = the end), connects it to the window and makes it current there.
void Window::adoptTab(FolderTab* t, int index, int side)
{
    if (side < 0) side = m_activeSide;
    TabArea* area = m_sides[side];
    const int idx = area->insertTab(index, t, t->title());
    auto decorate = [this, t] {
        const int sd = sideOf(t);
        if (sd < 0) return;
        TabArea* a = m_sides[sd];
        const int i = a->indexOf(t);
        a->setTabText(i, t->title());
        a->setTabIcon(i, t->isLocked() ? Icons::get("builtin:lock") : t->icon());
        QString tip = Vfs::shownPath(t->source()->path());
        if (t->isLocked()) tip += QStringLiteral("\n") + tr("Locked: going elsewhere opens a new tab");
        a->setTabToolTip(i, tip);
    };
    connect(t, &FolderTab::titleChanged, this, decorate);
    connect(t, &FolderTab::iconChanged, this, decorate);
    connect(t, &FolderTab::openInNewTab, this, [this, t](const QString& path) {
        const int sd = qMax(0, sideOf(t));
        adoptTab(new FolderTab(path, m_showHidden), m_sides[sd]->indexOf(t) + 1, sd);
    });
    connect(t, &FolderTab::activated, this, [this, t] {
        const int sd = sideOf(t);
        if (sd >= 0) setActiveSide(sd);
    });
    decorate();
    connect(t, &FolderTab::sourceChanged, this, [this, t] {
        if (t == currentTab(0) || t == currentTab(1)) updateStatus();   // either side's status bar
    });
    connect(t, &FolderTab::currentItemChanged, this, [this, t] {
        if (t == currentTab()) updatePreview();
    });
    connect(t, &FolderTab::readAgain, this, [this, t] {
        if (t == currentTab()) updatePreview(true);   // the file shown may have changed
    });
    connect(t, &FolderTab::jobsEnqueued, this, &Window::showJobs);
    connect(t, &FolderTab::commandRequested, this, &Window::runCommand);
    connect(t->pane(), &FilePane::pathChanged, this, [this, t](const QString& path) { followOtherSide(t, path); });
    // fresh entries (not removed when a tab is deleted: at a window's end its members go before its tabs;
    // a later tab at the same address starts here again)
    m_seenPath.insert(t, t->pane()->path());
    m_syncExpect.remove(t);
    area->setCurrentIndex(idx);
    updateActiveMarks();
    updateStatus();
}

// ------------------------------------------------------------------ moving tabs between windows

/// Takes the tab out of this window without deleting it (the caller owns it then); the window closes if that
/// was its last tab. nullptr when t is not a tab of this window.
FolderTab* Window::releaseTab(FolderTab* t)
{
    const int side = sideOf(t);
    if (side < 0) return nullptr;
    m_sides[side]->removeTab(m_sides[side]->indexOf(t));
    QObject::disconnect(t, nullptr, this, nullptr);   // its signals now belong to the new owner
    t->setParent(nullptr);
    if (m_sides[side]->count() == 0) sideEmptied(side);
    updateActiveMarks();
    updateStatus();
    return t;
}

/// Moves tab t into window dest (at index, -1 = the end), which becomes the SOURCE; drag & drop between windows.
bool Window::moveTabTo(FolderTab* t, Window* dest, int index)
{
    if (!t || !dest || dest == this || sideOf(t) < 0) return false;
    releaseTab(t);
    dest->adoptTab(t, index);
    dest->markActive();
    return true;
}

/// Moves tab t into a new window of its own near globalPos (a tab dropped outside every window); nullptr for
/// a window's only tab.
Window* Window::detachTab(FolderTab* t, const QPoint& globalPos)
{
    if (!t || sideOf(t) < 0 || allTabs().size() < 2) return nullptr;   // a lone tab: nothing to detach
    auto* l = new Window;
    releaseTab(t);
    l->adoptTab(t, -1);
    ToolbarBuilder::build(l);
    l->syncCheckedActions();
    QSettings s;
    if (s.contains("window/state")) l->restoreWindowState(s.value("window/state").toByteArray(), s.value("window/barPlacement").toString());
    l->applyToolbarLock();
    ToolbarBuilder::applyVisibility(l);
    l->resize(size());
    l->move(globalPos - QPoint(width() / 4, 20));
    l->show();
    l->markActive();
    return l;
}

/// The tab a tab drag carries (and its window in *owner); nullptr when the data is no tab of an open window.
/// The tab is only identified by its address, so it is used only if it really is a tab of an open window.
static FolderTab* tabFromMime(const QMimeData* m, Window** owner)
{
    if (!m || !m->hasFormat(QLatin1String(WindowTabBar::kMime))) return nullptr;
    const quintptr p = m->data(QLatin1String(WindowTabBar::kMime)).toULongLong();
    for (Window* l : Window::all())
        for (FolderTab* t : l->allTabs())
            if (reinterpret_cast<quintptr>(t) == p) {
                if (owner) *owner = l;
                return t;
            }
    return nullptr;
}

/// The drag data of a tab (its address, read back by tabFromMime).
QMimeData* Window::tabMimeData(FolderTab* t)
{
    auto* m = new QMimeData;
    m->setData(QLatin1String(WindowTabBar::kMime), QByteArray::number(quint64(reinterpret_cast<quintptr>(t))));
    return m;
}

/// Drags tab index of side, with a picture of it; dropped where no window takes it, it becomes a window of its own.
void Window::startTabDrag(int side, int index)
{
    auto* t = qobject_cast<FolderTab*>(m_sides[side]->widget(index));
    if (!t) return;
    auto* drag = new QDrag(this);
    drag->setMimeData(tabMimeData(t));
    WindowTabBar* bar = m_sides[side]->tabBar();
    drag->setPixmap(bar->grab(bar->tabRect(index)));
    const QPointer<Window> self(this);
    const QPointer<FolderTab> tab(t);
    const Qt::DropAction a = drag->exec(Qt::MoveAction);
    // Dropped where no window took it (desktop, other application): it becomes a window of its own.
    if (self && tab && a == Qt::IgnoreAction && !drag->target() && sideOf(tab) >= 0
        && !frameGeometry().contains(QCursor::pos()))
        detachTab(tab, QCursor::pos());
}

/// Accepts a dragged tab (as a move); other drags as usual.
void Window::dragEnterEvent(QDragEnterEvent* e)
{
    Window* from = nullptr;
    if (tabFromMime(e->mimeData(), &from)) { e->setDropAction(Qt::MoveAction); e->accept(); return; }
    QMainWindow::dragEnterEvent(e);
}

/// Accepts a dragged tab anywhere over the window.
void Window::dragMoveEvent(QDragMoveEvent* e)
{
    if (e->mimeData()->hasFormat(QLatin1String(WindowTabBar::kMime))) { e->setDropAction(Qt::MoveAction); e->accept(); return; }
    QMainWindow::dragMoveEvent(e);
}

/// A tab dropped on the window: onto the side under the mouse, at the tab row position or at the end; from
/// another window it moves over, from this one to the other side.
void Window::dropEvent(QDropEvent* e)
{
    Window* from = nullptr;
    FolderTab* t = tabFromMime(e->mimeData(), &from);
    if (!t) { QMainWindow::dropEvent(e); return; }
    e->setDropAction(Qt::MoveAction);
    e->accept();
    // the side under the mouse (in dual layout), else the active side; onto the tab row: at that
    // position, anywhere else: at the end
    const QPoint pos = e->position().toPoint();
    int side = m_activeSide;
    if (m_dual)
        for (int sd = 0; sd < 2; ++sd)
            if (m_sides[sd]->rect().contains(m_sides[sd]->mapFrom(this, pos))) side = sd;
    WindowTabBar* bar = m_sides[side]->tabBar();
    const int at = bar->tabAt(bar->mapFrom(this, pos));
    const int index = at >= 0 && at < m_sides[side]->count() ? at : -1;
    if (from == this) {   // its own window: from one side to the other, or nothing to do
        moveTabToSide(t, side, index);
        return;
    }
    if (from->releaseTab(t)) {
        adoptTab(t, index, side);
        setActiveSide(side);
        markActive();
    }
}

/// Back, forward and the other extra mouse buttons on the window's own surface (bars, tab row) run the
/// "empty" mouse action of the source pane.
void Window::mousePressEvent(QMouseEvent* e)
{
    // back/forward (and the other extra buttons) anywhere on the window's own surface: toolbars, tab row.
    // Not the right button: the folder's menu belongs to the file display; here contextMenuEvent decides.
    const QString b = e->button() == Qt::RightButton ? QString() : FilePane::buttonName(e->button());
    if (!b.isEmpty() && source() && source()->runMouseAction("empty", b)) { e->accept(); return; }
    QMainWindow::mousePressEvent(e);
}

/// A mouse button on a tab: runs the "tab" mouse action configured for button on that tab (Preferences > Mouse).
void Window::onTabMouse(int side, int index, const QString& button)
{
    const DisplayConfig::Action a = DisplayConfig::load().mouseAction("tab", button);
    if (a.command.isEmpty()) return;
    setActiveSide(side);
    m_sides[side]->setCurrentIndex(index);   // tab commands act on the clicked tab
    runCommand(a.command, a.args);
}

/// Closes the current tab of the active side.
void Window::closeCurrentTab()
{
    const int i = tabs()->currentIndex();
    if (i >= 0) closeTabAt(m_activeSide, i);
}

/// Shows hidden files (on) or not in every tab of the window.
void Window::setShowHidden(bool on)
{
    m_showHidden = on;
    for (FolderTab* t : allTabs()) t->setShowHidden(on);
    syncCheckedActions();   // the View menu entry follows, also when Preferences changed it
}

/// Shows text in the active side's status bar for ms milliseconds. Example: window->showMessage(tr("Saved"))
void Window::showMessage(const QString& text, int ms) { statusBarOf()->showMessage(text, ms); }   // the active side's

/// Keeps a toolbar or menu action of this window (deleted when the bars are rebuilt); its key works even when
/// it only lives in a popup menu.
void Window::registerAction(QAction* a)
{
    m_actions << a;
    addAction(a);   // makes shortcuts work even for actions that only live in popup menus
}

/// Gives action a the key sequence, unless an action of this window has that key already (the first one wins).
void Window::claimShortcut(QAction* a, const QString& sequence)
{
    // The same command can appear in several bars; only the first gets the shortcut.
    if (sequence.isEmpty() || m_usedShortcuts.contains(sequence)) return;
    m_usedShortcuts.insert(sequence);
    a->setShortcut(QKeySequence(sequence));
    a->setShortcutContext(Qt::WindowShortcut);
}

/// Builds this window's toolbars again from the configuration, keeping their positions (unless the configuration
/// places them otherwise now: restoreWindowState).
void Window::reloadToolbars()
{
    const QByteArray state = saveState();
    const QString placedBy = m_barPlacement;   // a new area or break in the configuration wins over this state
    for (auto& tb : m_configBars) {
        if (!tb) continue;
        removeToolBar(tb);
        delete tb;
    }
    m_configBars.clear();
    m_driveBars.clear();
    for (QAction* a : std::as_const(m_actions)) { a->setShortcut({}); delete a; }
    m_actions.clear();
    m_usedShortcuts.clear();

    ToolbarBuilder::build(this);
    restoreWindowState(state, placedBy);
    applyToolbarLock();
    ToolbarBuilder::applyVisibility(this);
    syncCheckedActions();
}

// ------------------------------------------------------------------ status bar

struct SpaceInfo { qint64 avail = -1, total = 0; QString root, label, fs; };

/// Looks up the free space of the disk holding path on a worker thread (statfs can block on network mounts),
/// then shows it in side's status bar; an older answer is dropped.
void Window::requestFreeSpace(int side, const QString& path)
{
    Side& sd = m_side[side];
    sd.freePath = path;
    sd.freeAge.start();
    const int gen = ++sd.freeGen;
    Async::run(this,
        [path] {
            if (Remote::isRemote(path)) {   // asks the server (statvfs@openssh.com), if it can tell
                const Remote::Location loc = Remote::Location::parse(path);
                SpaceInfo r;
                r.root = loc.url(QStringLiteral("/"));
                r.label = loc.display();
                r.fs = QStringLiteral("sftp");
                QString err;
                if (auto c = Remote::Connection::shared(loc, &err); c && !loc.path.isEmpty())
                    if (!c->freeSpace(loc.path, &r.avail, &r.total)) r.avail = -1;
                return r;
            }
            QString real = path;   // inside an archive: the disk the archive is on
            while (!real.isEmpty() && !QFileInfo::exists(real)) real = Vfs::parentOf(real);
            const QStorageInfo si(real);   // statfs + mount table lookup: never on the GUI thread
            return SpaceInfo{si.bytesAvailable(), si.bytesTotal(), QDir::toNativeSeparators(si.rootPath()),
                             si.displayName(), QString::fromUtf8(si.fileSystemType())};
        },
        [this, side, gen](SpaceInfo s) {
            Side& sd = m_side[side];
            if (gen != sd.freeGen) return;   // a newer lookup was started meanwhile
            sd.freeAvail = s.avail;
            sd.freeTotal = s.total;
            sd.diskRoot = s.root;
            sd.diskLabel = s.label;
            sd.fileSystem = s.fs;
            sd.sections->setInfo(statusInfo(side));
        });
}

/// Shows or hides the preview pane; shown, it shows the focused item at once.
void Window::setPreviewVisible(bool on)
{
    m_previewDock->setVisible(on);
    if (on) {
        updatePreview();
    }
}

/// The preview pane shows the source pane's focused item (its folder when nothing is focused); hidden: nothing.
/// again: it is read again even when it is the item shown already (its folder was read again).
void Window::updatePreview(bool again)
{
    if (!m_previewDock || m_previewDock->isHidden()) return;
    const FilePane* p = source();
    if (!p) { m_preview->showPath(QString()); return; }
    const QString item = p->currentItemPath();
    m_preview->showPath(item.isEmpty() ? p->path() : item, again);
}

/// Fills side's status bar; its free space is looked up again when the folder changed or after 10 seconds.
void Window::updateSideStatus(int side)
{
    Side& s = m_side[side];
    s.sections->setInfo(statusInfo(side));
    const FolderTab* t = currentTab(side);
    const FilePane* p = t ? t->source() : nullptr;
    if (!p) return;
    // Free space only changes slowly: look it up when the folder changes or the value is getting old.
    if (p->path() != s.freePath || !s.freeAge.isValid() || s.freeAge.elapsed() > 10000)
        requestFreeSpace(side, p->path());
}

/// Updates everything that follows the source pane: preview, status bars, find folder, title, checked
/// buttons, roles.
void Window::updateStatus()
{
    updatePreview();
    FilePane* p = source();
    if (!p) return;
    updateSideStatus(0);
    if (m_dual) updateSideStatus(1);
    syncFindFolder();

    updateWindowTitle();
    syncCheckedActions();
    updateAllRoles();   // the layout (single/dual) of this window decides which other window shows DEST
}

/// Closing the window: unsaved preview text is asked about first, closing the last window while jobs run
/// asks too; the window size and bar positions are saved, and the session when it is the last window open
/// (closing one of several windows leaves it out of the session; Quit saves all of them first, see
/// Layouts::closeAllWindows). Nothing is saved right after Reset Configuration.
void Window::closeEvent(QCloseEvent* e)
{
    // a text being edited in the preview: Save / Discard / Keep Editing (= the window stays)
    if (m_preview && !m_preview->maybeSave()) { e->ignore(); return; }
    // Closing the last window quits the app, which would silently kill running copies (not when Directory Maestro
    // keeps running in the tray: the jobs go on there).
    if (s_all.size() == 1 && JobQueue::instance().hasActiveJobs() && !Tray::keepsRunning()) {
        QMessageBox box(this);
        box.setIcon(QMessageBox::Warning);
        box.setWindowTitle(tr("Jobs are still running"));
        box.setText(tr("File operations are still in progress."));
        box.setInformativeText(tr("Cancel them and quit, or keep the window open until they finish?"));
        auto* cancelQuit = box.addButton(tr("Cancel Jobs and Quit"), QMessageBox::DestructiveRole);
        auto* keep = box.addButton(tr("Keep Waiting"), QMessageBox::RejectRole);
        box.setDefaultButton(keep);
        box.exec();
        if (box.clickedButton() != cancelQuit) { e->ignore(); return; }
        JobQueue::instance().cancelAll();
    }
    if (!qApp->property("maestroNoStateSave").toBool()) {   // not right after Reset Configuration
        QSettings s;
        s.setValue("window/geometry", saveGeometry());
        s.setValue("window/state", saveState());
        s.setValue("window/barPlacement", m_barPlacement);
        if (FilePane* p = source(); p && !p->isRemote()) s.setValue("window/lastFolder", p->path());   // the tray opens it again
        // the last window: its folders, panes and view are back at the next start (while the system ends the
        // user's session, main has saved all windows already)
        const bool last = std::none_of(s_all.cbegin(), s_all.cend(), [this](Window* w) { return w != this && w->isVisible(); });
        if (last && !qApp->property("maestroSessionSaved").toBool() && !qApp->isSavingSession()) Layouts::saveSession();
        FolderTreeWindow::rememberOpen();
    }
    QMainWindow::closeEvent(e);
}
