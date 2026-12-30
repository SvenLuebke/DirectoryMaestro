// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FilePane.h"
#include "FolderCompare.h"
#include "Commands.h"
#include "FindResults.h"
#include <QDateTime>
#include <QElapsedTimer>
#include "FileClipboard.h"
#include "FolderSize.h"
#include "PathEdit.h"
#include "InternalCommands.h"
#include <QSet>
#include <QTimer>
#include "ContextMenu.h"
#include "DragImage.h"
#include <QApplication>
#include <QFocusEvent>
#include <QClipboard>
#include "InlineRename.h"
#include "Archive.h"
#include "PathBar.h"
#include <QMenu>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolBar>
#include <QToolButton>
#include "FileModel.h"
#include "FileView.h"
#include "FileIconView.h"
#include "Thumbnails.h"
#include "Job.h"
#include "JobQueue.h"
#include "MountWatcher.h"
#include "Platform.h"
#include "RemoteModel.h"
#include "Async.h"
#include <QStandardPaths>
#include <QRegularExpression>
#include <QFile>

#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHash>

#include <QHeaderView>
#include <QTreeView>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QStyle>
#include <QStyleOption>
#include <QPainter>
#include "Icons.h"
#include <QLineEdit>
#include <QListView>
#include <QScrollBar>
#include <QShowEvent>
#include <QToolButton>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QMetaMethod>
#include <QUrl>
#include <QVBoxLayout>

using C = DisplayConfig;

/// Remembered filter texts, shared by all file displays (most recent first; FilePane::filterHistory).
static QStringList& recentFilters()
{
    static QStringList h;
    return h;
}

/// The most filters recentFilters keeps.
static constexpr int kFilterHistorySize = 20;


namespace {
/// The filter bar's text field with its drop-down: the recent filters are filled in each time the drop-down
/// opens (beforePopup), so it shows those remembered meanwhile, also in other file displays.
class FilterCombo : public QComboBox
{
public:
    using QComboBox::QComboBox;
    std::function<void()> beforePopup;

    /// Fills the list (beforePopup), then opens it.
    void showPopup() override
    {
        if (beforePopup) beforePopup();
        QComboBox::showPopup();
    }
};

/// Scrolls the list sideways while a column header is dragged near or past the left or right edge, and keeps
/// the place where the column would go up to date. Qt's own scrolling for this starts at 1 pixel per 50 ms,
/// stops soon and leaves that place where it was, so moving a column into the hidden part of a narrow pane
/// crawled; it is switched off (setAutoScroll(false)). Installed on the header's viewport by FilePane.
class HeaderDragScroll : public QObject
{
public:
    /// Watches the header of view; the object belongs to the header.
    explicit HeaderDragScroll(QTreeView* view) : QObject(view->header()), m_view(view)
    {
        QHeaderView* h = view->header();
        h->setAutoScroll(false);
        h->viewport()->installEventFilter(this);
        m_timer.setInterval(16);
        connect(&m_timer, &QTimer::timeout, this, &HeaderDragScroll::step);
    }

protected:
    /// A press on a column (not on the line between two, which resizes) starts watching; moves near an edge
    /// start the scrolling, a move away from it or the release stop it.
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (m_sending) return false;
        QHeaderView* h = m_view->header();
        switch (e->type()) {
        case QEvent::MouseButtonPress: {
            const auto* me = static_cast<QMouseEvent*>(e);
            const int x = me->position().toPoint().x();
            const int logical = h->logicalIndexAt(x);
            const int grip = h->style()->pixelMetric(QStyle::PM_HeaderGripMargin, nullptr, h);
            const int left = h->sectionViewportPosition(logical);
            m_moving = me->button() == Qt::LeftButton && logical >= 0 && h->sectionsMovable()
                       && (h->visualIndex(logical) > 0 || h->isFirstSectionMovable())
                       && x >= left + grip && x <= left + h->sectionSize(logical) - grip;
            break;
        }
        case QEvent::MouseMove:
            if (!m_moving) break;
            m_global = static_cast<QMouseEvent*>(e)->globalPosition().toPoint();
            if (speed() != 0) { if (!m_timer.isActive()) m_timer.start(); }
            else m_timer.stop();
            break;
        case QEvent::MouseButtonRelease:
            m_moving = false;
            m_timer.stop();
            break;
        default:
            break;
        }
        return false;
    }

private:
    /// Pixels to scroll per step: negative to the left, positive to the right, 0 away from the edges.
    /// Grows with how far the mouse is inside the edge zone or past the edge.
    int speed() const
    {
        const QWidget* vp = m_view->header()->viewport();
        const int x = vp->mapFromGlobal(m_global).x();
        const int zone = 24;
        if (x < zone) return -qBound(2, (zone - x) / 2, 60);
        if (x > vp->width() - zone) return qBound(2, (x - (vp->width() - zone)) / 2, 60);
        return 0;
    }

    /// One step: scrolls the list, then tells the header the mouse moved, so the place for the column follows.
    void step()
    {
        if (!m_moving || !(QApplication::mouseButtons() & Qt::LeftButton)) { m_timer.stop(); return; }
        const int px = speed();
        QScrollBar* bar = m_view->horizontalScrollBar();
        const int before = bar->value();
        if (px != 0) bar->setValue(before + px);
        if (px == 0 || bar->value() == before) { m_timer.stop(); return; }
        QWidget* vp = m_view->header()->viewport();
        const QPoint global = m_global;
        QPoint at = vp->mapFromGlobal(global);
        at.setX(qBound(0, at.x(), vp->width() - 1));   // over a column, so the header finds a place
        at.setY(qBound(0, at.y(), vp->height() - 1));
        QMouseEvent move(QEvent::MouseMove, QPointF(at), QPointF(global), Qt::NoButton, Qt::LeftButton,
                         QApplication::keyboardModifiers());
        m_sending = true;
        QApplication::sendEvent(vp, &move);
        m_sending = false;
    }

    QTreeView* m_view;
    QTimer m_timer;
    bool m_moving = false;    ///< a column header is pressed (it may be dragged)
    bool m_sending = false;   ///< the move sent by step() is under way
    QPoint m_global;          ///< where the mouse was last, on the screen
};
}

/// Closes the SFTP connections no file display needs any more (Remote::Connection::dropSharedExcept): every
/// display that exists counts, also those of hidden tabs. Queued, so a display being deleted is gone by then,
/// and many changes at once check once. Another connection being made just then: tried again a second later.
/// Called when a display goes to another folder and when it is deleted (its tab or window closed).
static void dropUnusedConnections()
{
    static bool queued = false;
    if (queued) return;
    queued = true;
    QTimer::singleShot(0, qApp, [] {
        queued = false;
        QSet<QString> used;
        for (QWidget* w : QApplication::allWidgets())
            if (auto* p = qobject_cast<FilePane*>(w); p && p->isServer())
                used.insert(Remote::Location::parse(p->path()).key());
        if (!Remote::Connection::dropSharedExcept(used))
            QTimer::singleShot(1000, qApp, [] { dropUnusedConnections(); });
    });
}

/// A display on a server going away may leave its connection unused (dropUnusedConnections).
FilePane::~FilePane()
{
    if (m_isRemote) dropUnusedConnections();
}

/// Builds the pane: path bar (folder buttons and text field), filter bar, message banner, the detail list and
/// the icon views over one model (local folders: FileModel; servers, archives, find results: RemoteModel), with
/// the display settings of Preferences; then opens path. Example: new FilePane("C:/Users", tab)
FilePane::FilePane(const QString& path, QWidget* parent)
    : QWidget(parent)
{
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // Path: folder buttons with arrows (PathBar); a click on its free space, or Ctrl+L, swaps in the
    // text field. Both have the same height so the list does not jump.
    m_pathStack = new QStackedWidget(this);
    m_pathBar = new PathBar(m_pathStack);
    m_pathEdit = new PathEdit(m_pathStack);
    m_pathEdit->setObjectName("pathEdit");
    m_pathStack->addWidget(m_pathBar);
    m_pathStack->addWidget(m_pathEdit);
    m_pathStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // the arrow inside the field, at its right end: the folders visited lately (also Alt+Down while
    // typing). The folder buttons have it as their last button, the text field as a trailing action.
    connect(m_pathBar, &PathBar::historyRequested, this, &FilePane::showHistoryMenu);
    {
        QAction* history = m_pathEdit->addAction(PathBar::historyIcon(palette()), QLineEdit::TrailingPosition);
        history->setObjectName("pathEditHistory");
        history->setToolTip(tr("Folders visited lately (Alt+Down)"));
        connect(history, &QAction::triggered, this, &FilePane::showHistoryMenu);
    }
    // one coloured frame (setActive) around the path and the bars the window gives (setPathBars);
    // a line in the frame's colour shows where the path and its drop-down end
    auto* pathFrame = new QFrame(this);
    pathFrame->setObjectName("pathFrame");
    pathFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_pathFrame = pathFrame;
    m_pathRow = new QHBoxLayout(pathFrame);
    m_pathRow->setContentsMargins(0, 0, 0, 0);
    m_pathRow->setSpacing(0);
    m_pathSep = new QFrame(pathFrame);
    m_pathSep->setObjectName("pathSeparator");
    m_pathSep->setFixedWidth(2);
    m_pathSep->hide();
    m_pathTools = new QWidget(pathFrame);
    m_pathTools->setObjectName("pathTools");
    auto* toolsLay = new QHBoxLayout(m_pathTools);
    toolsLay->setContentsMargins(2, 0, 2, 0);
    toolsLay->setSpacing(1);
    m_pathTools->hide();
    m_pathStack->setParent(pathFrame);
    m_pathRow->addWidget(m_pathStack, 1);
    m_pathRow->addWidget(m_pathSep);
    m_pathRow->addWidget(m_pathTools);
    lay->addWidget(pathFrame);
    m_bannerBox = new QFrame(this);   // the text and its buttons side by side: the buttons never cover the text
    m_bannerBox->setObjectName("bannerBox");
    m_banner = new QLabel(m_bannerBox);
    m_banner->setObjectName("remoteBanner");
    m_banner->setWordWrap(true);
    m_banner->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connect(this, &FilePane::pathChanged, this, [] { dropUnusedConnections(); });   // left a server, maybe
    connect(this, &FilePane::pathChanged, this, &FilePane::updateCompareColumn);
    connect(FolderCompare::notifier(), &FolderCompare::Notifier::changed, this, &FilePane::updateCompareColumn);
    m_banner->setContextMenuPolicy(Qt::CustomContextMenu);   // Copy: the selection, or the whole message
    connect(m_banner, &QWidget::customContextMenuRequested, this, [this] {
        auto* m = new QMenu(m_banner);
        m->setObjectName("bannerMenu");
        QAction* copy = m->addAction(tr("Copy"));
        copy->setObjectName("bannerCopy");
        const QString text = m_banner->hasSelectedText() ? m_banner->selectedText() : m_banner->text();
        connect(copy, &QAction::triggered, m, [text] { QGuiApplication::clipboard()->setText(text); });
        ContextMenu::exec(m);
    });
    m_bannerBox->hide();
    lay->addWidget(m_bannerBox);
    {   // an error can be closed: an x at its right end (progress messages go away by themselves)
        auto* bl = new QHBoxLayout(m_bannerBox);
        bl->setContentsMargins(0, 0, 2, 0);
        bl->setSpacing(4);
        bl->addWidget(m_banner, 1);
        m_bannerAction = new QToolButton(m_bannerBox);   // what can be done about it (setBannerAction)
        m_bannerAction->setObjectName("bannerAction");
        m_bannerAction->setCursor(Qt::ArrowCursor);
        m_bannerAction->hide();
        bl->addWidget(m_bannerAction, 0, Qt::AlignVCenter);
        connect(m_bannerAction, &QToolButton::clicked, this, [this] {
            const std::function<void()> run = m_bannerRun;   // it may show another message
            m_bannerBox->hide();
            if (run) run();
        });
        auto* close = new QToolButton(m_bannerBox);
        close->setObjectName("bannerClose");
        close->setText(QStringLiteral("\u2715"));
        close->setAutoRaise(true);
        close->setCursor(Qt::ArrowCursor);
        close->setToolTip(tr("Close this message"));
        bl->addWidget(close, 0, Qt::AlignVCenter);
        connect(close, &QToolButton::clicked, m_bannerBox, &QWidget::hide);
    }
    connect(m_pathBar, &PathBar::navigateRequested, this, [this](const QString& p) {
        emit activated();
        navigate(p, true);
        currentView()->setFocus();
    });
    connect(m_pathBar, &PathBar::editRequested, this, [this] { emit activated(); editPath(); });
    connect(m_pathBar, &PathBar::filesDropped, this, &FilePane::dropFiles);   // onto a folder of the path
    auto* editKey = new QShortcut(QKeySequence(tr("Ctrl+L")), this, this, &FilePane::editPath);
    editKey->setContext(Qt::WidgetWithChildrenShortcut);

    m_model = new FileModel(this);
    m_model->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot);
    m_proxy = new FileSortProxy(m_model, this);
    m_remote = new RemoteModel(this);
    m_proxy->setRemoteModel(m_remote);
    connect(m_remote, &RemoteModel::loaded, this, [this](const QString& url) {
        if (!m_isRemote) return;
        if (url != m_path) {   // "sftp://host" became the login folder
            if (m_histPos >= 0 && m_history.value(m_histPos) == m_path) m_history[m_histPos] = url;
            m_path = url;
            m_view->setCurrentDir(url);
            m_iconView->setCurrentDir(url);
            m_proxy->setRootPath(url);
            m_failedPath.clear();
            if (!editingPath()) m_pathEdit->setText(url);
            m_pathBar->setPath(url);
            emit pathChanged(url);
        }
        m_bannerBox->hide();
        scheduleStats();
        if (m_pendingRow >= 0 || m_pendingTop >= 0) pendingLoaded();
        pickPendingPath();
        emit remoteLoaded();
        if (m_remote->changed()) emit readAgain();
    });
    // Preferences > File Displays > Servers: the server folder shown is read again now and then. Not while it is
    // being read, renamed in or dragged from, and not while the pane is not on screen.
    connect(&m_serverTimer, &QTimer::timeout, this, [this] {
        const QWidget* f = QApplication::focusWidget();   // the name editor of a rename
        if (!Remote::isRemote(m_path) || !isVisible() || m_remote->isLoading()
            || QApplication::mouseButtons() != Qt::NoButton || (f && f != currentView() && currentView()->isAncestorOf(f)))
            return;
        m_remote->reload();
    });
    // When a job changed the folder shown, it is read again once the job ends. Remote folders are not watched
    // by the system at all. Local ones are, but Windows tells the list only that a file appeared (often still
    // empty while it is being copied), not that it grew: the last file a job wrote showed 0 KB.
    connect(&JobQueue::instance(), &JobQueue::jobAdded, this, [this](Job* job) {
        const QSet<QString> dirs = job->touchedFolders();
        connect(job, &Job::finished, this, [this, dirs] {
            if (dirs.contains(m_path) || (m_isRemote && isResults())) refresh();   // results: files may be gone
        });
    });
    connect(m_remote, &RemoteModel::failed, this, [this](const QString&, const QString& message) {
        if (!m_isRemote) return;
        showBanner(message, true);
        scheduleStats();
        emit remoteLoaded();
    });

    m_view = new FileView(this);
    m_view->setModel(m_proxy);
    // the two lists of a comparison scroll, and open and close folders, together
    connect(m_view->verticalScrollBar(), &QScrollBar::valueChanged, this, &FilePane::reportCompareScroll);
    connect(FolderCompare::notifier(), &FolderCompare::Notifier::scrolled, this, &FilePane::scrollAlong);
    connect(m_view, &QTreeView::expanded, this, [this](const QModelIndex& i) { reportCompareExpanded(i, true); });
    connect(m_view, &QTreeView::collapsed, this, [this](const QModelIndex& i) { reportCompareExpanded(i, false); });
    connect(FolderCompare::notifier(), &FolderCompare::Notifier::expanded, this, &FilePane::expandAlong);
    m_view->setRootIsDecorated(false);
    m_view->setItemsExpandable(false);
    m_view->setExpandsOnDoubleClick(false);   // double-click runs the configured action instead
    m_view->setUniformRowHeights(true);
    m_view->setAllColumnsShowFocus(true);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setSortingEnabled(true);
    // a second click on a column title soon after the first comes as a double-click, on which Qt does
    // not sort: it sorts too, so no click is lost (a double-click on a column's edge still fits its width)
    connect(m_view->header(), &QHeaderView::sectionDoubleClicked, this, [this](int section) { sortBy(C::columnId(section)); });
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->setDragEnabled(true);
    m_view->setAcceptDrops(true);
    m_view->setDragDropMode(QAbstractItemView::DragDrop);
    m_view->setDropIndicatorShown(false);   // FileView highlights the target folder itself
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);   // only startRename() opens the name editor
    m_view->setItemDelegate(new RenameDelegate(m_view));
    // The other view modes (list, small icons, thumbnails): same model, same selection.
    m_iconView = new FileIconView(this);
    m_iconView->setModel(m_proxy);
    m_iconView->setSelectionModel(m_view->selectionModel());
    m_view->setItemTests([this](const QModelIndex& i) { return pathOf(i); }, [this](const QModelIndex& i) { return isDirIndex(i); });
    m_iconView->setItemInfo([this](const QModelIndex& i) {
        const QString path = pathOf(i);
        if (m_isRemote || isDirIndex(i)) return qMakePair(path, QString());
        const QFileInfo fi = m_model->fileInfo(m_proxy->mapToSource(i.siblingAtColumn(0)));   // cached, no disk access
        return qMakePair(path, QString::number(fi.lastModified().toMSecsSinceEpoch()) + ':' + QString::number(fi.size()));
    }, [this](const QModelIndex& i) { return isDirIndex(i); });
    m_viewStack = new QStackedWidget(this);
    m_viewStack->addWidget(m_view);
    m_viewStack->addWidget(m_iconView);
    lay->addWidget(m_viewStack, 1);
    connect(m_iconView, &FileIconView::thumbnailSizeRequested, this, &FilePane::setThumbnailSize);
    m_fontSave = new QTimer(this);
    m_fontSave->setSingleShot(true);
    m_fontSave->setInterval(500);
    connect(m_fontSave, &QTimer::timeout, this, [this] {
        DisplayConfig c = DisplayConfig::load();
        if (c.fontSize != m_fontSize) { c.fontSize = m_fontSize; DisplayConfig::save(c); }
        m_defaults.fontSize = m_fontSize;   // saved from here: nothing to give this pane again (applyDefaults)
    });
    auto fontStep = [this](int steps) {
        int now = m_fontSize;
        if (now <= 0) {   // the normal font: in points, or (a font set in pixels) converted
            const QFont f = font();
            now = f.pointSize() > 0 ? f.pointSize() : f.pixelSize() > 0 ? qRound(f.pixelSize() * 72.0 / logicalDpiY()) : 9;
        }
        setFontSize(qBound(6, now + steps, 48));
        m_fontSave->start();
    };
    connect(m_view, &FileView::fontSizeStep, this, fontStep);
    connect(m_iconView, &FileIconView::fontSizeStep, this, fontStep);

    // Filter bar at the bottom of the pane (just above the window's status bar), hidden until used.
    // Matching files/folders | filtered-out files/folders (grey) | funnel | text with history | x | Show everything
    m_filterBar = new QWidget(this);
    m_filterBar->setObjectName("filterBar");
    auto* fl = new QHBoxLayout(m_filterBar);
    fl->setContentsMargins(4, 2, 4, 2);
    fl->setSpacing(4);
    auto icon = [this](QStyle::StandardPixmap sp, bool grey) {
        auto* l = new QLabel(m_filterBar);
        l->setPixmap(style()->standardIcon(sp).pixmap(16, 16, grey ? QIcon::Disabled : QIcon::Normal));
        return l;
    };
    m_fbFiles = new QLabel(m_filterBar);
    m_fbDirs = new QLabel(m_filterBar);
    m_fbHiddenFiles = new QLabel(m_filterBar);
    m_fbHiddenDirs = new QLabel(m_filterBar);
    m_fbFiles->setObjectName("filterFiles");
    m_fbDirs->setObjectName("filterDirs");
    m_fbHiddenFiles->setObjectName("filterHiddenFiles");
    m_fbHiddenDirs->setObjectName("filterHiddenDirs");
    for (QLabel* l : {m_fbHiddenFiles, m_fbHiddenDirs}) l->setEnabled(false);   // greyed
    fl->addWidget(icon(QStyle::SP_FileIcon, false));
    fl->addWidget(m_fbFiles);
    fl->addWidget(icon(QStyle::SP_DirIcon, false));
    fl->addWidget(m_fbDirs);
    fl->addSpacing(8);
    fl->addWidget(icon(QStyle::SP_FileIcon, true));
    fl->addWidget(m_fbHiddenFiles);
    fl->addWidget(icon(QStyle::SP_DirIcon, true));
    fl->addWidget(m_fbHiddenDirs);
    fl->addSpacing(8);
    auto* funnel = new QLabel(m_filterBar);
    funnel->setPixmap(Icons::get("builtin:filter").pixmap(16, 16));
    fl->addWidget(funnel);
    auto* filterCombo = new FilterCombo(m_filterBar);
    filterCombo->beforePopup = [this] { fillFilterHistory(); };
    m_filterCombo = filterCombo;
    m_filterCombo->setObjectName("filterCombo");
    m_filterCombo->setEditable(true);
    m_filterCombo->setInsertPolicy(QComboBox::NoInsert);   // history is managed by us
    m_filterCombo->setMinimumWidth(160);
    m_filterCombo->setToolTip(tr("Part of a name, or a pattern like *.txt. Esc closes the filter."));
    m_filterEdit = m_filterCombo->lineEdit();
    m_filterEdit->setObjectName("filterEdit");
    fl->addWidget(m_filterCombo);
    auto* closeBtn = new QToolButton(m_filterBar);
    closeBtn->setObjectName("filterClose");
    closeBtn->setText(QStringLiteral("\u2715"));
    closeBtn->setAutoRaise(true);
    closeBtn->setToolTip(tr("Clear and close the filter (Esc)"));
    fl->addWidget(closeBtn);
    m_filterPin = new QToolButton(m_filterBar);
    m_filterPin->setObjectName("filterPin");
    m_filterPin->setIcon(Icons::get("builtin:pin"));
    m_filterPin->setCheckable(true);
    m_filterPin->setAutoRaise(true);
    m_filterPin->setToolTip(tr("Keep the filter: it stays when a folder or file is opened, until you close it"));
    fl->addWidget(m_filterPin);
    m_showAll = new QCheckBox(tr("Show everything"), m_filterBar);
    m_showAll->setObjectName("filterShowAll");
    m_showAll->setToolTip(tr("Show all files for now, without losing the filter text"));
    fl->addWidget(m_showAll);
    fl->addStretch(1);
    lay->addWidget(m_filterBar);
    m_filterBar->hide();
    connect(m_filterEdit, &QLineEdit::textChanged, this, &FilePane::setFilterText);
    connect(m_filterCombo, &QComboBox::activated, this, [this] { setFilterText(m_filterCombo->currentText()); });
    connect(closeBtn, &QToolButton::clicked, this, &FilePane::closeFilterBar);
    connect(m_showAll, &QCheckBox::toggled, this, [this] { setFilterText(m_filterEdit->text()); });
    connect(&m_statsTimer, &QTimer::timeout, this, &FilePane::updateFilterCounts);
    // Keys arrive at the combo box (the line edit's focus proxy), which hands them to the line edit
    // directly, past any event filter on it: watch both.
    m_filterEdit->installEventFilter(this);
    m_filterCombo->installEventFilter(this);

    QHeaderView* h = m_view->header();
    h->setStretchLastSection(false);          // every column keeps its width (moving one does not resize the others)
    h->setSectionResizeMode(QHeaderView::Interactive);
    h->setSectionsMovable(true);              // drag column headers to reorder
    new HeaderDragScroll(m_view);             // the list scrolls along when a column is dragged to an edge
    h->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(h, &QHeaderView::customContextMenuRequested, this, &FilePane::showHeaderMenu);

    m_statsTimer.setSingleShot(true);
    m_statsTimer.setInterval(60);
    connect(&m_statsTimer, &QTimer::timeout, this, &FilePane::statsChanged);

    connect(m_model, &QFileSystemModel::directoryLoaded, this, [this](const QString& p) {
        if (p == m_path && (m_pendingRow >= 0 || m_pendingTop >= 0)) QTimer::singleShot(0, this, [this] { pendingLoaded(); });
        pickPendingPath();
        if (p == m_path || m_recursive) scheduleStats();
        // recursive view + filter: a folder that was kept until it was read is decided now
        if (m_recursive && !m_proxy->filterText().isEmpty()) m_refilterTimer.start();
    });
    m_expandTimer.setInterval(0);   // between slices the event loop runs: painting, keys, mouse
    connect(&m_expandTimer, &QTimer::timeout, this, &FilePane::processExpandQueue);
    m_refilterTimer.setSingleShot(true);
    m_refilterTimer.setInterval(80);
    connect(&m_refilterTimer, &QTimer::timeout, this, [this] {
        m_proxy->refilter();
        const QModelIndex root = m_view->rootIndex();
        const int n = m_proxy->rowCount(root);
        if (n > 0) expandChildren(root, 0, n - 1, 1);
        scheduleStats();
    });
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex& parent, int first, int last) {
        scheduleStats();
        if (!m_recursive) return;
        const int lvl = levelOf(parent);
        // Only folders the recursive view itself opened (or the root) grow automatically;
        // a folder the user collapsed stays collapsed.
        if (lvl >= 0 && (lvl == 0 || m_view->isExpanded(parent))) expandChildren(parent, first, last, lvl + 1);
    });
    connect(m_proxy, &QAbstractItemModel::rowsRemoved,  this, [this] { scheduleStats(); });
    connect(m_proxy, &QAbstractItemModel::dataChanged,  this, [this] { scheduleStats(); });   // sizes change while copying
    connect(m_view, &QTreeView::expanded,  this, [this](const QModelIndex& i) {
        if (m_proxy->canFetchMore(i)) m_proxy->fetchMore(i);   // opened by hand: load it now
        scheduleStats();
    });
    connect(m_view, &QTreeView::collapsed, this, [this] { scheduleStats(); });
    connect(m_view->selectionModel(), &QItemSelectionModel::currentChanged, this, &FilePane::currentItemChanged);
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this] { scheduleStats(false); });
    connect(m_view, &FileView::filesDropped, this, &FilePane::dropFiles);
    connect(m_view, &QTreeView::activated, this, &FilePane::onItemActivated);   // double-click (Enter: eventFilter)
    connect(m_view, &FileView::emptyDoubleClicked, this, [this] { runMouseAction("empty", "double"); });
    connect(m_pathEdit, &QLineEdit::returnPressed, this, [this] {
        const QString typed = m_pathEdit->text();
        if (!navigate(typed, true)) {   // the typed path stays, to be corrected
            if (!m_banner->isVisible() || !m_banner->property("error").toBool())
                showBanner(tr("%1 was not found").arg(typed.trimmed()), true);
            keepFailedPath(typed);
            return;
        }
        showPathButtons();
        if (m_failedPath.isEmpty()) currentView()->setFocus();
    });

    m_slowTimer.setSingleShot(true);
    connect(&m_slowTimer, &QTimer::timeout, this, [this] {
        if (!m_slowIdx.isValid() || isRenaming()) return;
        const DisplayConfig dc = DisplayConfig::load();
        if (!dc.renameInPlace || !dc.renameOnClick) return;
        QAbstractItemView* v = currentView();
        if (v->currentIndex().siblingAtColumn(0) != QModelIndex(m_slowIdx) || selectedRowIndexes().size() != 1) return;
        if (QApplication::mouseButtons() != Qt::NoButton) return;
        startRename();
    });
    connect(this, &FilePane::pathChanged, &m_slowTimer, &QTimer::stop);
    connect(this, &FilePane::pathChanged, this, [](const QString& p) { RecentFolders::add(p); });   // Recent command
    m_view->installEventFilter(this);
    m_view->viewport()->installEventFilter(this);
    m_iconView->installEventFilter(this);
    m_iconView->viewport()->installEventFilter(this);
    connect(m_iconView, &QListView::activated, this, &FilePane::onItemActivated);
    connect(m_iconView, &FileIconView::emptyDoubleClicked, this, [this] { runMouseAction("empty", "double"); });
    connect(m_iconView, &FileIconView::filesDropped, m_view, &FileView::filesDropped);   // same handling
    for (QAbstractItemView* v : {static_cast<QAbstractItemView*>(m_view), static_cast<QAbstractItemView*>(m_iconView)}) {
        auto* d = static_cast<RenameDelegate*>(v->itemDelegate());
        d->isDir = [this](const QModelIndex& i) { return isDirIndex(i); };
        d->isCut = [this](const QModelIndex& i) { return FileClipboard::isCut(pathOf(i)); };
        connect(FileClipboard::Notifier::instance(), &FileClipboard::Notifier::cutChanged, v->viewport(),
                qOverload<>(&QWidget::update));
        d->onRename = [this](const QModelIndex& i, const QString& name) {
            const QString path = pathOf(i);
            if (path.isEmpty()) return;
            // after the editor is gone: the rename may reload the folder under it
            QTimer::singleShot(0, this, [this, path, name] {
                emit commandRequested(QString(Cmd::FileRename), {{"path", path}, {"name", name}});
            });
        };
    }
    m_pathEdit->installEventFilter(this);

    setActive(false);
    m_defaults = DisplayConfig::load();
    applyDisplay(m_defaults, /*applyRecursiveDefault=*/true);
    navigate(path, true);
}

static FilePane::PathColors g_pathColors;
static constexpr int kPathRadius = 4;   // the path frame's corners, px

/// Sets the path field colours of all panes (Preferences > Appearance; "" = system colours).
void FilePane::setPathColors(const PathColors& c) { g_pathColors = c; }
/// The path field colours set by setPathColors ("" = system colours).
FilePane::PathColors FilePane::pathColors() { return g_pathColors; }

/// the colours in use ("" resolved): border and background, active or not
QColor FilePane::pathColor(bool active, bool background)
{
    const QString& own = active ? (background ? g_pathColors.activeBack : g_pathColors.activeBorder)
                                : (background ? g_pathColors.inactiveBack : g_pathColors.inactiveBorder);
    if (QColor::isValidColorName(own)) return QColor::fromString(own);
    const QPalette pal = QApplication::palette();
    if (!background) return pal.color(active ? QPalette::Highlight : QPalette::Mid);
    if (!active) return pal.color(QPalette::Base);
    // the active side: the field's background tinted with the highlight colour
    const QColor b = pal.color(QPalette::Base), h = pal.color(QPalette::Highlight);
    const qreal t = 0.18;
    return QColor::fromRgbF(b.redF() + (h.redF() - b.redF()) * t, b.greenF() + (h.greenF() - b.greenF()) * t,
                            b.blueF() + (h.blueF() - b.blueF()) * t);
}

/// Marks the pane as the window's SOURCE pane (on) or not: the path field gets the active or inactive colours.
void FilePane::setActive(bool on)
{
    m_active = on;
    const QString border = pathColor(on, false).name(QColor::HexArgb);
    const QString back = pathColor(on, true).name(QColor::HexArgb);
    // one frame around the breadcrumbs (or the text field that replaces them while typing) and the buttons
    // beside them; the line between them in the frame's colour
    m_pathFrame->setStyleSheet(QStringLiteral("QFrame#pathFrame{border:2px solid %1;border-radius:%3px;background:%2;}"
                                              "QFrame#pathSeparator{background:%1;border:none;margin:3px 0px;}")
                                   .arg(border, back).arg(kPathRadius));
    m_pathEdit->setStyleSheet(QStringLiteral("QLineEdit{border:none;background:transparent;padding:2px;}"));
    m_pathBar->setStyleSheet(QStringLiteral("QFrame#pathBar{border:none;background:transparent;}QToolButton{padding:0px 2px;}"));
    m_pathBar->setFixedHeight(m_pathEdit->sizeHint().height());
}

/// Whether a remote folder (server, archive, find results) is being read right now.
bool FilePane::isLoading() const { return m_isRemote && m_remote->isLoading(); }
/// why the remote folder could not be read ("" if it could)
QString FilePane::remoteError() const { return m_isRemote ? m_remote->error() : QString(); }

/// Shows text in the bar above the list: an error (red, with a close button) or a note (e.g. "Connecting to ...").
/// The buttons sit beside the text (m_bannerBox), never on it.
/// A banner action that belongs to another message is hidden.
void FilePane::showBanner(const QString& text, bool error)
{
    if (m_bannerAction && text != m_bannerActionFor) { m_bannerAction->hide(); m_bannerRun = nullptr; }
    m_banner->setText(text);
    m_banner->setProperty("error", error);
    m_bannerBox->setStyleSheet(error ? QStringLiteral("QFrame#bannerBox{background:#fde2e1;}QLabel{color:#8a1f11;padding:4px 6px;}")
                                     : QStringLiteral("QFrame#bannerBox{background:palette(alternate-base);}QLabel{padding:4px 6px;}"));
    if (auto* close = m_bannerBox->findChild<QToolButton*>("bannerClose")) close->setVisible(error);
    m_bannerBox->show();
}

/// Says above the list that the connection to server (a display name such as "user@host") was closed, with
/// Reconnect (refresh). The list stays as it was. Used by the Disconnect action (CmdRun::NavDisconnect).
void FilePane::showDisconnected(const QString& server)
{
    showBanner(tr("Disconnected from %1.").arg(server), false);
    setBannerAction(tr("Reconnect"), [this] { refresh(); });
}

/// shows the path as text, selected, ready to type over (Ctrl+L, click on free space)
void FilePane::editPath()
{
    m_pathEdit->setText(m_failedPath.isEmpty() ? Vfs::shownPath(m_path) : m_failedPath);
    m_pathStack->setCurrentWidget(m_pathEdit);
    m_pathEdit->setFocus();
    m_pathEdit->selectAll();
}

/// Adds a button with label to the message shown now (e.g. "Open as Drive"); run is called when it is clicked.
void FilePane::setBannerAction(const QString& label, std::function<void()> run)
{
    m_bannerActionFor = m_banner->text();
    m_bannerRun = std::move(run);
    m_bannerAction->setText(label);
    m_bannerAction->show();
}

/// the path field keeps a path that did not open
void FilePane::keepFailedPath(const QString& typed)
{
    m_failedPath = typed;
    m_pathEdit->setText(typed);
    m_pathStack->setCurrentWidget(m_pathEdit);
}

/// Shows the folder buttons again instead of the text field; a path that did not open stays in the field.
void FilePane::showPathButtons()
{
    if (!m_failedPath.isEmpty()) {   // the path that did not open stays in the field
        m_pathEdit->setText(m_failedPath);
        m_pathStack->setCurrentWidget(m_pathEdit);
        return;
    }
    m_pathEdit->setText(Vfs::shownPath(m_path));
    m_pathStack->setCurrentWidget(m_pathBar);
}

/// Whether the path is shown as a text field (being typed) rather than as folder buttons.
bool FilePane::editingPath() const { return m_pathStack->currentWidget() == m_pathEdit; }

/// The folders visited lately (RecentFolders), newest first, the shown one checked; a click goes there.
/// The arrow at the end of the path field and Alt+Down open it.
QMenu* FilePane::historyMenu(QWidget* parent)
{
    auto* m = new QMenu(parent);
    m->setObjectName("pathHistoryMenu");
    const QStringList all = RecentFolders::all();
    if (all.isEmpty()) m->addAction(tr("(no folders yet)"))->setEnabled(false);
    QPointer<FilePane> self(this);
    for (const QString& f : all) {
        QAction* a = m->addAction(Icons::get(Remote::isRemote(f) ? "folder-remote" : "folder"), Vfs::shownPath(f));
        a->setData(f);
        if (f == m_path) {   // where this pane is now
            QFont bold = a->font();
            bold.setBold(true);
            a->setFont(bold);
        }
        connect(a, &QAction::triggered, this, [self, f] {
            if (!self) return;
            emit self->activated();
            if (self->editingPath()) self->showPathButtons();
            self->navigate(f, true);
            self->currentView()->setFocus();
        });
    }
    if (!all.isEmpty()) {
        m->addSeparator();
        QAction* clear = m->addAction(tr("Clear History"));
        clear->setObjectName("clearPathHistory");
        connect(clear, &QAction::triggered, this, [] { RecentFolders::clear(); });
    }
    return m;
}

/// Opens historyMenu() below the path field, at its right edge (the arrow, Alt+Down).
void FilePane::showHistoryMenu()
{
    QMenu* m = historyMenu(this);
    m->setAttribute(Qt::WA_DeleteOnClose);
    // below the path field, its right edge at the field's (where the arrow is)
    const QPoint below = m_pathStack->mapToGlobal(QPoint(m_pathStack->width(), m_pathStack->height()));
    m->popup(QPoint(below.x() - m->sizeHint().width(), below.y()));
}

/// Shows hidden files and folders (on) or not, in the list and the path bar's folder menus.
void FilePane::setShowHidden(bool on)
{
    m_showHidden = on;
    QDir::Filters f = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (on) f |= QDir::Hidden;
    m_model->setFilter(f);
    m_remote->setShowHidden(on);
    m_pathBar->setShowHidden(on);
    scheduleStats();
}

// ------------------------------------------------------------------ display format

/// The path of the item in row idx (a proxy index; local path, URL or the find result's path).
QString FilePane::pathOf(const QModelIndex& idx) const { return pathOfSource(m_proxy->mapToSource(idx.siblingAtColumn(0))); }

/// Whether the item in row idx (a proxy index) is a folder.
bool FilePane::isDirIndex(const QModelIndex& idx) const { return isDirSource(m_proxy->mapToSource(idx.siblingAtColumn(0))); }

/// The path of the item at src, an index of the model shown (the local one or the remote one): a local path,
/// an `sftp://` URL, a path inside an archive or a find result's path; "" for an invalid index.
QString FilePane::pathOfSource(const QModelIndex& src) const
{
    if (!src.isValid()) return {};
    return src.model() == m_remote ? m_remote->pathAt(src.row()) : m_model->filePath(src);
}

/// Whether the item at src (an index of either model) is a folder.
bool FilePane::isDirSource(const QModelIndex& src) const
{
    if (!src.isValid()) return false;
    return src.model() == m_remote ? m_remote->entry(src.row()).isDir : m_model->isDir(src);
}

/// The bytes of the item at src (an index of either model): a file's size; a folder's calculated size
/// ("Get Folder Size"), 0 while there is none.
qint64 FilePane::sizeOfSource(const QModelIndex& src) const
{
    if (!src.isValid()) return 0;
    if (isDirSource(src)) return qMax<qint64>(0, folderSizeOf(pathOfSource(src)));
    return src.model() == m_remote ? m_remote->entry(src.row()).size : m_model->size(src);
}

/// Whether the focused item is a folder (false when nothing is focused).
bool FilePane::currentIsDir() const
{
    const QModelIndex i = m_view->currentIndex();
    return i.isValid() && isDirIndex(i);
}

/// Whether the pane shows a folder inside an archive (read-only).
bool FilePane::isArchive() const { return m_isRemote && !Remote::isRemote(m_path) && !FindResults::isResults(m_path); }
/// Whether the pane shows find results (`find:<n>`): local files from many folders.
bool FilePane::isResults() const { return m_isRemote && FindResults::isResults(m_path); }

/// a folder (local, or a row of the remote folder shown)
bool FilePane::isFolder(const QString& path) const
{
    if (QFileInfo(path).isDir()) return true;
    if (!Remote::isRemote(path) && !(isArchive() && (path == m_path || Vfs::parentOf(path) == m_path))) return false;
    if (path == m_path) return true;
    return Vfs::parentOf(path) == m_path && isDirSource(sourceIndexOfPath(path));
}

/// Shows the columns of cols in that order with their widths; the others are hidden (the Name column always
/// shows). Used by applyDisplay and when switching between local and remote folders.
void FilePane::applyColumns(const QList<C::ColumnSpec>& cols)
{
    QHeaderView* h = m_view->header();
    for (int i = 0; i < h->count(); ++i) h->setSectionHidden(i, true);
    int visual = 0;
    for (const C::ColumnSpec& s : cols) {
        const int logical = C::columnIndex(s.id);
        if (logical < 0) continue;
        h->setSectionHidden(logical, false);
        h->moveSection(h->visualIndex(logical), visual++);
        h->resizeSection(logical, s.width > 0 ? s.width : C::defaultWidth(logical));
    }
    m_compareShown = false;   // shown again if a comparison still wants it
    updateCompareColumn();
}

/// The Compare columns (the box of what Synchronize does as the first column, the state after the name) while
/// the folder is part of a comparison on show, and the items it lists (filtered by
/// FileSortProxy through FolderCompare::passes) (FolderCompare::covers): shown right
/// after the name when it is not one of the configured columns, and hidden again afterwards. Such a column is
/// left out of headerColumns, so it is never saved. A comparison of subfolders turns on the recursive view the
/// same way (not saved either, see display). Also repaints the column (and sorts again by it) when the
/// comparison changed. Called when the folder or a comparison changes, and after applyColumns.
void FilePane::updateCompareColumn()
{
    QHeaderView* h = m_view->header();
    if (h->count() <= C::CompareAction) return;
    bool deep = false;
    const bool want = !isResults() && FolderCompare::covers(m_path, &deep);
    // a comparison of subfolders shows them as a tree (the recursive view), to the differences inside; back to
    // the view before when it ends or the folder is no longer part of it. Only on these changes: turned off
    // during the comparison, it stays off.
    if (const bool tree = want && deep; tree != m_compareTree) {
        if (tree) m_recursiveBefore = m_recursive;
        m_compareTree = tree;
        setRecursive(tree || m_recursiveBefore);
    }
    if (want && !m_compareShown && (h->isSectionHidden(C::Compare) || h->isSectionHidden(C::CompareAction))) {
        for (int col : {C::CompareAction, C::Compare}) {
            h->setSectionHidden(col, false);
            h->resizeSection(col, C::defaultWidth(col));
        }
        h->moveSection(h->visualIndex(C::CompareAction), 0);   // the box first, before the name
        h->moveSection(h->visualIndex(C::Compare), h->visualIndex(C::Name) + 1);   // the state after it
        m_compareShown = true;
    } else if (!want && m_compareShown) {
        h->setSectionHidden(C::Compare, true);
        h->setSectionHidden(C::CompareAction, true);
        m_compareShown = false;
    }
    if (want || m_compareFiltered) m_proxy->refilter();   // which items it lists (the panel's Show buttons)
    m_compareFiltered = want;
    if (h->sortIndicatorSection() == C::Compare) m_proxy->invalidate();
    m_view->viewport()->update();
}

/// The list was scrolled: while it is part of a comparison, its rows on show (path and position, from the top)
/// go to the other list (FolderCompare::reportScroll, scrollAlong), which scrolls to the same items.
void FilePane::reportCompareScroll()
{
    if (!m_compareShown || m_following || currentView() != m_view) return;
    QStringList paths;
    QList<int> tops;
    const int height = m_view->viewport()->height();
    for (QModelIndex i = m_view->QTreeView::indexAt(QPoint(0, 0)); i.isValid(); i = m_view->indexBelow(i)) {
        const int top = m_view->visualRect(i).top();
        if (top >= height) break;
        paths << pathOf(i);
        tops << top;
    }
    if (!paths.isEmpty()) FolderCompare::reportScroll(this, paths, tops);
}

/// The other list of a comparison scrolled (reportCompareScroll): scrolls so that the first of its rows that
/// this list shows too (the same name on this side, FolderCompare::counterpart) is at the same height.
void FilePane::scrollAlong(const QObject* source, const QStringList& paths, const QList<int>& tops)
{
    if (source == this || !m_compareShown || currentView() != m_view) return;
    for (int k = 0; k < paths.size(); ++k) {
        const QString other = FolderCompare::counterpart(paths.at(k));
        if (other.isEmpty()) continue;
        const QModelIndex i = indexOfPath(other);
        const QRect r = i.isValid() ? m_view->visualRect(i) : QRect();
        if (r.isEmpty()) continue;   // not listed here, or in a closed folder
        QScrollBar* bar = m_view->verticalScrollBar();
        const int shift = r.top() - tops.at(k);
        m_following = true;
        bar->setValue(bar->value() + (m_view->verticalScrollMode() == QAbstractItemView::ScrollPerPixel
                                          ? shift : shift / qMax(1, r.height())));
        m_following = false;
        return;
    }
}

/// A folder was opened or closed in the tree: while the list is part of a comparison, the other list does the
/// same (FolderCompare::reportExpanded, expandAlong).
void FilePane::reportCompareExpanded(const QModelIndex& folder, bool open)
{
    if (m_compareShown && !m_following) FolderCompare::reportExpanded(this, pathOf(folder), open);
}

/// The other list of a comparison opened or closed `folder` (reportCompareExpanded): the same folder on this
/// side (FolderCompare::counterpart) is opened or closed too, if this list shows it.
void FilePane::expandAlong(const QObject* source, const QString& folder, bool open)
{
    if (source == this || !m_compareShown) return;
    const QString other = FolderCompare::counterpart(folder);
    const QModelIndex i = other.isEmpty() ? QModelIndex() : indexOfPath(other);
    if (!i.isValid() || m_view->isExpanded(i) == open) return;
    m_following = true;
    m_view->setExpanded(i, open);
    m_following = false;
}

/// The columns the header shows now, in their order and with their widths.
QList<DisplayConfig::ColumnSpec> FilePane::headerColumns() const
{
    QList<C::ColumnSpec> cols;
    const QHeaderView* h = m_view->header();
    for (int v = 0; v < h->count(); ++v) {
        const int logical = h->logicalIndex(v);
        if ((logical == C::Compare || logical == C::CompareAction) && m_compareShown) continue;   // for a comparison only
        if (!h->isSectionHidden(logical)) cols << C::ColumnSpec{C::columnId(logical), h->sectionSize(logical)};
    }
    return cols;
}

/// The columns of find results to keep: none (= the folder columns with Location, resultsColumnsOf) while
/// shown is just that, else shown.
static QList<DisplayConfig::ColumnSpec> resultColumnsToKeep(const QList<DisplayConfig::ColumnSpec>& folder,
                                                           const QList<DisplayConfig::ColumnSpec>& shown)
{
    return shown == DisplayConfig::resultsColumnsOf(folder, {}) ? QList<DisplayConfig::ColumnSpec>{} : shown;
}

/// Puts the columns for what the pane shows into the header: find results have their own (with Location,
/// DisplayConfig::resultsColumns), folders theirs. Only when the pane changes between the two: the columns as
/// arranged stay for the next folder, and for the next search in a results tab. Called after navigating.
void FilePane::showColumnSet()
{
    const bool results = isResults();
    if (results == m_resultColumnsShown) return;
    const QList<C::ColumnSpec> shown = headerColumns();
    if (results) m_folderColumns = shown;
    else m_resultColumns = resultColumnsToKeep(m_folderColumns, shown);
    m_resultColumnsShown = results;
    applyColumns(results ? C::resultsColumnsOf(m_folderColumns, m_resultColumns) : m_folderColumns);
}

/// Changed saved settings (Preferences, "Save Columns and Sorting as Default", a settings set) for a pane
/// that is already shown. What the pane can change for itself (columns, sorting, folders first, thumbnail
/// size, font size) keeps the pane's own value unless that saved setting itself changed: saving the columns
/// of one pane does not reset the zoom of the other. Everything else is applied as given (applyDisplay).
/// Used by Window::applyDisplayToAll.
void FilePane::applyDefaults(const DisplayConfig& cfg)
{
    DisplayConfig c = cfg;
    const DisplayConfig own = display();
    const DisplayConfig& was = m_defaults;
    if (c.columns == was.columns) c.columns = own.columns;
    if (c.resultsColumns == was.resultsColumns) c.resultsColumns = own.resultsColumns;
    if (c.sortColumn == was.sortColumn && c.sortDescending == was.sortDescending) {
        c.sortColumn = own.sortColumn;
        c.sortDescending = own.sortDescending;
    }
    if (c.foldersFirst == was.foldersFirst) c.foldersFirst = own.foldersFirst;
    if (c.thumbnailSize == was.thumbnailSize) c.thumbnailSize = own.thumbnailSize;
    if (c.fontSize == was.fontSize) c.fontSize = own.fontSize;
    m_defaults = cfg;
    applyDisplay(c);
}

/// Display format. applyDisplay() sets columns, sorting, double-click actions and the
/// recursive depth; with applyRecursiveDefault it also switches the recursive view on/off.
void FilePane::applyDisplay(const DisplayConfig& cfg, bool applyRecursiveDefault)
{
    m_folderColumns = cfg.columns;
    m_resultColumns = cfg.resultsColumns;
    applyColumns(m_resultColumnsShown ? C::resultsColumnsOf(m_folderColumns, m_resultColumns) : m_folderColumns);
    setFoldersFirst(cfg.foldersFirst);
    m_view->sortByColumn(qMax(0, C::columnIndex(cfg.sortColumn)),
                         cfg.sortDescending ? Qt::DescendingOrder : Qt::AscendingOrder);
    m_mouse = cfg.mouse;
    m_fileTypes = cfg.fileTypes;
    m_view->setSelectByName(cfg.selectByName);
    m_filterKey = cfg.filterKey;
    m_filterFolders = cfg.filterFolders;
    m_filterCloseOnAction = cfg.filterCloseOnAction;
    m_selectFolderLeft = cfg.selectFolderLeft;
    if (cfg.serverRefreshSeconds > 0) m_serverTimer.start(cfg.serverRefreshSeconds * 1000);
    else m_serverTimer.stop();
    if (!filterText().isEmpty()) setFilterText(filterText());
    setThumbnailSize(cfg.thumbnailSize);
    m_iconView->setThumbnailLayout(cfg.thumbnailShape, cfg.thumbnailGap);
    m_iconView->setThumbnailArrangement(cfg.thumbnailLayout);
    setFontSize(cfg.fontSize);
    m_iconView->setWheelRows(cfg.thumbnailWheelRows);
    if (auto* d = qobject_cast<RenameDelegate*>(m_view->itemDelegate());
        d && (d->margin != cfg.nameMargin || d->rowSpacing != cfg.rowSpacing)) {
        d->margin = cfg.nameMargin;
        d->rowSpacing = cfg.rowSpacing;
        m_view->doItemsLayout();   // the row height follows
    }
    if (auto* d = qobject_cast<RenameDelegate*>(m_iconView->itemDelegate()); d && d->rowSpacing != cfg.rowSpacing) {
        d->rowSpacing = cfg.rowSpacing;   // List and Small Icons
        m_iconView->updateGrid();
        m_iconView->doItemsLayout();
    }
    if (applyRecursiveDefault) setViewMode(cfg.viewMode);
    const int oldDepth = m_depth;
    m_depth = cfg.recursiveDepth;
    if (applyRecursiveDefault) setRecursive(cfg.recursive);
    else if (m_recursive && oldDepth != m_depth) { setRecursive(false); setRecursive(true); }
    m_view->viewport()->update();   // texts set globally (the Size column's format) are drawn again
}


/// the pane's current columns/sort + its actions
DisplayConfig FilePane::display() const
{
    DisplayConfig c;
    const QHeaderView* h = m_view->header();
    const QList<C::ColumnSpec> shown = headerColumns();   // the ones of folders, or of find results
    c.columns = m_resultColumnsShown ? m_folderColumns : shown;
    c.resultsColumns = m_resultColumnsShown ? resultColumnsToKeep(m_folderColumns, shown) : m_resultColumns;
    c.sortColumn = C::columnId(h->sortIndicatorSection());
    if (c.sortColumn.isEmpty()) c.sortColumn = "name";
    c.sortDescending = h->sortIndicatorOrder() == Qt::DescendingOrder;
    c.foldersFirst = m_proxy->foldersFirst();
    c.mouse = m_mouse;
    c.fileTypes = m_fileTypes;
    c.selectByName = m_view->selectByName();
    c.filterKey = m_filterKey;
    c.filterFolders = m_filterFolders;
    c.filterCloseOnAction = m_filterCloseOnAction;
    c.selectFolderLeft = m_selectFolderLeft;
    c.serverRefreshSeconds = m_serverTimer.isActive() ? m_serverTimer.interval() / 1000 : 0;
    c.recursive = m_compareTree ? m_recursiveBefore : m_recursive;   // not the one for a comparison
    c.recursiveDepth = m_depth;
    c.viewMode = m_viewMode;
    c.thumbnailSize = m_iconView->thumbnailSize();
    c.thumbnailShape = m_iconView->thumbnailShape();
    c.thumbnailGap = m_iconView->thumbnailGap();
    c.thumbnailLayout = m_iconView->thumbnailArrangement();
    c.fontSize = m_fontSize;
    return c;
}

/// order: 0 asc, 1 desc, -1 toggle if same column
void FilePane::sortBy(const QString& columnId, int order)
{
    const int col = C::columnIndex(columnId);
    if (col < 0) return;
    const QHeaderView* h = m_view->header();
    Qt::SortOrder o = Qt::AscendingOrder;
    if (order == 1) o = Qt::DescendingOrder;
    else if (order < 0 && h->sortIndicatorSection() == col)
        o = h->sortIndicatorOrder() == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder;
    m_view->header()->setSectionHidden(col, false);   // sorting by a hidden column would be confusing
    m_view->sortByColumn(col, o);
}

/// The right-click menu of the column titles: columns on/off (grouped like Preferences), Folders First,
/// Recursive View, save as default, Preferences.
void FilePane::showHeaderMenu(const QPoint& pos)
{
    QMenu menu(this);
    QHeaderView* h = m_view->header();
    QHash<QString, QMenu*> sub;   // fields grouped like in the preferences; the Windows ones in a menu of their own
    QMenu* windows = nullptr;
    for (const QString& cat : C::categories()) {
        if (!C::isPropCategory(cat)) { sub.insert(cat, menu.addMenu(cat)); continue; }
        if (!windows) windows = menu.addMenu(tr("Windows Properties"));
        sub.insert(cat, windows->addMenu(cat.section(QLatin1String(": "), 1)));
    }
    for (int i = 0; i < qMin(h->count(), C::totalColumns()); ++i) {
        QAction* a = sub.value(C::columnCategory(i))->addAction(C::columnTitle(i));
        a->setCheckable(true);
        a->setChecked(!h->isSectionHidden(i));
        a->setEnabled(i != C::Name);   // the name column cannot be hidden
        connect(a, &QAction::toggled, this, [this, h, i](bool on) {
            if (i == C::Compare || i == C::CompareAction) m_compareShown = false;   // chosen here: the pane's own now
            h->setSectionHidden(i, !on);
            if (on) { h->moveSection(h->visualIndex(i), h->count() - 1); h->resizeSection(i, C::defaultWidth(i)); }
        });
    }
    menu.addSeparator();
    QAction* ff = menu.addAction(tr("Folders First"));
    ff->setCheckable(true);
    ff->setChecked(m_proxy->foldersFirst());
    connect(ff, &QAction::toggled, this, &FilePane::setFoldersFirst);
    QAction* rec = menu.addAction(tr("Recursive View"));
    rec->setCheckable(true);
    rec->setChecked(m_recursive);
    connect(rec, &QAction::toggled, this, &FilePane::setRecursive);
    menu.addSeparator();
    connect(menu.addAction(tr("Save Columns and Sorting as Default")), &QAction::triggered, this, [this] {
        DisplayConfig c = DisplayConfig::load();
        const DisplayConfig mine = display();
        c.columns = mine.columns;
        c.resultsColumns = mine.resultsColumns;   // arranged in a results tab: those are kept
        c.sortColumn = mine.sortColumn;
        c.sortDescending = mine.sortDescending;
        c.foldersFirst = mine.foldersFirst;
        emit commandRequested(QString(Cmd::SettingsSaveDisplay), {{"display", c.toJson().toVariantMap()}});
    });
    connect(menu.addAction(tr("Preferences...")), &QAction::triggered, this, [this] {
        emit commandRequested(QString(Cmd::SettingsPreferences), {{"page", "columns"}});
    });
    menu.exec(h->mapToGlobal(pos));
}

/// A left click on an item's box in the Copy column (DisplayConfig::CompareAction) changes what Synchronize does
/// with it (FolderCompare::requestAction; ComparePanel picks the next choice): for every selected item when the
/// clicked one is selected, else for that one. The selection stays as it is; two quick clicks are two changes
/// (not "open"). True when the click was taken.
bool FilePane::compareBoxClick(QEvent* ev)
{
    if (ev->type() != QEvent::MouseButtonPress && ev->type() != QEvent::MouseButtonDblClick) return false;
    auto* me = static_cast<QMouseEvent*>(ev);
    if (me->button() != Qt::LeftButton || me->modifiers() != Qt::NoModifier) return false;
    // the cell under the mouse, also where "select by name" makes FileView::indexAt see only the name
    const QModelIndex idx = m_view->QTreeView::indexAt(me->position().toPoint());
    if (!idx.isValid() || idx.column() != C::CompareAction || idx.data(Qt::DecorationRole).isNull()) return false;
    const QString clicked = pathOf(idx);
    QStringList paths{clicked};
    if (m_view->selectionModel()->isSelected(idx.siblingAtColumn(0))) paths = selectedPaths();
    FolderCompare::requestAction(paths, clicked);
    return true;
}

/// Whether folders are sorted before files.
bool FilePane::foldersFirst() const { return m_proxy->foldersFirst(); }

/// Sorts folders before files (on) or mixed with them; emits foldersFirstChanged.
void FilePane::setFoldersFirst(bool on)
{
    if (on == m_proxy->foldersFirst()) return;
    m_proxy->setFoldersFirst(on);
    emit foldersFirstChanged(on);
}

// ------------------------------------------------------------------ recursive view

/// root = 0, its rows = 1, ...; -1 outside the root
int FilePane::levelOf(const QModelIndex& idx) const
{
    const QModelIndex root = m_view->rootIndex();
    int lvl = 0;
    for (QModelIndex i = idx; i != root; i = i.parent()) {
        if (!i.isValid()) return -1;   // walked past the top without meeting the root
        ++lvl;
    }
    return lvl;
}

/// Queues the folder rows first..last of `parent` for opening; they are at `level` (1 = directly in the
/// current folder). The queue is worked off in slices of a few milliseconds (processExpandQueue), so
/// switching on the recursive view at the top of a drive never stalls the window: the folders are read
/// on QFileSystemModel's worker thread, and opening the rows they bring is spread over many short steps.
void FilePane::expandChildren(const QModelIndex& parent, int first, int last, int level)
{
    if (level > m_depth || m_isRemote) return;   // remote folders are shown flat
    for (int r = first; r <= last; ++r) {
        const QModelIndex child = m_proxy->index(r, 0, parent);
        if (child.isValid() && isDirIndex(child)) m_expandQueue.append({QPersistentModelIndex(child), level});
    }
    if (!m_expandQueue.isEmpty() && !m_expandTimer.isActive()) m_expandTimer.start();
}

/// a slice of the recursive view's work, so the window stays usable
void FilePane::processExpandQueue()
{
    if (!m_recursive || m_isRemote) { stopExpanding(); return; }
    QElapsedTimer slice;
    slice.start();
    int done = 0;
    while (!m_expandQueue.isEmpty() && (done < 8 || slice.elapsed() < 12)) {
        const PendingExpand p = m_expandQueue.takeFirst();
        const QModelIndex child = p.idx;
        if (!child.isValid() || p.level > m_depth) continue;
        if (m_model->fileInfo(m_proxy->mapToSource(child)).isSymLink()) continue;   // avoids loops and huge detours
        m_view->expand(child);
        ++m_expandedFolders;
        ++done;
        if (m_proxy->canFetchMore(child)) m_proxy->fetchMore(child);   // read on the worker thread -> rowsInserted
        const int n = m_proxy->rowCount(child);
        if (n > 0) expandChildren(child, 0, n - 1, p.level + 1);       // already read earlier
    }
    // a note while it takes long: how far it got, and that the window can be used meanwhile
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (!m_expandQueue.isEmpty() && m_expandedFolders > 200 && now - m_expandBannerAt > 300) {
        m_expandBannerAt = now;
        m_expandBanner = true;
        showBanner(tr("Recursive view: %1 folders opened, %2 waiting\u2026 (switch Recursive View off to stop)")
                       .arg(m_expandedFolders).arg(m_expandQueue.size()), false);
    }
    if (m_expandQueue.isEmpty()) {
        m_expandTimer.stop();
        if (m_expandBanner) { m_bannerBox->hide(); m_expandBanner = false; }
        scheduleStats();
    }
}

/// Stops the recursive view's work: the waiting folders are dropped and its banner is hidden.
void FilePane::stopExpanding()
{
    m_expandQueue.clear();
    m_expandTimer.stop();
    m_expandedFolders = 0;
    if (m_expandBanner) { m_bannerBox->hide(); m_expandBanner = false; }
}

/// Switches the recursive view on (the subfolders' items too, up to the configured depth, opened in the
/// background) or off; emits recursiveChanged.
void FilePane::setRecursive(bool on)
{
    if (on == m_recursive) return;
    m_recursive = on;
    if (!filterText().isEmpty()) m_proxy->setFilter(m_showAll->isChecked() ? QString() : filterText(), m_filterFolders, on ? m_depth : 0);
    m_view->setRootIsDecorated(on);
    m_view->setItemsExpandable(on);
    if (on) {
        const QModelIndex root = m_view->rootIndex();
        const int n = m_proxy->rowCount(root);
        if (n > 0) expandChildren(root, 0, n - 1, 1);
    } else {
        stopExpanding();
        m_view->collapseAll();
    }
    scheduleStats();
    emit recursiveChanged(on);
}

/// Rows that are currently shown: the folder itself plus the content of every expanded subfolder.
void FilePane::forEachVisibleRow(const std::function<void(const QModelIndex&)>& fn) const
{
    std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& parent) {
        for (int i = 0, n = m_proxy->rowCount(parent); i < n; ++i) {
            const QModelIndex c = m_proxy->index(i, 0, parent);
            fn(c);
            if (m_recursive && m_view->isExpanded(c)) walk(c);
        }
    };
    walk(m_view->rootIndex());
}

// ------------------------------------------------------------------ navigation

/// Switches the list between the local model (off) and the remote one (on), keeping columns and sorting.
void FilePane::setRemoteMode(bool on)
{
    if (on == m_isRemote) return;
    // Swapping the proxy's source resets the header: keep columns and sorting as they are.
    const DisplayConfig d = display();
    const QList<C::ColumnSpec> shown = headerColumns();
    m_isRemote = on;
    if (on && m_recursive) { stopExpanding(); m_view->collapseAll(); }
    m_proxy->setRemoteActive(on);
    applyColumns(shown);
    m_view->sortByColumn(qMax(0, C::columnIndex(d.sortColumn)), d.sortDescending ? Qt::DescendingOrder : Qt::AscendingOrder);
    if (!on) m_bannerBox->hide();
    showColumnSet();   // back from find results: the folder columns
}

/// Adds p to the Back/Forward history (anything after the current position is dropped).
void FilePane::record(const QString& p)
{
    m_history.erase(m_history.begin() + m_histPos + 1, m_history.end());
    if (m_history.isEmpty() || m_history.last() != p) m_history << p;
    m_histPos = m_history.size() - 1;
}

/// Opens a server folder (sftp:// URL), read in the background; false when url is not a valid sftp URL.
bool FilePane::navigateRemote(const QString& url, bool rec)
{
    const Remote::Location loc = Remote::Location::parse(url);
    if (!loc.isValid()) return false;
    showVirtual(loc.url(), rec, tr("Connecting to %1\u2026").arg(loc.display()));
    return true;
}

/// A server folder or a folder inside an archive: listed on a worker thread by the remote model.
void FilePane::showVirtual(const QString& u, bool rec, const QString& waitText)
{
    const QString from = m_path;   // for selectFolderLeft
    setRemoteMode(true);
    m_bannerBox->hide();
    m_path = u;
    m_view->setCurrentDir(u);
    m_iconView->setCurrentDir(u);
    m_iconView->thumbnailer()->clearQueue();
    m_proxy->setRootPath(u);
    m_remote->load(u);
    setRootIndex(QModelIndex());
    showColumnSet();   // find results have their own columns (with Location)
    m_failedPath.clear();
    m_pathEdit->setText(Vfs::shownPath(u));
    m_pathBar->setPath(u);
    // A quick answer (connection already open, small archive) should not flash a banner.
    QTimer::singleShot(250, this, [this, u, waitText] {
        if (m_isRemote && m_path == u && m_remote->isLoading()) showBanner(waitText, false);
    });
    if (rec) record(u);
    emit pathChanged(u);
    scheduleStats();
    selectFolderLeft(from);
}

static QString networkRoot(const QString& p);   // below

/// Opens a folder of any kind: path aliases, a locked tab's guard, sftp://, find results, archives (and
/// folders inside them), local folders; network shares are checked on a worker thread first (goWhenReachable).
/// record: add it to Back/Forward. Returns false when it can't be opened (the message shows above the list).
/// A folder above the one shown before: the subfolder on the way is selected (selectFolderLeft).
/// Used by goTo, Back/Forward, Up and the path field.
bool FilePane::navigate(const QString& typed, bool record)
{
    const QString from = m_path;   // for selectFolderLeft
    // an alias ("docs", "docs/2024", "/docs"; Preferences > General > Path Aliases)
    const QString alias = PathAliases::resolve(typed);
    const QString path = alias.isEmpty() ? typed : alias;
    if (m_lockGuard && !m_path.isEmpty()) {   // a locked tab keeps its folder
        const QString want = Remote::isRemote(path.trimmed()) ? path.trimmed()
                             : QDir::cleanPath(QDir::fromNativeSeparators(PathAliases::expandTarget(path.trimmed())));
        if (want != m_path && m_lockGuard(want)) return true;
    }
    clearPendingRow();   // a place asked for belongs to the folder before
    m_pendingPath.clear();
    ++m_navGen;   // a network check still out for an earlier request loses to this one
    if (m_netWaiting) { m_netWaiting = false; m_bannerBox->hide(); }
    if (Remote::isRemote(path.trimmed())) return navigateRemote(path.trimmed(), record);
    if (FindResults::isResults(path.trimmed())) {
        showVirtual(path.trimmed(), record, tr("Reading the find results\u2026"));
        return true;
    }
    QString p = QDir::fromNativeSeparators(path.trimmed());   // the path bar shows native separators
    if (p.startsWith('~')) p.replace(0, 1, QDir::homePath());
    if (p.size() == 2 && p.at(1) == ':') p += '/';           // "C:" alone means "current folder on C:" to Windows
    p = QDir::cleanPath(p);
    if (!m_netChecked) {   // a share that does not answer would block here for seconds: ask it on a worker
        if (const QString root = networkRoot(p); !root.isEmpty()) {
            goWhenReachable(p, root, record);
            return true;
        }
    }
    if (!QFileInfo(p).isDir()) {
        QString archive, inner;   // an archive, or a folder inside one
        if (!Archive::split(p, &archive, &inner)) return false;
        showVirtual(inner.isEmpty() ? archive : Vfs::join(archive, inner), record,
                    tr("Reading %1\u2026").arg(QFileInfo(archive).fileName()));
        return true;
    }

    // A server path Qt's file model cannot show: it checks the server itself first, and some (WSL's
    // \\wsl.localhost, \\wsl$) do not answer that, so the list would stay empty. Better said than shown empty.
    if (p.startsWith(QLatin1String("//")) && !m_model->index(p).isValid()) {
        const QString server = QStringLiteral("\\\\") + p.mid(2).section(u'/', 0, 0);
        showBanner(tr("Folders on %1 can't be shown yet").arg(server), true);
#ifdef Q_OS_WIN
        // a drive letter for the share: Qt shows a drive (as net use W: \\wsl.localhost\Debian)
        if (p.mid(2).count(u'/') >= 1) {
            const QString share = QStringLiteral("//") + p.mid(2).section(u'/', 0, 1);
            const QString rest = p.mid(share.size());
            setBannerAction(tr("Open as Drive"), [this, share, rest] {
                QString err;
                const QString drive = Platform::driveForShare(share, &err);
                if (drive.isEmpty()) {
                    showBanner(tr("No drive letter for %1: %2").arg(QDir::toNativeSeparators(share), err), true);
                    return;
                }
                navigate(drive + (rest.isEmpty() ? QStringLiteral("/") : rest), true);
            });
        }
#endif
        return false;
    }
    setRemoteMode(false);
    m_path = p;
    m_view->setCurrentDir(p);
    m_iconView->setCurrentDir(p);
    m_iconView->thumbnailer()->clearQueue();
    if (m_recursive) { stopExpanding(); m_view->collapseAll(); }   // the old folder's expansion state means nothing here
    m_proxy->setRootPath(m_model->filePath(m_model->index(p)));   // same spelling as the model's paths
    m_model->setRootPath(p);
    const QModelIndex root = m_proxy->mapFromSource(m_model->index(p));
    setRootIndex(root);
    m_failedPath.clear();
    m_pathEdit->setText(QDir::toNativeSeparators(p));
    m_pathBar->setPath(p);
    if (m_recursive) {   // content that is cached already does not arrive as rowsInserted again
        const int n = m_proxy->rowCount(root);
        if (n > 0) expandChildren(root, 0, n - 1, 1);
    }

    if (record) this->record(p);
    emit pathChanged(p);
    scheduleStats();
    selectFolderLeft(from);
    return true;
}

/// Back in a folder above the one shown before (`from`): the first folder on the way down to it is the selected
/// item, for every kind of folder (local, server, archive; out of an archive: the archive file), when
/// Preferences > Mouse say so (selectFolderLeft). Called by navigate and showVirtual once the new folder is set.
void FilePane::selectFolderLeft(const QString& from)
{
    if (!m_selectFolderLeft || from.isEmpty() || isResults() || FindResults::isResults(from)) return;
    QString child = from;
    for (QString up = Vfs::parentOf(child); !up.isEmpty() && up != child; child = up, up = Vfs::parentOf(child)) {
        if (Remote::isRemote(up) ? up == m_path : Platform::pathsEqual(up, m_path)) {
            selectPath(child);
            return;
        }
    }
}

/// The share a path lies on ("O:/", "//server/share", a network mount on Linux), or "" for a local path.
/// No disk or network access.
static QString networkRoot(const QString& p)
{
    if (Platform::isNetworkPath(p)) {
        if (!p.startsWith(QLatin1String("//"))) return p.left(2) + QLatin1Char('/');   // a mapped drive letter
        const int server = p.indexOf(QLatin1Char('/'), 2);
        const int share = server < 0 ? -1 : p.indexOf(QLatin1Char('/'), server + 1);
        return share < 0 ? p : p.left(share);
    }
    for (const VolumeInfo& v : MountWatcher::instance().volumes())
        if (v.kind == VolumeInfo::Network && (Platform::pathsEqual(p, v.rootPath) || Platform::isInside(p, v.rootPath)))
            return v.rootPath;
    return {};
}

/// A folder on a network share: the share is asked on a worker thread first ("Connecting to ..." after a
/// moment), then navigate() runs; a server that does not answer never blocks the window.
void FilePane::goWhenReachable(const QString& path, const QString& root, bool record)
{
    const int gen = m_navGen;
    m_netWaiting = true;
    const QString shown = QDir::toNativeSeparators(path);
    QTimer::singleShot(250, this, [this, gen, shown] {   // a quick answer should not flash a banner
        if (gen == m_navGen && m_netWaiting) showBanner(tr("Connecting to %1\u2026").arg(shown), false);
    });
    Async::run(this, [root] { return QFileInfo::exists(root); }, [this, gen, path, record, shown](bool reachable) {
        if (gen != m_navGen) return;   // went elsewhere meanwhile
        m_netWaiting = false;
        m_bannerBox->hide();
        bool went = false;
        if (reachable) {   // the connection is up now: navigate()'s own checks are quick
            m_netChecked = true;
            went = navigate(path, record);
            m_netChecked = false;
        }
        if (went) return;
        // navigate() may have said why already (a server Qt cannot show); otherwise: not found / not reached
        const QString why = m_banner->isVisible() && m_banner->property("error").toBool()
                                ? m_banner->text()
                                : reachable ? tr("%1 was not found").arg(shown) : tr("%1 cannot be reached").arg(shown);
        if (m_path.isEmpty()) navigate(QDir::homePath(), false);   // a new pane needs some folder
        showBanner(why, true);
        keepFailedPath(shown);
    });
}

/// Opens path and adds it to the history (navigate). Example: pane->goTo("D:/Projects")
void FilePane::goTo(const QString& path) { navigate(path, true); }

/// Opens the folder above (navigate selects the folder left, Preferences > Mouse; out of an archive: the
/// archive file).
void FilePane::goUp()
{
    if (m_isRemote) {
        const QString parent = Vfs::parentOf(m_path);
        if (!parent.isEmpty()) navigate(parent, true);
        return;
    }
    QDir d(m_path);
    if (d.cdUp()) navigate(d.absolutePath(), true);
}

/// Goes back in the history (nothing at its start).
void FilePane::goBack()
{
    if (m_histPos > 0) { --m_histPos; navigate(m_history.at(m_histPos), false); }
}

/// Goes forward in the history (nothing at its end).
void FilePane::goForward()
{
    if (m_histPos + 1 < m_history.size()) { ++m_histPos; navigate(m_history.at(m_histPos), false); }
}

/// Reads the folder again (calculated folder sizes too).
void FilePane::refresh()
{
    FolderSize::forgetBelow(m_path);   // calculated folder sizes are read again on request
    if (m_isRemote) {
        m_remote->reload();   // changes the rows in place; emits readAgain when something changed
        return;
    }
    const QString p = m_path;
    m_model->setRootPath(QDir::rootPath());
    m_model->setRootPath(p);
    setRootIndex(m_proxy->mapFromSource(m_model->index(p)));
    scheduleStats();
    emit readAgain();
}

/// Selects every item shown.
void FilePane::selectAll() { m_view->selectAll(); }

/// Opens the name editor on the focused item (F2 / file.rename), starting with text ("" = the name). False:
/// nothing to edit (no focused item, inside an archive). A changed name runs file.rename with {"path", "name"}.
bool FilePane::startRename(const QString& text)
{
    if (isArchive()) return false;
    QAbstractItemView* v = currentView();
    QModelIndex i = v->currentIndex();
    if (!i.isValid()) return false;
    i = i.siblingAtColumn(0);
    v->setFocus();
    v->scrollTo(i);
    if (auto* d = qobject_cast<RenameDelegate*>(v->itemDelegate())) d->presetText = text;
    return v == m_view ? m_view->startEdit(i) : m_iconView->startEdit(i);
}

/// Whether the name editor is open.
bool FilePane::isRenaming() const
{
    return currentView()->findChild<QWidget*>(QStringLiteral("renameEditor")) != nullptr
        && currentView()->findChild<QWidget*>(QStringLiteral("renameEditor"))->isVisible();
}

/// Makes path the focused and only selected item, scrolled into view, in every kind of folder (local, server,
/// archive, find results); in a folder still being read once it is loaded (pickPendingPath).
/// Example: pane->selectPath("D:/Projects/readme.txt")
void FilePane::selectPath(const QString& path)
{
    m_pendingPath = path;
    pickPendingPath();
}

/// Selects the item selectPath asked for, if the list has it now; true when it was there. Also called when a
/// folder has been read (local and remote).
bool FilePane::pickPendingPath()
{
    if (m_pendingPath.isEmpty()) return false;
    const QModelIndex i = indexOfPath(m_pendingPath);
    if (!i.isValid()) return false;
    m_pendingPath.clear();
    m_view->selectionModel()->setCurrentIndex(i, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    currentView()->scrollTo(i);
    return true;
}

/// The list's row of path (a local path, `sftp://` URL, a path inside an archive, a find result), invalid when
/// the list doesn't show it (yet, or the filter hides it).
QModelIndex FilePane::indexOfPath(const QString& path) const { return m_proxy->mapFromSource(sourceIndexOfPath(path)); }

/// The index of path in the model shown (shown in the list or not); invalid when that model doesn't have it.
QModelIndex FilePane::sourceIndexOfPath(const QString& path) const
{
    const QString want = Remote::isRemote(path) ? path : QDir::cleanPath(QDir::fromNativeSeparators(path));
    if (m_proxy->sourceModel() != m_remote) return m_model->index(want);
    for (int r = 0, n = m_remote->rowCount(); r < n; ++r)
        if (m_remote->pathAt(r) == want) return m_remote->index(r, 0);
    return {};
}

/// The row of the focused item among the items of the folder shown, in the order shown (0 = the first);
/// -1 when there is none or it lies in a subfolder (recursive view). Kept in layouts (Layouts::capture).
int FilePane::currentRow() const
{
    const QModelIndex i = m_view->selectionModel()->currentIndex();
    return i.isValid() && i.parent() == m_view->rootIndex() ? i.row() : -1;
}

/// Whether view v puts its items in columns and scrolls sideways ("list"); the others go down in rows.
static bool scrollsSideways(const QAbstractItemView* v)
{
    const auto* lv = qobject_cast<const QListView*>(v);
    return lv && lv->flow() == QListView::TopToBottom;
}

/// The row of the first item at the start of the list (the top; the left in "list", which scrolls sideways),
/// in the order shown (0 = the first), and in offset how many pixels of it are scrolled out of view; -1 when
/// the folder has no items. A tab not on screen since a layout gave it its place answers with that place.
/// Kept in layouts with currentRow (Layouts::capture). Example: int off; const int top = pane->topRow(&off);
int FilePane::topRow(int* offset) const
{
    if (offset) *offset = 0;
    if (m_pendingTop >= 0 && !m_pendingShown) {
        if (offset) *offset = m_pendingTopOffset;
        return m_pendingTop;
    }
    const QAbstractItemView* v = currentView();
    const QModelIndex root = v->rootIndex();
    const int n = m_proxy->rowCount(root);
    if (n == 0) return -1;
    const bool side = scrollsSideways(v);
    int lo = 0, hi = n - 1;
    while (lo < hi) {   // the first item that reaches into the list: items follow each other in row order
        const int mid = (lo + hi) / 2;
        const QRect r = v->visualRect(m_proxy->index(mid, 0, root));
        if ((side ? r.right() : r.bottom()) < 0) lo = mid + 1;
        else hi = mid;
    }
    const QRect r = v->visualRect(m_proxy->index(lo, 0, root));
    if (offset) *offset = qMax(0, -(side ? r.left() : r.top()));
    return lo;
}

/// Focuses and selects the item in a row of the folder shown, in the order shown (the last one when there
/// are fewer), and with top >= 0 scrolls the list so that the item in row top is at its start, topOffset
/// pixels of it out of view (topRow gives both). A folder still being read gets it again when it is loaded;
/// a list not on screen scrolls when it is shown. Used by Layouts::apply. Example: pane->selectRow(3, 120, 6)
void FilePane::selectRow(int row, int top, int topOffset)
{
    if (row < 0 && top < 0) return;
    m_pendingRow = row;
    m_pendingTop = top;
    m_pendingTopOffset = qMax(0, topOffset);
    m_pendingShown = false;
    showPendingRow();
}

/// Shows the place selectRow asked for, if the folder has items yet: the focused row, and the top row at the
/// start of the list (only on screen, where the list has its size). Returns whether it is shown; it stays
/// asked for until the folder is loaded (pendingLoaded).
bool FilePane::showPendingRow()
{
    QAbstractItemView* v = currentView();
    const QModelIndex root = v->rootIndex();
    const int n = m_proxy->rowCount(root);
    if ((m_pendingRow < 0 && m_pendingTop < 0) || n == 0) return false;
    if (m_pendingRow >= 0) {
        const QModelIndex i = m_proxy->index(qMin(m_pendingRow, n - 1), 0, root);
        m_view->selectionModel()->setCurrentIndex(i, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        if (m_pendingTop < 0) v->scrollTo(i);
    }
    if (m_pendingTop >= 0) {
        if (!v->isVisible()) return false;
        const QModelIndex t = m_proxy->index(qMin(m_pendingTop, n - 1), 0, root);
        const bool side = scrollsSideways(v);
        v->scrollTo(t, QAbstractItemView::PositionAtTop);
        // the pixels into the item: where the scroll bar counts pixels (per item it starts at the item)
        if ((side ? v->horizontalScrollMode() : v->verticalScrollMode()) == QAbstractItemView::ScrollPerPixel) {
            QScrollBar* sb = side ? v->horizontalScrollBar() : v->verticalScrollBar();
            const QRect r = v->visualRect(t);
            sb->setValue(sb->value() + (side ? r.left() : r.top()) + m_pendingTopOffset);
        }
    }
    m_pendingShown = true;
    return true;
}

/// The folder asked for is read: the place selectRow asked for is shown and done. A list not on screen
/// keeps it until it is shown (showEvent).
void FilePane::pendingLoaded()
{
    m_pendingLoaded = true;
    if (showPendingRow() || currentView()->isVisible()) clearPendingRow();
}

/// Forgets the place selectRow asked for (another folder, or it is shown).
void FilePane::clearPendingRow()
{
    m_pendingRow = m_pendingTop = -1;
    m_pendingTopOffset = 0;
    m_pendingShown = m_pendingLoaded = false;
}

/// A tab shown for the first time since a layout gave it its place: the list is scrolled there now that it
/// has its size (after the layout pass).
void FilePane::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (m_pendingTop >= 0 && !m_pendingShown)
        QTimer::singleShot(0, this, [this] { if (showPendingRow() && m_pendingLoaded) clearPendingRow(); });
}

/// Unselects everything.
void FilePane::clearSelection() { m_view->selectionModel()->clearSelection(); }

/// Select (or deselect) the shown items whose name matches a wildcard pattern ("*.txt;*.md",
/// case-insensitive; "" = all). kind: 0 everything, 1 files only, 2 folders only. Returns how many.
int FilePane::selectMatching(const QString& pattern, bool select, int kind)
{
    QList<QRegularExpression> res;
    for (const QString& p : pattern.split(';', Qt::SkipEmptyParts))
        res << QRegularExpression(QRegularExpression::wildcardToRegularExpression(p.trimmed(), QRegularExpression::UnanchoredWildcardConversion),
                                  QRegularExpression::CaseInsensitiveOption);
    for (QRegularExpression& r : res) r.setPattern(QStringLiteral("^(?:%1)$").arg(r.pattern()));
    QItemSelection sel;
    int n = 0;
    const int lastCol = m_proxy->columnCount() - 1;
    forEachVisibleRow([&](const QModelIndex& i) {
        const bool dir = isDirIndex(i);
        if ((kind == 1 && dir) || (kind == 2 && !dir)) return;
        const QString name = Vfs::fileName(pathOf(i));
        bool hit = res.isEmpty();
        for (const QRegularExpression& r : res) hit = hit || r.match(name).hasMatch();
        if (!hit) return;
        sel.select(i, i.siblingAtColumn(lastCol));
        ++n;
    });
    m_view->selectionModel()->select(sel, (select ? QItemSelectionModel::Select : QItemSelectionModel::Deselect) | QItemSelectionModel::Rows);
    return n;
}

/// Selects every item shown that was not selected and unselects the others (expanded folders included).
void FilePane::invertSelection()
{
    QItemSelection all;
    const int lastCol = m_proxy->columnCount() - 1;
    forEachVisibleRow([&](const QModelIndex& i) { all.select(i, i.siblingAtColumn(lastCol)); });
    m_view->selectionModel()->select(all, QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
}

/// The selected rows (column 0, proxy indexes), each once, in the order of the selection's ranges: what
/// QItemSelectionModel::selectedRows(0) gives for the whole-row selections of these lists, without its check of
/// every column of every row against every range, which took seconds with thousands of rows selected (and
/// again after each change while files were deleted). Used by selectedPaths and stats.
QModelIndexList FilePane::selectedRowIndexes() const
{
    QModelIndexList out;
    QSet<QModelIndex> seen;
    for (const QItemSelectionRange& r : m_view->selectionModel()->selection())
        for (int row = r.top(); row <= r.bottom(); ++row) {
            const QModelIndex i = r.model()->index(row, 0, r.parent());
            if (i.isValid() && !seen.contains(i)) { seen.insert(i); out << i; }
        }
    return out;
}

/// The paths of the selected items, in list order (empty when none is selected).
QStringList FilePane::selectedPaths() const
{
    QStringList out;
    for (const QModelIndex& i : selectedRowIndexes())
        out << pathOf(i);
    return out;
}

/// The folders the list shows at its top level (as the filter leaves them), in the order shown. Get Folder
/// Size walks these when no folder is selected.
QStringList FilePane::shownFolders() const
{
    QStringList out;
    const QModelIndex root = m_view->rootIndex();
    for (int r = 0, n = m_proxy->rowCount(root); r < n; ++r) {
        const QModelIndex i = m_proxy->index(r, 0, root);
        if (isDirIndex(i)) out << pathOf(i);
    }
    return out;
}

/// The selected items' paths; with none selected the focused item; empty when there is neither.
QStringList FilePane::selectedOrCurrentPaths() const
{
    QStringList out = selectedPaths();
    if (out.isEmpty() && m_view->currentIndex().isValid())
        out << pathOf(m_view->currentIndex());
    return out;
}

/// Where Paste puts files: the folder shown; in the recursive view the selected folder (one), or
/// the folder the selected / focused item is in
QString FilePane::pasteTarget() const
{
    if (isResults()) {   // no folder of its own: the folder of the selected (or focused) items, if they share one
        QStringList sel = selectedPaths();
        if (sel.isEmpty() && !currentItemPath().isEmpty()) sel << currentItemPath();
        if (sel.isEmpty()) return {};
        if (sel.size() == 1 && isFolder(sel.first())) return sel.first();
        const QString parent = Vfs::parentOf(sel.first());
        for (const QString& s : sel) if (Vfs::parentOf(s) != parent) return {};
        return parent;
    }
    if (!m_recursive) return path();
    const QStringList sel = selectedPaths();
    QString item = sel.size() == 1 ? sel.first() : (sel.isEmpty() ? currentItemPath() : QString());
    if (sel.size() > 1) {   // several items: their common folder, if they share one
        const QString parent = Vfs::parentOf(sel.first());
        bool same = true;
        for (const QString& s : sel) same = same && Vfs::parentOf(s) == parent;
        return same ? parent : path();
    }
    if (item.isEmpty()) return path();
    return isFolder(item) ? item : Vfs::parentOf(item);
}

/// The path of the focused item ("" if none).
QString FilePane::currentItemPath() const
{
    const QModelIndex i = m_view->currentIndex();
    return i.isValid() ? pathOf(i) : QString();
}

/// How many folders and files are shown and selected, with their bytes (folders with their calculated size,
/// once there is one); the totals are cached until the content changes. Used by the status bar.
FilePane::Stats FilePane::stats() const
{
    // Walking every row is O(n); do it only when the folder content changed, not on each click.
    if (m_totalsDirty) {
        m_totDirs = m_totFiles = 0;
        m_totBytes = 0;
        forEachVisibleRow([this](const QModelIndex& i) {
            const QModelIndex src = m_proxy->mapToSource(i.siblingAtColumn(0));
            ++(isDirSource(src) ? m_totDirs : m_totFiles);
            m_totBytes += sizeOfSource(src);   // folders with their "Get Folder Size" result, once there is one
        });
        m_totalsDirty = false;
    }
    Stats s;
    s.totDirs = m_totDirs;
    s.totFiles = m_totFiles;
    s.totBytes = m_totBytes;
    for (const QModelIndex& i : selectedRowIndexes()) {
        const QModelIndex src = m_proxy->mapToSource(i.siblingAtColumn(0));
        ++(isDirSource(src) ? s.selDirs : s.selFiles);
        s.selBytes += sizeOfSource(src);
    }
    return s;
}

// ------------------------------------------------------------------ filter bar

/// Opens the filter bar; initial (if not null) becomes the text. focus: the text field gets the focus (not
/// when a session or layout brings a kept filter back).
void FilePane::openFilterBar(const QString& initial, bool focus)
{
    fillFilterHistory();
    m_filterBar->show();
    if (!initial.isNull()) m_filterEdit->setText(initial);
    if (!focus) return;
    m_filterEdit->setFocus();
    m_filterEdit->end(false);
}

/// Puts the recent filters (filterHistory) into the drop-down, without touching the text being edited.
/// Used when the bar opens and each time the drop-down opens (FilterCombo::beforePopup).
void FilePane::fillFilterHistory()
{
    const QSignalBlocker b(m_filterCombo);
    const QString cur = m_filterEdit->text();
    const int pos = m_filterEdit->cursorPosition();
    m_filterCombo->clear();
    m_filterCombo->addItems(recentFilters());
    m_filterCombo->setCurrentIndex(-1);
    m_filterEdit->setText(cur);
    m_filterEdit->setCursorPosition(pos);
}

/// Puts the filter text at the top of the recent filters (kFilterHistorySize are kept). Used on Enter, on
/// leaving the text field and on closing the bar.
void FilePane::rememberFilter()
{
    const QString t = m_filterEdit->text().trimmed();
    if (t.isEmpty()) return;
    QStringList h = recentFilters();
    h.removeAll(t);
    h.prepend(t);
    setFilterHistory(h);
}

/// The recent filters of all file displays, the newest first. Saved with the session (Layouts::saveSession).
QStringList FilePane::filterHistory() { return recentFilters(); }

/// Sets the recent filters (empty texts are left out, at most kFilterHistorySize). Used by rememberFilter and
/// by Layouts::restoreSession.
void FilePane::setFilterHistory(const QStringList& texts)
{
    QStringList& h = recentFilters();
    h.clear();
    for (const QString& t : texts)
        if (!t.trimmed().isEmpty() && !h.contains(t.trimmed()) && h.size() < kFilterHistorySize) h << t.trimmed();
}

/// Closes the filter bar and clears the filter (the text goes into the recent filters) and its pin. The list
/// gets the focus when the focus was in the bar.
void FilePane::closeFilterBar()
{
    const bool hadFocus = m_filterBar->isAncestorOf(QApplication::focusWidget());
    rememberFilter();
    m_filterPin->setChecked(false);
    m_showAll->setChecked(false);
    m_filterEdit->clear();   // -> setFilterText("")
    m_filterBar->hide();
    if (hadFocus) currentView()->setFocus();
}

/// Whether the filter is kept (the pin in the filter bar): opening an item does not close it.
bool FilePane::filterPinned() const { return filterBarVisible() && m_filterPin->isChecked(); }

/// Keeps the filter (on) or lets it go with the next opened item, as Preferences say (off). Used by the
/// session and layouts (Layouts::apply) and by view.filter {"pin": true}.
void FilePane::setFilterPinned(bool on) { m_filterPin->setChecked(on); }

/// Filters the list by text (wildcards, as typed in the filter bar); "" shows everything.
void FilePane::setFilterText(const QString& text)
{
    if (m_filterEdit->text() != text) { m_filterEdit->setText(text); return; }   // comes back through textChanged
    m_proxy->setFilter(m_showAll->isChecked() ? QString() : text, m_filterFolders, m_recursive ? m_depth : 0);
    if (m_recursive) {   // rows that come back get their expansion again
        const QModelIndex root = m_view->rootIndex();
        const int n = m_proxy->rowCount(root);
        if (n > 0) expandChildren(root, 0, n - 1, 1);
    }
    scheduleStats();
    updateFilterCounts();
}

/// The filter text as typed (trimmed; "" = no filter).
QString FilePane::filterText() const { return m_filterEdit->text().trimmed(); }

/// Matching entries = rows shown; filtered out = rows the model has that the filter hides
/// (counted in the current folder and, in recursive view, in every expanded folder).
FilePane::FilterStats FilePane::filterStats() const
{
    FilterStats st;
    if (m_filterBar->isHidden()) return st;
    st.active = !filterText().isEmpty();
    st.showEverything = m_showAll->isChecked();
    auto countHidden = [&](const QModelIndex& proxyParent) {   // the rows of the model shown the filter hides
        const QAbstractItemModel* m = m_proxy->sourceModel();
        const QModelIndex src = m_proxy->mapToSource(proxyParent);   // a server folder: invalid, its rows are flat
        for (int i = 0, n = m->rowCount(src); i < n; ++i) {
            const QModelIndex c = m->index(i, 0, src);
            if (m_proxy->mapFromSource(c).isValid()) continue;
            if (isDirSource(c)) ++st.hidDirs;
            else { ++st.hidFiles; st.hidBytes += sizeOfSource(c); }
        }
    };
    countHidden(m_view->rootIndex());
    forEachVisibleRow([&](const QModelIndex& i) {
        if (isDirIndex(i)) ++st.dirs; else ++st.files;
        if (m_recursive && m_view->isExpanded(i)) countHidden(i);
    });
    return st;
}

/// Shows filterStats() in the filter bar (while it is open).
void FilePane::updateFilterCounts()
{
    if (m_filterBar->isHidden()) return;
    const FilterStats st = filterStats();
    m_fbFiles->setText(QString::number(st.files));
    m_fbDirs->setText(QString::number(st.dirs));
    m_fbHiddenFiles->setText(QString::number(st.hidFiles));
    m_fbHiddenDirs->setText(QString::number(st.hidDirs));
}
/// Whether the filter bar is open.
bool FilePane::filterBarVisible() const { return !m_filterBar->isHidden(); }

// ------------------------------------------------------------------ double-click / Enter

/// Double-click or Enter on idx: it becomes the focused item and the configured "double" action runs.
void FilePane::onItemActivated(const QModelIndex& idx)
{
    if (!idx.isValid()) return;
    m_view->setCurrentIndex(idx);   // item commands act on the focused item
    runMouseAction(isDirIndex(idx) ? "folder" : "file", "double");
}

/// Files dropped on this pane's list (both views): sources go to target with action, through the job queue.
/// ask: dragged with the right button: a menu at the pointer offers Copy here / Move here (the proposed action
/// first and bold) and Cancel; it opens after the drag has ended, so the drag source is not kept waiting.
/// Moving an item into the folder it is already in does nothing; an archive is read-only (a banner says so).
void FilePane::dropFiles(const QStringList& sources, const QString& target, Qt::DropAction action, bool ask)
{
    if (Archive::isInside(target)) { showBanner(Archive::readOnlyMessage(), true); return; }
    if (ask) {
        QTimer::singleShot(0, this, [this, sources, target, action] {
            auto* m = new QMenu(this);
            QAction* copy = m->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("&Copy here"));
            QAction* move = m->addAction(QIcon::fromTheme(QStringLiteral("go-jump")), tr("&Move here"));
            copy->setObjectName(QStringLiteral("dropCopy"));
            move->setObjectName(QStringLiteral("dropMove"));
            if (action == Qt::MoveAction) m->insertAction(copy, move);   // the proposal first
            QAction* proposed = action == Qt::MoveAction ? move : copy;
            QFont f = proposed->font();
            f.setBold(true);
            proposed->setFont(f);
            m->setDefaultAction(proposed);
            m->addSeparator();
            m->addAction(tr("Cancel"))->setObjectName(QStringLiteral("dropCancel"));
            connect(copy, &QAction::triggered, this, [this, sources, target] { dropFiles(sources, target, Qt::CopyAction, false); });
            connect(move, &QAction::triggered, this, [this, sources, target] { dropFiles(sources, target, Qt::MoveAction, false); });
            ContextMenu::exec(m);
        });
        return;
    }
    const QString targetAbs = Remote::isRemote(target) ? target : QFileInfo(target).absoluteFilePath();
    QStringList real;
    for (const QString& s : sources) {
        const QString parent = Vfs::isVirtual(s) ? Vfs::parentOf(s) : QFileInfo(s).absolutePath();
        if (action == Qt::MoveAction && parent == targetAbs) continue;
        real << s;
    }
    if (real.isEmpty()) return;
    JobQueue::instance().enqueue(new Job(action == Qt::MoveAction ? Job::Move : Job::Copy, real, target));
    emit jobEnqueued();
}

/// The right button on the list (both views; from eventFilter). A press only selects (an unselected row
/// alone, like Explorer; on empty space nothing); the right-button action - the context menu by default - runs
/// when the button is let go. Moving it the drag distance first, from an item, drags the selection with the
/// right button instead: no menu then; the target asks whether to copy or move (dropFiles, or Explorer's
/// menu). Returns whether the event was used. Only while a right-button action is set (Preferences > Mouse).
bool FilePane::rightButtonEvent(QAbstractItemView* v, QEvent* ev)
{
    if (ev->type() != QEvent::MouseButtonPress && ev->type() != QEvent::MouseMove
        && ev->type() != QEvent::MouseButtonRelease && ev->type() != QEvent::MouseButtonDblClick)
        return false;
    auto* me = static_cast<QMouseEvent*>(ev);
    const QPoint pos = me->position().toPoint();
    if (ev->type() == QEvent::MouseButtonPress || ev->type() == QEvent::MouseButtonDblClick) {
        if (me->button() != Qt::RightButton) { m_rightView = nullptr; return false; }
        const QModelIndex idx = v->indexAt(pos);
        const QString target = !idx.isValid() ? QStringLiteral("empty")
                             : isDirIndex(idx) ? QStringLiteral("folder") : QStringLiteral("file");
        if (actionFor(target, QStringLiteral("right"), idx).command.isEmpty()) return false;
        auto* sm = m_view->selectionModel();
        if (idx.isValid()) {
            if (!sm->isSelected(idx.siblingAtColumn(0)))
                sm->setCurrentIndex(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            else
                sm->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
        } else {
            m_view->clearSelection();
        }
        m_rightView = v;
        m_rightPress = pos;
        m_rightTarget = target;
        return true;   // no rubber band, no selection change by the view
    }
    if (m_rightView != v) return false;
    if (ev->type() == QEvent::MouseMove) {
        if (!(me->buttons() & Qt::RightButton)) { m_rightView = nullptr; return false; }   // let go elsewhere
        if (m_rightTarget != QLatin1String("empty")
            && (pos - m_rightPress).manhattanLength() >= QApplication::startDragDistance()) {
            m_rightView = nullptr;
            DragImage::startDrag(v, Qt::CopyAction | Qt::MoveAction, Qt::MoveAction, Qt::RightButton);
        }
        return true;
    }
    // released
    if (me->button() != Qt::RightButton) return false;
    m_rightView = nullptr;
    runMouseAction(m_rightTarget, QStringLiteral("right"));
    return true;
}

/// The name of a mouse button as Preferences > Mouse uses it ("middle", "right", "back", "forward");
/// "" for the left button and unknown ones.
QString FilePane::buttonName(Qt::MouseButton b)
{
    switch (b) {
    case Qt::MiddleButton:  return QStringLiteral("middle");
    case Qt::RightButton:   return QStringLiteral("right");
    case Qt::BackButton:    return QStringLiteral("back");
    case Qt::ForwardButton: return QStringLiteral("forward");
    default:                return {};
    }
}

/// File types first (Preferences > File Types), then the general action for the target.
DisplayConfig::Action FilePane::actionFor(const QString& target, const QString& button, const QModelIndex& idx) const
{
    if (target == QLatin1String("file") && idx.isValid() && !m_fileTypes.isEmpty()) {
        DisplayConfig c;
        c.fileTypes = m_fileTypes;
        c.mouse = m_mouse;
        return c.fileAction(idx.siblingAtColumn(0).data().toString(), button);
    }
    return m_mouse.value(target + '.' + button);
}

/// Runs the configured action of `button` ("double", "middle", "right", "back", "forward") for
/// `target` ("folder", "file", "empty"). Returns false if nothing is configured for it. After the action of
/// a file or folder (not the right button's menu) an open filter bar is closed and its filter cleared, if
/// Preferences > File Displays > Filter Bar says so (filterCloseOnAction) and the filter is not pinned.
bool FilePane::runMouseAction(const QString& target, const QString& button)
{
    const DisplayConfig::Action a = actionFor(target, button, m_view->currentIndex());
    if (a.command.isEmpty()) return false;
    runAction(a);
    // a file's or folder's action was the reason for filtering: the filter goes (Preferences > Filter Bar);
    // not for the right button, which only opens the menu
    if (m_filterCloseOnAction && target != QLatin1String("empty") && button != QLatin1String("right")
        && filterBarVisible() && !filterPinned())
        closeFilterBar();
    return true;
}

/// Mouse back/forward (and the other buttons) on the path bar or the pane's free space. The right button
/// on the message banner is left to the banner's own menu (Copy).
void FilePane::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::RightButton && m_bannerBox->isVisible()
        && m_bannerBox->geometry().contains(e->position().toPoint())) {
        e->accept();
        return;
    }
    const QString b = buttonName(e->button());
    if (!b.isEmpty() && runMouseAction("empty", b)) { e->accept(); return; }
    QWidget::mousePressEvent(e);
}

/// Runs a configured action: through commandRequested when the pane is in a window, else the basic ones
/// (nav.up, item.toggleExpand, item.*) itself. An empty command does nothing.
void FilePane::runAction(const DisplayConfig::Action& a)
{
    if (a.command.isEmpty()) return;   // configured to do nothing
    if (isSignalConnected(QMetaMethod::fromSignal(&FilePane::commandRequested))) {
        emit commandRequested(a.command, a.args);
        return;
    }
    // Stand-alone pane (no window around it): the basic actions still work.
    if (a.command == Cmd::NavUp) goUp();
    else if (a.command == Cmd::ItemToggleExpand) toggleExpandCurrent();
    else if (a.command.startsWith("item.")) openCurrent();
}

/// Opens the focused item: a folder or an archive is entered, a file opens in its default application
/// (a remote or archive file from a temporary copy).
void FilePane::openCurrent()
{
    const QString p = currentItemPath();
    if (p.isEmpty()) return;
    if (m_isRemote && !isResults()) {   // find results are local files: opened as usual
        if (currentIsDir()) navigate(p, true);
        else if (isArchive()) openArchiveFile(p);
        else openRemoteFile(p);
        return;
    }
    const QFileInfo fi(p);
    if (fi.isDir() || Archive::isBrowsable(p)) navigate(fi.absoluteFilePath(), true);   // archives open like folders
    else QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absoluteFilePath()));
}

/// Recursive view: opens or closes the focused folder; otherwise (or on a file) like openCurrent().
void FilePane::toggleExpandCurrent()
{
    const QModelIndex i = m_view->currentIndex().siblingAtColumn(0);
    if (!m_recursive || m_isRemote || !i.isValid() || !isDirIndex(i)) { openCurrent(); return; }
    if (m_view->isExpanded(i)) {
        m_view->collapse(i);
    } else {
        m_view->expand(i);
        if (m_proxy->canFetchMore(i)) m_proxy->fetchMore(i);
    }
}

/// Recounts the status bar numbers shortly (several changes in a row count once); totalsChanged: the folder's
/// content changed, not only the selection.
void FilePane::scheduleStats(bool totalsChanged)
{
    if (totalsChanged) m_totalsDirty = true;
    m_statsTimer.start();
}

/// Explorer-style "click, pause, click": a left click on the name of the item that already was the only
/// selected one (in a list that had the focus) starts renaming once the double-click time has passed,
/// unless a double-click, a drag or anything else came in between.
void FilePane::slowClickEvent(QAbstractItemView* v, QEvent* ev)
{
    const auto type = ev->type();
    if (type == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(ev);
        m_slowTimer.stop();
        m_slowArmed = false;
        if (me->button() != Qt::LeftButton || me->modifiers() != Qt::NoModifier || !v->hasFocus() || isArchive()) return;
        const QPoint pos = me->position().toPoint();
        const QModelIndex idx = v->indexAt(pos);
        if (!idx.isValid()) return;
        const QModelIndex c0 = idx.siblingAtColumn(0);
        const QModelIndexList rows = selectedRowIndexes();
        if (rows.size() != 1 || rows.first() != c0 || v->currentIndex().siblingAtColumn(0) != c0) return;
        const QRect name = v == m_view ? m_view->nameRect(c0) : v->visualRect(c0);
        if (!name.contains(pos)) return;   // the rest of a row is not the name
        m_slowArmed = true;
        m_slowIdx = c0;
        m_slowPress = pos;
    } else if (type == QEvent::MouseMove) {
        auto* me = static_cast<QMouseEvent*>(ev);
        if (m_slowArmed && (me->position().toPoint() - m_slowPress).manhattanLength() >= QApplication::startDragDistance())
            m_slowArmed = false;   // a drag
    } else if (type == QEvent::MouseButtonRelease) {
        auto* me = static_cast<QMouseEvent*>(ev);
        if (m_slowArmed && me->button() == Qt::LeftButton && v->indexAt(me->position().toPoint()).siblingAtColumn(0) == m_slowIdx)
            m_slowTimer.start(QApplication::doubleClickInterval() + 50);
        m_slowArmed = false;
    } else if (type == QEvent::MouseButtonDblClick || type == QEvent::Wheel) {
        m_slowTimer.stop();
        m_slowArmed = false;
    }
}

/// The pane's keys and clicks on its parts: focus or click makes it active; click-pause-click renaming;
/// middle, right, back and forward buttons on rows and free space; Esc, Alt+Down and leaving the path field;
/// Esc, Down and Enter in the filter bar; Esc and Backspace in the list.
/// The bars beside the path field ("area": "path" in the toolbar configuration): this pane's own copies,
/// made by the window (Window::placePathActions); the pane owns them and deletes the ones before. before =
/// left of the path (the right side's panes when Preferences > Dual Pane says so), else right of it. A
/// press on one of their buttons makes this pane the SOURCE first, so the action acts from here. A line
/// in the frame's colour separates them from the path while one of them is shown.
/// Example: pane->setPathBars({ToolbarBuilder::pathBar(cfg, window, pane)}, false)
void FilePane::setPathBars(const QList<QToolBar*>& bars, bool before)
{
    qDeleteAll(pathBars());
    for (QToolBar* tb : bars) {
        tb->setParent(m_pathTools);   // hides it: shown below, inside the frame, as it is set to be
        tb->setVisible(tb->property("cfgVisible").isValid() ? tb->property("cfgVisible").toBool() : true);
        tb->setStyleSheet(tb->styleSheet() + QStringLiteral("QToolBar{border:none;padding:0px;spacing:1px;background:transparent;}"));
        tb->installEventFilter(this);   // shown / hidden: the separator follows
        for (QWidget* b : tb->findChildren<QToolButton*>()) b->installEventFilter(this);   // press -> activated()
        m_pathTools->layout()->addWidget(tb);
    }
    for (QWidget* w : QList<QWidget*>{m_pathStack, m_pathSep, m_pathTools}) m_pathRow->removeWidget(w);
    const QList<QWidget*> order = before ? QList<QWidget*>{m_pathTools, m_pathSep, m_pathStack}
                                         : QList<QWidget*>{m_pathStack, m_pathSep, m_pathTools};
    for (QWidget* w : order) m_pathRow->addWidget(w, w == m_pathStack ? 1 : 0);
    m_pathTools->setVisible(!bars.isEmpty());
    updatePathSeparator();
}

/// This pane's bars beside the path field (setPathBars), in their order.
QList<QToolBar*> FilePane::pathBars() const { return m_pathTools->findChildren<QToolBar*>(Qt::FindDirectChildrenOnly); }

/// The line between the path and its bars: there while one of them is shown (one can be hidden by
/// "Hide Toolbar" or the Toolbar command).
void FilePane::updatePathSeparator()
{
    bool any = false;
    for (QToolBar* tb : pathBars()) any = any || !tb->isHidden();
    m_pathSep->setVisible(any);
}

bool FilePane::eventFilter(QObject* obj, QEvent* ev)
{
    if ((ev->type() == QEvent::ShowToParent || ev->type() == QEvent::HideToParent) && obj->parent() == m_pathTools) {
        updatePathSeparator();
        return false;
    }
    if (ev->type() == QEvent::FocusIn || ev->type() == QEvent::MouseButtonPress)
        emit activated();
    if (obj == m_view->viewport() && compareBoxClick(ev)) return true;   // before a slow click renames
    if (obj == m_view->viewport()) slowClickEvent(m_view, ev);
    else if (obj == m_iconView->viewport()) slowClickEvent(m_iconView, ev);
    if ((obj == m_view || obj == m_iconView) && ev->type() == QEvent::KeyPress) m_slowTimer.stop();
    if (obj == m_view->viewport() && rightButtonEvent(m_view, ev)) return true;
    if (obj == m_iconView->viewport() && rightButtonEvent(m_iconView, ev)) return true;

    // Middle / back / forward on a row or on the empty space of the list (the right button: rightButtonEvent)
    if ((obj == m_view->viewport() || obj == m_iconView->viewport()) && ev->type() == QEvent::MouseButtonPress) {
        QAbstractItemView* v = obj == m_view->viewport() ? static_cast<QAbstractItemView*>(m_view) : m_iconView;
        auto* me = static_cast<QMouseEvent*>(ev);
        const QString b = buttonName(me->button());
        if (!b.isEmpty() && b != QLatin1String("right")) {
            const QModelIndex idx = v->indexAt(me->position().toPoint());
            const QString target = !idx.isValid() ? QStringLiteral("empty")
                                 : isDirIndex(idx) ? QStringLiteral("folder") : QStringLiteral("file");
            if (!actionFor(target, b, idx).command.isEmpty()) {
                // the clicked row becomes the focused item; the selection stays as it is
                if (idx.isValid()) m_view->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
                runMouseAction(target, b);
                return true;   // consumed: no rubber band, no selection change
            }
        }
    }
    // Esc in the path field: back to the current folder's path; a second Esc returns to the list.
    if (obj == m_pathEdit && ev->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(ev)->key() == Qt::Key_Escape) {
        m_failedPath.clear();   // Esc gives the path that did not open up
        const QString current = Vfs::shownPath(m_path);
        if (m_pathEdit->text() != current) {
            m_pathEdit->setText(current);
            m_pathEdit->selectAll();
        } else {
            showPathButtons();
            currentView()->setFocus();
        }
        return true;
    }
    // Alt+Down in the path field: the folders visited lately (as the arrow at its end)
    if (obj == m_pathEdit && ev->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(ev);
        if (ke->key() == Qt::Key_Down && (ke->modifiers() & Qt::AltModifier)) { showHistoryMenu(); return true; }
    }
    // leaving the text field (clicking into the list, ...) brings the folder buttons back
    if (obj == m_pathEdit && ev->type() == QEvent::FocusOut) {
        QTimer::singleShot(0, this, [this] { if (!m_pathEdit->hasFocus() && editingPath()) showPathButtons(); });
    }
    // leaving the text field (into the list, ...): the filter typed is one of the recent ones (not for the
    // drop-down, which takes the focus while it is open)
    if ((obj == m_filterEdit || obj == m_filterCombo) && ev->type() == QEvent::FocusOut
        && static_cast<QFocusEvent*>(ev)->reason() != Qt::PopupFocusReason)
        rememberFilter();
    if ((obj == m_filterEdit || obj == m_filterCombo) && ev->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(ev);
        if (ke->key() == Qt::Key_Escape) { closeFilterBar(); return true; }
        if ((ke->key() == Qt::Key_Down && !(ke->modifiers() & Qt::AltModifier))   // Alt+Down opens the history
            || ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            rememberFilter();
            currentView()->setFocus();   // keep the filter, continue in the list
            if (!m_view->currentIndex().isValid() && m_proxy->rowCount(m_view->rootIndex()) > 0)
                m_view->setCurrentIndex(m_proxy->index(0, 0, m_view->rootIndex()));
            return true;
        }
    }
    if ((obj == m_view || obj == m_iconView) && ev->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(ev);
        if (!m_filterKey.isEmpty() && ke->text() == m_filterKey) { openFilterBar(); return true; }
        if (ke->key() == Qt::Key_Escape && filterBarVisible()) { closeFilterBar(); return true; }
        if (ke->key() == Qt::Key_Backspace) { goUp(); return true; }
        // Enter opens the current item on every system (Qt's lists start renaming on macOS instead). Only when
        // the list itself has the focus: the Enter that ends renaming comes here too, from the name editor
        // (which lets it through after taking the name), and must not open the file
        if ((ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter)
            && (ke->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier && static_cast<QWidget*>(obj)->hasFocus()) {
            const QModelIndex cur = static_cast<QAbstractItemView*>(obj)->currentIndex();
            if (cur.isValid()) onItemActivated(cur);
            return true;
        }
    }
    return QWidget::eventFilter(obj, ev);
}

/// A remote file opens in its default application from a local copy (in the temp folder).
/// Changes to that copy are not sent back.
void FilePane::openRemoteFile(const QString& url)
{
    showBanner(tr("Downloading %1…").arg(Remote::fileName(url)), false);
    struct R { QString local, error; };
    Async::run(this, [url] {
        R r;
        const Remote::Location loc = Remote::Location::parse(url);
        auto c = Remote::Connection::shared(loc, &r.error);
        if (!c) return r;
        QString key = loc.key();
        key.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._-]")), QStringLiteral("_"));
        const QString dir = QDir::tempPath() + QStringLiteral("/dirmaestro-sftp/") + key;
        QDir().mkpath(dir);
        const QString local = dir + '/' + Remote::fileName(url);
        if (c->download(loc.path, local, -1, &r.error)) r.local = local;
        return r;
    }, [this](R r) {
        if (!r.error.isEmpty()) { showBanner(r.error, true); return; }
        m_bannerBox->hide();
        QDesktopServices::openUrl(QUrl::fromLocalFile(r.local));
    });
}

/// A file inside an archive opens from a copy in the temp folder (Archive::unpack); an archive inside the
/// archive opens as a folder from there.
void FilePane::openArchiveFile(const QString& path)
{
    if (!Archive::isInside(path)) return;
    showBanner(tr("Unpacking %1…").arg(Vfs::fileName(path)), false);
    struct R { QString local, error; };
    Async::run(this, [path] {
        R r;
        QStringList errors;
        r.local = Archive::unpack({path}, nullptr, &errors).value(0);
        if (r.local.isEmpty()) r.error = errors.isEmpty() ? tr("Cannot open %1").arg(Vfs::fileName(path)) : errors.join(QStringLiteral("\n"));
        return r;
    }, [this](R r) {
        if (!r.error.isEmpty()) { showBanner(r.error, true); return; }
        m_bannerBox->hide();
        if (Archive::isBrowsable(r.local)) navigate(r.local, true);
        else QDesktopServices::openUrl(QUrl::fromLocalFile(r.local));
    });
}

// ------------------------------------------------------------------ view modes

/// Shows the folder idx (a proxy index) in both the detail list and the icon views.
void FilePane::setRootIndex(const QModelIndex& idx)
{
    m_view->setRootIndex(idx);
    m_iconView->setRootIndex(idx);
}

/// The view shown now: the detail list or the icon view.
QAbstractItemView* FilePane::currentView() const
{
    return m_viewMode == QLatin1String("details") ? static_cast<QAbstractItemView*>(m_view) : m_iconView;
}

/// Shows the pane as "details", "list", "icons" or "thumbnails" (others are ignored), keeping focus and the
/// focused item in view; emits viewModeChanged. Example: pane->setViewMode("thumbnails")
void FilePane::setViewMode(const QString& mode)
{
    if (!DisplayConfig::viewModes().contains(mode)) return;
    const bool hadFocus = currentView()->hasFocus();
    m_viewMode = mode;
    if (mode == QLatin1String("details")) {
        m_viewStack->setCurrentWidget(m_view);
    } else {
        m_iconView->setMode(mode == QLatin1String("list") ? FileIconView::List
                            : mode == QLatin1String("icons") ? FileIconView::Icons : FileIconView::Thumbnails);
        m_viewStack->setCurrentWidget(m_iconView);
    }
    if (hadFocus) currentView()->setFocus();
    const QModelIndex cur = m_view->currentIndex();
    if (cur.isValid()) currentView()->scrollTo(cur);
    scheduleStats(false);   // the window's status bar and checked menu entries follow
    emit viewModeChanged(mode);
}

/// Text size of the file display in points (0 = the normal font); Ctrl+wheel changes it
void FilePane::setFontSize(int pt)
{
    pt = pt > 0 ? qBound(6, pt, 48) : 0;
    if (pt == m_fontSize) return;
    m_fontSize = pt;
    QFont f = font();
    if (pt > 0) f.setPointSize(pt);
    m_view->setFont(f);
    m_view->header()->setFont(QApplication::font(m_view->header()));   // the column titles keep their size
    m_view->doItemsLayout();             // the row height follows
    m_iconView->setFont(f);
    m_iconView->setMode(m_iconView->mode());   // grid of the icons view
}

/// The size of the thumbnails in pixels.
void FilePane::setThumbnailSize(int px)
{
    m_iconView->setThumbnailSize(px);
}
