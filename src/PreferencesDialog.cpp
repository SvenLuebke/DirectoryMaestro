// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Job.h"
#include "AdminMode.h"
#include "PreferencesDialog.h"
#include "ButtonStyle.h"
#include "Icons.h"
#include "PathEdit.h"
#include "Sftp.h"
#include <QSignalBlocker>
#include <QUrl>
#include <QPainter>
#include <QInputDialog>
#include <QDesktopServices>
#include "FileLogWindow.h"
#include "FilePane.h"
#include <QApplication>
#include <QProcess>
#include "Language.h"
#include <QStyle>
#include <QSlider>
#include "DragImage.h"
#include <QDir>
#include <QFileDialog>
#include <QImageReader>
#include <QFileInfo>
#include <QTableWidget>
#include "Archive.h"
#include "CommandRegistry.h"
#include "Window.h"
#include "Layouts.h"
#include "StatusBar.h"
#include "ToolbarBuilder.h"
#include "MenuHover.h"
#include "Tray.h"
#include "Platform.h"
#ifdef DIRMAESTRO_DBUS
#  include "FileManagerService.h"
#endif

#include <QCheckBox>
#include "SettingsSets.h"
#include <QPixmap>
#include <QGridLayout>
#include <QColorDialog>
#include "FileView.h"
#include <QKeySequenceEdit>
#include <QRegularExpression>
#include <QJsonObject>
#include <QJsonDocument>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QFontDatabase>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidgetItemIterator>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QKeyEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QTabBar>
#include <QTextDocumentFragment>
#include <functional>

using C = DisplayConfig;

PreferencesDialog::PreferencesDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preferences"));
    resize(860, 560);

    auto* root = new QVBoxLayout(this);
    auto* split = new QSplitter(this);
    root->addWidget(split, 1);

    auto* left = new QWidget;
    auto* leftLay = new QVBoxLayout(left);
    leftLay->setContentsMargins(0, 0, 0, 0);
    m_tree = new QTreeWidget;
    m_tree->setObjectName("prefTree");
    m_tree->setHeaderHidden(true);
    m_tree->setRootIsDecorated(true);
    leftLay->addWidget(m_tree, 1);
    m_search = new QLineEdit;
    m_search->setObjectName("prefSearch");
    m_search->setPlaceholderText(tr("Search Preferences"));
    m_search->setClearButtonEnabled(true);
    m_search->setToolTip(tr("Searches every text on every page. Enter or F3: next match"));
    leftLay->addWidget(m_search);
    m_searchInfo = new QLabel;
    m_searchInfo->setObjectName("prefSearchInfo");
    m_searchInfo->hide();
    leftLay->addWidget(m_searchInfo);
    m_search->installEventFilter(this);
    auto* f3 = new QShortcut(QKeySequence::FindNext, this, this, &PreferencesDialog::nextHit);
    f3->setContext(Qt::WindowShortcut);
    split->addWidget(left);

    m_pages = new QStackedWidget;
    split->addWidget(m_pages);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({220, 640});

    addPage("language", tr("General"), tr("Language"), buildLanguagePage(),
            {tr("language"), tr("translation"), tr("english"), tr("german"), tr("deutsch"), tr("locale")});
    addPage("appearance", tr("General"), tr("Appearance"), buildAppearancePage(),
            {tr("button"), tr("buttons"), tr("round"), tr("rounded"), tr("corner"), tr("radius"), tr("look"),
             tr("dark"), tr("dark mode"), tr("light"), tr("colours"), tr("colors"), tr("theme"), tr("night")});
    addPage("icons", tr("General"), tr("Icons"), buildIconsPage(),
            {tr("icon"), tr("icons"), tr("theme"), tr("png"), tr("ico"), tr("svg"), tr("picture"), tr("button")});
    addPage("aliases", tr("General"), tr("Path Aliases"), buildAliasesPage(),
            {tr("alias"), tr("aliases"), tr("path"), tr("folder"), tr("shortcut"), tr("favorite"), tr("bookmark"),
             tr("complete"), tr("completion"), tr("tab")});
    addPage("sets", tr("General"), tr("Settings Sets"), buildSetsPage(),
            {tr("set"), tr("sets"), tr("profile"), tr("group"), tr("switch"), tr("backup"), tr("export"), tr("reset"),
             tr("defaults"), tr("fresh"), tr("configuration")});
    addPage("tray", tr("General"), tr("Start and Tray Icon"), buildTrayPage(),
            {tr("tray"), tr("notification area"), tr("system tray"), tr("icon"), tr("background"),
             tr("keep running"), tr("taskbar"), tr("start"), tr("startup"), tr("autostart"), tr("login"), tr("log in"),
             tr("sign in"), tr("file manager"), tr("explorer"), tr("default"), tr("open folders")});
    addPage("admin", tr("General"), tr("Administrator Mode"), buildAdminPage(),
            {tr("admin"), tr("administrator"), tr("elevated"), tr("uac"), tr("rights"), tr("minutes"), tr("time")});
    addPage("columns", tr("File Displays"), tr("Columns and Sorting"), buildColumnsPage(),
            {tr("column"), tr("field"), tr("sort"), tr("order"), tr("folders first"), tr("size"), tr("modified"),
             tr("created"), tr("extension"), tr("attributes"), tr("type")});
    addPage("recursive", tr("File Displays"), tr("Recursive View"), buildRecursivePage(),
            {tr("recursive"), tr("flat"), tr("tree"), tr("expand"), tr("depth"), tr("indent")});
    addPage("views", tr("File Displays"), tr("View Modes"), buildViewsPage(),
            {tr("view"), tr("details"), tr("list"), tr("icons"), tr("small icons"), tr("thumbnails"), tr("preview"),
             tr("images"), tr("pictures"), tr("wheel"), tr("mouse wheel"), tr("scroll"), tr("scrolling"),
             tr("alternating"), tr("rows"), tr("stripes"), tr("zebra"), tr("colour"), tr("color"), tr("spacing"),
             tr("row height"), tr("compact"), tr("dense")});
    addPage("archives", tr("File Displays"), tr("Archives"), buildArchivesPage(),
            {tr("archive"), tr("zip"), tr("7z"), tr("7-zip"), tr("rar"), tr("unrar"), tr("tar"), tr("extension"),
             tr("library"), tr("dll"), tr("vfs"), tr("compressed")});
    addPage("servers", tr("File Displays"), tr("Servers (SFTP)"), buildServersPage(),
            {tr("sftp"), tr("server"), tr("ssh"), tr("remote"), tr("refresh"), tr("reload"), tr("read again"),
             tr("update"), tr("latest")});
    addPage("dragdrop", tr("File Displays"), tr("Drag and Drop"), buildDragPage(),
            {tr("drag"), tr("drop"), tr("drag image"), tr("picture"), tr("transparency"), tr("opacity"), tr("translucent")});
    addPage("rename", tr("File Displays"), tr("Renaming"), buildRenamePage(),
            {tr("rename"), tr("F2"), tr("edit"), tr("in place"), tr("extension"), tr("name"), tr("select")});
    addPage("tabs", tr("File Displays"), tr("Tabs"), buildTabsPage(),
            {tr("tab"), tr("tabs"), tr("tab bar"), tr("hide"), tr("icon"), tr("desktop.ini"), tr("Ctrl+T"),
             tr("new tab"), tr("shortcut"), tr("lock"), tr("rename")});
    addPage("dualpane", tr("File Displays"), tr("Dual Pane"), buildDualPage(),
            {tr("dual"), tr("dual pane"), tr("two panes"), tr("source"), tr("destination"), tr("active"),
             tr("colour"), tr("color"), tr("path"), tr("path field"), tr("border"), tr("background")});
    addPage("mouse", tr("File Displays"), tr("Mouse"), buildMousePage(),
            {tr("double-click"), tr("double click"), tr("parent"), tr("empty"), tr("open"), tr("mouse"), tr("middle"),
             tr("right"), tr("back"), tr("forward"), tr("button"), tr("tab"), tr("select"), tr("click"),
             tr("name"), tr("row")});
    addPage("filetypes", tr("File Displays"), tr("File Types"), buildFileTypesPage(),
            {tr("file type"), tr("extension"), tr("pattern"), tr("program"), tr("run"), tr("mouse"), tr("button")});
    addPage("filters", tr("File Displays"), tr("Filters"), buildFilterPage(),
            {tr("filter"), tr("find"), tr("search"), tr("type"), tr("key"), tr("*"), tr("hidden"), tr("dot files")});
    addPage("title", tr("Windows"), tr("Window Title"), buildTitlePage(),
            {tr("title"), tr("window"), tr("caption"), tr("{dir}"), tr("window")});
    addPage("backdrops", tr("Windows"), tr("Backdrops"), buildBackdropsPage(),
            {tr("backdrop"), tr("background"), tr("picture"), tr("image"), tr("wallpaper"), tr("photo"), tr("tile"),
             tr("stretch"), tr("opacity"), tr("transparency"), tr("look")});
    addPage("statusbar", tr("Windows"), tr("Status Bar"), buildStatusBarPage(),
            {tr("status"), tr("status bar"), tr("codes"), tr("free space"), tr("selected"), tr("hidden")});
    addPage("preview", tr("Windows"), tr("Preview"), buildPreviewPage(),
            {tr("preview"), tr("text"), tr("wrap"), tr("word wrap"), tr("line numbers"), tr("long lines"), tr("end"),
             tr("tail"), tr("log"), tr("limit"), tr("size")});
    addPage("jobs", tr("Windows"), tr("Jobs and Log"), buildJobsPage(),
            {tr("job"), tr("queue"), tr("log"), tr("history"), tr("copy"), tr("move"), tr("delete"), tr("result"),
             tr("paste"), tr("name of a copy"), tr("keep both"), tr("same folder")});
    addPage("undo", tr("Windows"), tr("Undo"), buildUndoPage(),
            {tr("undo"), tr("history"), tr("steps"), tr("Ctrl+Z"), tr("trash"), tr("recycle bin"), tr("overwrite"),
             tr("restore"), tr("revert")});
    addPage("find", tr("Windows"), tr("Find"), buildFindPage(),
            {tr("find"), tr("search"), tr("result"), tr("restart"), tr("Ctrl+F")});
    addPage("toolbars", tr("Toolbars"), tr("Customize"), buildToolbarsPage(),
            {tr("toolbar"), tr("menu"), tr("button"), tr("hotkey"), tr("shortcut"), tr("drives"), tr("hover"), tr("menu bar")});
    // Tabs > "Double-click closes a tab" and Mouse > Tab > Double-click are the same setting
    if (QComboBox* dbl = m_mouseBoxes.value("tab.double")) {
        connect(m_tabDoubleClose, &QCheckBox::toggled, this, [dbl](bool on) {
            if (on) setAction(dbl, C::Action{QString(Cmd::TabClose), {}});
            else if (dbl->currentData().toString() == QLatin1String(Cmd::TabClose)) setAction(dbl, C::Action{});
        });
        connect(dbl, &QComboBox::currentIndexChanged, this, [this, dbl] {
            const QSignalBlocker b(m_tabDoubleClose);
            m_tabDoubleClose->setChecked(dbl->currentData().toString() == QLatin1String(Cmd::TabClose));
        });
    }
    m_tree->expandAll();
    // wide enough for the longest page title in any language
    {
        int need = 0;
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem* cat = m_tree->topLevelItem(i);
            need = qMax(need, QFontMetrics(cat->font(0)).horizontalAdvance(cat->text(0)) + m_tree->indentation());
            for (int k = 0; k < cat->childCount(); ++k)
                need = qMax(need, m_tree->fontMetrics().horizontalAdvance(cat->child(k)->text(0)) + 2 * m_tree->indentation());
        }
        m_tree->setMinimumWidth(qMin(360, need + 2 * m_tree->frameWidth() + 16));
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel
                                         | QDialogButtonBox::Apply | QDialogButtonBox::RestoreDefaults);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { if (apply()) accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { apply(); });
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Restore Defaults"),
                                  tr("Reset columns, sorting, double-click actions and the recursive view to the "
                                     "built-in defaults?\nNothing is saved until you press OK or Apply.")) == QMessageBox::Yes)
            load(C::defaults());
    });

    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
        if (!it) return;
        if (it->childCount() > 0) { m_tree->setCurrentItem(it->child(0)); return; }   // a category shows its first page
        if (auto* w = it->data(0, Qt::UserRole + 1).value<QWidget*>()) m_pages->setCurrentWidget(w);
    });
    connect(m_search, &QLineEdit::textChanged, this, &PreferencesDialog::filter);

    m_loaded = C::load();
    load(m_loaded);
    showPage("columns");
}

QWidget* PreferencesDialog::addPage(const QString& id, const QString& category, const QString& title,
                                    QWidget* page, const QStringList& keywords)
{
    QTreeWidgetItem* cat = nullptr;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i)
        if (m_tree->topLevelItem(i)->text(0) == category) cat = m_tree->topLevelItem(i);
    if (!cat) {
        cat = new QTreeWidgetItem(m_tree, {category});
        QFont f = cat->font(0);
        f.setBold(true);
        cat->setFont(0, f);
    }
    auto* it = new QTreeWidgetItem(cat, {title});
    it->setData(0, Qt::UserRole, id);
    it->setData(0, Qt::UserRole + 1, QVariant::fromValue<QWidget*>(page));
    m_pageItems.insert(id, it);
    m_keywords.insert(it, keywords);

    // Every page gets a title line.
    auto* wrap = new QWidget;
    auto* lay = new QVBoxLayout(wrap);
    auto* head = new QLabel(QStringLiteral("<b>%1 – %2</b>").arg(category, title));
    lay->addWidget(head);
    lay->addWidget(page, 1);
    it->setData(0, Qt::UserRole + 1, QVariant::fromValue<QWidget*>(wrap));
    m_pages->addWidget(wrap);
    return wrap;
}

void PreferencesDialog::showPage(const QString& id)
{
    const QString page = id == QLatin1String("filter") ? QStringLiteral("filters") : id;   // earlier name
    if (QTreeWidgetItem* it = m_pageItems.value(page)) m_tree->setCurrentItem(it);
}

QString PreferencesDialog::currentPage() const
{
    const QTreeWidgetItem* it = m_tree->currentItem();
    return it ? it->data(0, Qt::UserRole).toString() : QString();
}

// Hides pages whose title, category, keywords or texts do not match; the first match is shown.
void PreferencesDialog::filter(const QString& text)
{
    const QString t = text.trimmed();
    clearHighlight();
    m_hits.clear();
    m_hitPos = -1;
    QSet<QTreeWidgetItem*> pagesWithHits;
    if (!t.isEmpty()) {
        for (int c = 0; c < m_tree->topLevelItemCount(); ++c)
            for (int i = 0; i < m_tree->topLevelItem(c)->childCount(); ++i) {
                QTreeWidgetItem* it = m_tree->topLevelItem(c)->child(i);
                const QList<SearchHit> h = collectHits(it, it->data(0, Qt::UserRole + 1).value<QWidget*>(), t);
                if (!h.isEmpty()) pagesWithHits.insert(it);
                m_hits += h;
            }
    }
    QTreeWidgetItem* first = nullptr;
    for (int c = 0; c < m_tree->topLevelItemCount(); ++c) {
        QTreeWidgetItem* cat = m_tree->topLevelItem(c);
        bool any = false;
        for (int i = 0; i < cat->childCount(); ++i) {
            QTreeWidgetItem* it = cat->child(i);
            bool match = t.isEmpty() || it->text(0).contains(t, Qt::CaseInsensitive)
                         || cat->text(0).contains(t, Qt::CaseInsensitive);
            for (const QString& k : m_keywords.value(it)) match = match || k.contains(t, Qt::CaseInsensitive);
            match = match || pagesWithHits.contains(it);
            it->setHidden(!match);
            if (match && !first) first = it;
            any = any || match;
        }
        cat->setHidden(!any);
    }
    if (t.isEmpty()) { m_searchInfo->hide(); return; }
    m_searchInfo->setText(m_hits.isEmpty() ? tr("No text found") : tr("%n match(es) \u2013 Enter: next", nullptr, int(m_hits.size())));
    m_searchInfo->show();
    if (!m_hits.isEmpty()) showHit(0);   // jump to the first place
    else if (first && (!m_tree->currentItem() || m_tree->currentItem()->isHidden())) m_tree->setCurrentItem(first);
}

static QString plain(QString t)
{
    if (Qt::mightBeRichText(t)) t = QTextDocumentFragment::fromHtml(t).toPlainText();
    t.remove(QRegularExpression(QStringLiteral("&(?=[^&])")));   // mnemonics: "&Apply"
    return t;
}

// Every text of one page that contains `needle`, in the order the widgets were made.
QList<PreferencesDialog::SearchHit> PreferencesDialog::collectHits(QTreeWidgetItem* page, QWidget* root, const QString& needle) const
{
    QList<SearchHit> out;
    if (!root) return out;
    auto test = [&](QWidget* w, const QString& text, const QModelIndex& idx = {}) {
        const QString p = plain(text);
        if (p.contains(needle, Qt::CaseInsensitive)) out.append({page, w, QPersistentModelIndex(idx), p.simplified()});
        return p.contains(needle, Qt::CaseInsensitive);
    };
    for (QWidget* w : root->findChildren<QWidget*>()) {
        if (w->isWindow()) continue;
        // only what can be shown on the page (not hidden editors; tabs that are not current are fine)
        bool shown = true;
        for (QWidget* a = w; a && a != root; a = a->parentWidget())
            if (a->isHidden() && !qobject_cast<QStackedWidget*>(a->parentWidget())) { shown = false; break; }
        if (!shown) continue;
        if (auto* l = qobject_cast<QLabel*>(w)) { test(l, l->text()); continue; }
        if (auto* b = qobject_cast<QAbstractButton*>(w)) {
            if (qobject_cast<QTabBar*>(w->parentWidget())) continue;   // tab bar scroll buttons
            if (!test(b, b->text()) && !b->toolTip().isEmpty()) test(b, b->toolTip());
            continue;
        }
        if (auto* g = qobject_cast<QGroupBox*>(w)) { test(g, g->title()); continue; }
        if (auto* t = qobject_cast<QTabWidget*>(w)) {
            for (int i = 0; i < t->count(); ++i)
                if (plain(t->tabText(i)).contains(needle, Qt::CaseInsensitive))
                    out.append({page, t->widget(i), {}, plain(t->tabText(i))});
            continue;
        }
        if (auto* c = qobject_cast<QComboBox*>(w)) {
            for (int i = 0; i < c->count(); ++i)
                if (test(c, c->itemText(i))) break;   // one hit per drop-down; its value is never changed
            continue;
        }
        if (auto* e = qobject_cast<QLineEdit*>(w)) {
            if (qobject_cast<QComboBox*>(e->parentWidget()) || qobject_cast<QAbstractSpinBox*>(e->parentWidget())) continue;
            if (e == m_fieldSearch) continue;
            if (!test(e, e->text())) test(e, e->placeholderText());
            continue;
        }
        if (auto* sp = qobject_cast<QSpinBox*>(w)) {
            if (!sp->suffix().trimmed().isEmpty()) test(sp, sp->suffix());
            continue;
        }
        if (auto* v = qobject_cast<QAbstractItemView*>(w)) {
            const QAbstractItemModel* m = v->model();
            if (!m) continue;
            if (auto* hv = qobject_cast<QTreeView*>(v); hv && !hv->isHeaderHidden())
                for (int c = 0; c < m->columnCount(); ++c) test(v, m->headerData(c, Qt::Horizontal).toString());
            int budget = 3000;   // big lists (all commands): enough to find things, never slow
            std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& parent) {
                for (int r = 0; r < m->rowCount(parent) && budget > 0; ++r, --budget) {
                    for (int c = 0; c < qMin(m->columnCount(parent), 4); ++c) {
                        const QModelIndex i = m->index(r, c, parent);
                        if (test(v, i.data().toString(), i)) break;
                    }
                    walk(m->index(r, 0, parent));
                }
            };
            walk(QModelIndex());
            continue;
        }
        if (!w->toolTip().isEmpty() && !qobject_cast<QTabBar*>(w)) test(w, w->toolTip());
    }
    return out;
}

void PreferencesDialog::clearHighlight()
{
    delete m_highlight.data();
    m_highlight = nullptr;
}

void PreferencesDialog::nextHit()
{
    if (m_hits.isEmpty()) return;
    showHit((m_hitPos + 1) % int(m_hits.size()));
}

// Opens the page, the tab and the scroll position of a match and outlines it.
void PreferencesDialog::showHit(int i)
{
    if (i < 0 || i >= m_hits.size()) return;
    m_hitPos = i;
    const SearchHit& h = m_hits.at(i);
    clearHighlight();
    if (!h.widget) return;
    m_tree->setCurrentItem(h.page);
    // every tab on the way to it becomes the current one
    for (QWidget* a = h.widget; a; a = a->parentWidget()) {
        QWidget* stack = a->parentWidget();
        if (auto* tabs = stack ? qobject_cast<QTabWidget*>(stack->parentWidget()) : nullptr) tabs->setCurrentWidget(a);
        else if (auto* st = qobject_cast<QStackedWidget*>(stack); st && st != m_pages) st->setCurrentWidget(a);
    }
    for (QWidget* a = h.widget->parentWidget(); a; a = a->parentWidget())
        if (auto* sa = qobject_cast<QScrollArea*>(a)) sa->ensureWidgetVisible(h.widget);
    QWidget* target = h.widget;
    QRect r = target->rect();
    if (auto* v = qobject_cast<QAbstractItemView*>(target); v && h.index.isValid()) {
        v->scrollTo(h.index);
        v->selectionModel()->setCurrentIndex(h.index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        target = v->viewport();
        r = v->visualRect(h.index);
    }
    // an outline drawn above the control, gone with the next search
    QWidget* host = target->parentWidget() ? target->parentWidget() : target;
    auto* frame = new QFrame(host);
    frame->setObjectName("prefSearchHighlight");
    frame->setAttribute(Qt::WA_TransparentForMouseEvents);
    frame->setStyleSheet(QStringLiteral("QFrame#prefSearchHighlight{border:2px solid #f0a000;border-radius:3px;background:rgba(255,200,0,40);}"));
    const QPoint topLeft = target->mapTo(host, r.topLeft());
    frame->setGeometry(QRect(topLeft, r.size()).adjusted(-3, -2, 3, 2));
    frame->show();
    frame->raise();
    m_highlight = frame;
    m_searchInfo->setText(tr("%1 of %2 \u2013 Enter: next").arg(i + 1).arg(m_hits.size()));
}

bool PreferencesDialog::eventFilter(QObject* obj, QEvent* ev)
{
    if (obj == m_search && ev->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(ev)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) { nextHit(); return true; }   // not OK
    }
    return QDialog::eventFilter(obj, ev);
}

// ------------------------------------------------------------------ pages

// All fields on the left (grouped, searchable), the displayed ones on the
// right with their width and the sort field. Add with the arrow or a double-click, reorder with the arrows.
QWidget* PreferencesDialog::buildColumnsPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    lay->addLayout(row, 1);

    auto* left = new QVBoxLayout;
    m_available = new QTreeWidget;
    m_available->setObjectName("availableFields");
    m_available->setHeaderHidden(true);
    m_available->setRootIsDecorated(true);
    left->addWidget(m_available, 1);
    m_fieldSearch = new QLineEdit;
    m_fieldSearch->setObjectName("fieldSearch");
    m_fieldSearch->setPlaceholderText(tr("Search Columns"));
    m_fieldSearch->setClearButtonEnabled(true);
    left->addWidget(m_fieldSearch);
    row->addLayout(left, 2);

    auto* arrows = new QVBoxLayout;
    auto mk = [&](const QString& name, const QString& text, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(name);
        b->setText(text);
        b->setToolTip(tip);
        arrows->addWidget(b);
        return b;
    };
    arrows->addStretch(1);
    QToolButton* add = mk("fieldAdd", QStringLiteral("▶"), tr("Add the field"));
    QToolButton* remove = mk("fieldRemove", QStringLiteral("◀"), tr("Remove the field"));
    arrows->addSpacing(12);
    QToolButton* up = mk("fieldUp", QStringLiteral("▲"), tr("Move left"));
    QToolButton* down = mk("fieldDown", QStringLiteral("▼"), tr("Move right"));
    arrows->addStretch(2);
    row->addLayout(arrows);

    m_displayed = new QTreeWidget;
    m_displayed->setObjectName("displayedFields");
    m_displayed->setColumnCount(3);
    m_displayed->setHeaderLabels({tr("Displayed fields"), tr("Width"), tr("Sort")});
    m_displayed->setRootIsDecorated(false);
    m_displayed->setEditTriggers(QAbstractItemView::NoEditTriggers);   // only the width cell is edited, below
    m_displayed->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_displayed->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_displayed->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_displayed->header()->setStretchLastSection(false);
    row->addWidget(m_displayed, 3);

    auto* opts = new QHBoxLayout;
    m_reverse = new QCheckBox(tr("Reverse order"));
    m_reverse->setObjectName("reverseOrder");
    m_foldersFirst = new QCheckBox(tr("Folders before files"));
    m_foldersFirst->setObjectName("foldersFirst");
    opts->addWidget(m_reverse);
    opts->addWidget(m_foldersFirst);
    opts->addSpacing(16);
    m_sizeFormat = new QComboBox;
    m_sizeFormat->setObjectName("sizeFormat");
    m_sizeFormat->addItem(tr("Automatic (1.2 MB)"), "auto");
    m_sizeFormat->addItem(tr("Bytes (1,234,567)"), "bytes");
    m_sizeFormat->addItem(tr("Kilobytes (1,206 KB)"), "kb");
    m_sizeFormat->setToolTip(tr("How the \"Size\" column shows sizes, for files and for folder sizes. "
                                "The fields \"Size (bytes)\" and \"Size (KB)\" always show bytes and KB."));
    auto* sizeLabel = new QLabel(tr("\"Size\" shows"));
    sizeLabel->setBuddy(m_sizeFormat);
    opts->addWidget(sizeLabel);
    opts->addWidget(m_sizeFormat);
    opts->addStretch(1);
    lay->addLayout(opts);
    // Windows property columns: read in the background; which files
    m_propsEnabled = new QCheckBox(tr("Windows property columns (read in the background)"));
    m_propsEnabled->setObjectName("propsEnabled");
    m_propsEnabled->setToolTip(tr("The \"Windows: ...\" fields: read by Windows' property handlers on worker threads, "
                                  "only for the columns shown. Off: those columns stay empty."));
    m_propsNetwork = new QCheckBox(tr("also on network drives"));
    m_propsNetwork->setObjectName("propsNetwork");
    m_propsCloud = new QCheckBox(tr("also for online-only cloud files (may download them)"));
    m_propsCloud->setObjectName("propsCloud");
    auto* props = new QHBoxLayout;
    props->addWidget(m_propsEnabled);
    props->addWidget(m_propsNetwork);
    props->addWidget(m_propsCloud);
    props->addStretch(1);
    lay->addLayout(props);
    connect(m_propsEnabled, &QCheckBox::toggled, this, [this](bool on) { m_propsNetwork->setEnabled(on); m_propsCloud->setEnabled(on); });
#ifndef Q_OS_WIN
    for (QCheckBox* b : {m_propsEnabled, m_propsNetwork, m_propsCloud}) b->hide();   // Windows only
#endif
    auto* hint = new QLabel(tr("<small>Double-click a width to change it (empty = Auto). Click in the Sort column to "
                               "sort by that field. Column headers in a window can also be dragged, resized and "
                               "right-clicked; “Save Columns and Sorting as Default” stores them here.</small>"));
    hint->setWordWrap(true);
    lay->addWidget(hint);

    // Field catalogue, grouped
    QHash<QString, QTreeWidgetItem*> cats;
    for (const QString& cat : C::categories()) {
        auto* ci = new QTreeWidgetItem(m_available, {cat});
        ci->setFlags(Qt::ItemIsEnabled);
        QFont f = ci->font(0);
        f.setBold(true);
        ci->setFont(0, f);
        cats.insert(cat, ci);
    }
    for (int i = 0; i < C::totalColumns(); ++i) {
        auto* it = new QTreeWidgetItem(cats.value(C::columnCategory(i)), {C::columnTitle(i)});
        it->setData(0, Qt::UserRole, C::columnId(i));
        if (i >= C::ColumnCount) it->setToolTip(0, C::columnId(i).mid(5));   // System.Music.Artist
    }
    m_available->expandAll();
    for (auto it = cats.begin(); it != cats.end(); ++it)   // the Windows groups: closed, there are many
        if (C::isPropCategory(it.key())) it.value()->setExpanded(false);

    auto currentAvailable = [this]() -> QString {
        const QTreeWidgetItem* it = m_available->currentItem();
        return it ? it->data(0, Qt::UserRole).toString() : QString();
    };
    connect(add, &QToolButton::clicked, this, [this, currentAvailable] { addField(currentAvailable()); });
    connect(m_available, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) {
        addField(it->data(0, Qt::UserRole).toString());
    });
    connect(remove, &QToolButton::clicked, this, [this] {
        QTreeWidgetItem* it = m_displayed->currentItem();
        if (!it || it->data(0, Qt::UserRole).toString() == "name") return;   // the name stays
        const bool wasSort = !it->text(2).isEmpty();
        delete it;
        if (wasSort) setSortField(m_displayed->topLevelItem(0));
        refreshAvailable();
    });
    auto move = [this](int delta) {
        QTreeWidgetItem* it = m_displayed->currentItem();
        if (!it) return;
        const int r = m_displayed->indexOfTopLevelItem(it), to = r + delta;
        if (to < 0 || to >= m_displayed->topLevelItemCount()) return;
        m_displayed->takeTopLevelItem(r);
        m_displayed->insertTopLevelItem(to, it);
        m_displayed->setCurrentItem(it);
    };
    connect(up, &QToolButton::clicked, this, [move] { move(-1); });
    connect(down, &QToolButton::clicked, this, [move] { move(+1); });
    connect(m_displayed, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int col) {
        if (col == 2) setSortField(it);
    });
    connect(m_displayed, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int col) {
        if (col == 1) m_displayed->editItem(it, 1);
    });
    connect(m_displayed, &QTreeWidget::itemChanged, this, [](QTreeWidgetItem* it, int col) {
        if (col != 1) return;
        const int w = it->text(1).trimmed().toInt();   // anything that is not a number means Auto
        const QString norm = w > 0 ? QString::number(qBound(16, w, 2000)) : tr("Auto");
        if (it->text(1) != norm) it->setText(1, norm);
    });
    connect(m_fieldSearch, &QLineEdit::textChanged, this, &PreferencesDialog::filterFields);
    return w;
}

void PreferencesDialog::addField(const QString& id, int width)
{
    if (C::columnIndex(id) < 0) return;
    for (int i = 0; i < m_displayed->topLevelItemCount(); ++i)
        if (m_displayed->topLevelItem(i)->data(0, Qt::UserRole).toString() == id) return;   // already shown
    auto* it = new QTreeWidgetItem({C::columnTitle(C::columnIndex(id)), width > 0 ? QString::number(width) : tr("Auto"), QString()});
    it->setData(0, Qt::UserRole, id);
    it->setFlags(it->flags() | Qt::ItemIsEditable);
    it->setTextAlignment(2, Qt::AlignCenter);
    // after the selected field, else at the end
    QTreeWidgetItem* cur = m_displayed->currentItem();
    const int at = cur ? m_displayed->indexOfTopLevelItem(cur) + 1 : m_displayed->topLevelItemCount();
    m_displayed->insertTopLevelItem(at, it);
    m_displayed->setCurrentItem(it);
    refreshAvailable();
}

void PreferencesDialog::setSortField(QTreeWidgetItem* sortIt)
{
    for (int i = 0; i < m_displayed->topLevelItemCount(); ++i) {
        QTreeWidgetItem* it = m_displayed->topLevelItem(i);
        it->setText(2, it == sortIt ? QStringLiteral("✔") : QString());
    }
}

// Fields that are displayed already are greyed out in the catalogue.
void PreferencesDialog::refreshAvailable()
{
    QStringList shown;
    for (int i = 0; i < m_displayed->topLevelItemCount(); ++i) shown << m_displayed->topLevelItem(i)->data(0, Qt::UserRole).toString();
    for (QTreeWidgetItemIterator it(m_available); *it; ++it) {
        const QString id = (*it)->data(0, Qt::UserRole).toString();
        if (id.isEmpty()) continue;
        (*it)->setDisabled(shown.contains(id));
    }
}

void PreferencesDialog::filterFields(const QString& text)
{
    const QString t = text.trimmed();
    for (int c = 0; c < m_available->topLevelItemCount(); ++c) {
        QTreeWidgetItem* cat = m_available->topLevelItem(c);
        bool any = false;
        for (int i = 0; i < cat->childCount(); ++i) {
            const bool match = t.isEmpty() || cat->child(i)->text(0).contains(t, Qt::CaseInsensitive)
                               || cat->child(i)->toolTip(0).contains(t, Qt::CaseInsensitive);   // also System.Music.Artist
            cat->child(i)->setHidden(!match);
            any = any || match;
        }
        cat->setHidden(!any);
        // searching opens the groups with hits; an empty search closes the Windows ones again
        if (any) cat->setExpanded(!t.isEmpty() || !C::isPropCategory(cat->text(0)));
    }
}

QWidget* PreferencesDialog::buildRecursivePage()
{
    auto* w = new QWidget;
    auto* form = new QFormLayout(w);
    form->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("The recursive view shows every folder with its content indented below it. "
                               "Switch it per pane with View › Recursive View or the column header menu."));
    info->setWordWrap(true);
    form->addRow(info);
    m_recursive = new QCheckBox(tr("New file displays start in recursive view"));
    m_recursive->setObjectName("recursiveDefault");
    m_depth = new QSpinBox;
    m_depth->setObjectName("recursiveDepth");
    m_depth->setRange(1, C::kMaxDepth);
    m_depth->setSuffix(tr(" levels"));
    form->addRow(QString(), m_recursive);
    form->addRow(tr("Expand folders up to"), m_depth);
    auto* note = new QLabel(tr("<small>Deeper levels can still be opened with the arrows. Large depths on big "
                               "folders read a lot of directories, and each one is watched for changes.</small>"));
    note->setWordWrap(true);
    form->addRow(note);
    return w;
}

QWidget* PreferencesDialog::buildViewsPage()
{
    auto* w = new QWidget;
    auto* form = new QFormLayout(w);
    form->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Details shows the columns; List and Small Icons show more names at once; "
                               "Thumbnails shows previews of pictures and media. Switch per pane with "
                               "View \u203a Details / List / Small Icons / Thumbnails (Ctrl+1..4). Layouts keep the mode."));
    info->setWordWrap(true);
    form->addRow(info);
    m_viewDefault = new QComboBox;
    m_viewDefault->setObjectName("viewDefault");
    m_viewDefault->addItem(tr("Details"), "details");
    m_viewDefault->addItem(tr("List"), "list");
    m_viewDefault->addItem(tr("Small Icons"), "icons");
    m_viewDefault->addItem(tr("Thumbnails"), "thumbnails");
    form->addRow(tr("New file displays show"), m_viewDefault);
    m_thumbSize = new QSpinBox;
    m_thumbSize->setObjectName("thumbnailSize");
    m_thumbSize->setRange(48, 512);
    m_thumbSize->setSingleStep(16);
    m_thumbSize->setSuffix(tr(" px"));
    form->addRow(tr("Thumbnail size"), m_thumbSize);
    m_thumbLayout = new QComboBox;
    m_thumbLayout->setObjectName("thumbnailLayout");
    m_thumbLayout->addItem(tr("Grid (cells of one size)"), "grid");
    m_thumbLayout->addItem(tr("Rows (each picture in its own shape)"), "rows");
    m_thumbLayout->setToolTip(tr("Rows: every picture is as high as the thumbnail size and as wide as its own shape, "
                                 "side by side with only the space below between them, as photo programs show "
                                 "them. Folders and files without a preview are square."));
    form->addRow(tr("Thumbnail layout"), m_thumbLayout);
    m_thumbShape = new QComboBox;
    m_thumbShape->setObjectName("thumbnailShape");
    m_thumbShape->addItem(tr("Square"), "square");
    for (const char* s : {"4:3", "3:2", "16:9"}) m_thumbShape->addItem(QString::fromLatin1(s), QString::fromLatin1(s));
    m_thumbShape->setToolTip(tr("Thumbnails: the shape of the picture area. Landscape photos fill a wide shape "
                                "instead of leaving empty space above them; portrait photos are drawn smaller in it."));
    form->addRow(tr("Thumbnail shape"), m_thumbShape);
    connect(m_thumbLayout, &QComboBox::currentIndexChanged, this, [this] {   // the shape is the grid's
        m_thumbShape->setEnabled(m_thumbLayout->currentData().toString() == QLatin1String("grid"));
    });
    m_thumbGap = new QSpinBox;
    m_thumbGap->setObjectName("thumbnailGap");
    m_thumbGap->setRange(0, 48);
    m_thumbGap->setSuffix(tr(" px"));
    m_thumbGap->setToolTip(tr("Thumbnails: the space between them (16 = the usual spacing, 0 = as close as possible)"));
    form->addRow(tr("Space between thumbnails"), m_thumbGap);
    m_thumbWheel = new QSpinBox;
    m_thumbWheel->setObjectName("thumbnailWheelRows");
    m_thumbWheel->setRange(0, 20);
    m_thumbWheel->setSpecialValueText(tr("By pixels (smooth, slow)"));
    m_thumbWheel->setSuffix(tr(" row(s) per notch"));
    form->addRow(tr("Mouse wheel scrolls"), m_thumbWheel);
    m_rowSpacing = new QSpinBox;
    m_rowSpacing->setObjectName("rowSpacing");
    m_rowSpacing->setRange(-1, 16);
    m_rowSpacing->setSuffix(tr(" px"));
    m_rowSpacing->setSpecialValueText(tr("As the style draws them"));
    m_rowSpacing->setToolTip(tr("Details, List and Small Icons: the height of the rows. \"As the style draws them\" keeps the "
                                "system's spacing (generous in some Linux styles); a number makes each row as tall as its "
                                "text or icon plus that many pixels above and below."));
    form->addRow(tr("Row spacing"), m_rowSpacing);
    m_nameMargin = new QSpinBox;
    m_nameMargin->setObjectName("nameMargin");
    m_nameMargin->setRange(0, 12);
    m_nameMargin->setSuffix(tr(" px"));
    m_nameMargin->setToolTip(tr("Details and List: space left of the icon and above and below each file name"));
    form->addRow(tr("Space around file names"), m_nameMargin);
    // Details: alternating row colours, own colour or automatic
    m_altRows = new QCheckBox(tr("Alternating row colours"));
    m_altRows->setObjectName("alternateRows");
    m_altRows->setToolTip(tr("Details: every second row in a slightly different colour, easier to follow across the columns"));
    m_altColor = new QToolButton;
    m_altColor->setObjectName("alternateColor");
    m_altColor->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_altColor->setMinimumWidth(150);
    auto* altAuto = new QToolButton;
    altAuto->setObjectName("alternateColorAuto");
    altAuto->setText(tr("Automatic"));
    altAuto->setToolTip(tr("A faint shade of the background that suits light and dark themes"));
    m_altColor->setToolTip(tr("Your own colour for every second row. It is used while it suits the background: "
                              "a light colour in light mode, a dark one in dark mode; otherwise the automatic shade"));
    auto* altRow = new QHBoxLayout;
    altRow->addWidget(m_altRows);
    altRow->addWidget(m_altColor);
    altRow->addWidget(altAuto);
    altRow->addStretch(1);
    form->addRow(tr("Rows"), altRow);
    connect(m_altColor, &QToolButton::clicked, this, [this] {
        const QString cur = m_altColor->property("color").toString();
        const QColor start = cur.isEmpty() ? FileView::rowColor(palette()) : QColor::fromString(cur);
        const QColor c = QColorDialog::getColor(start, this, tr("Row Colour"));
        if (!c.isValid()) return;
        m_altColor->setProperty("color", c.name());
        refreshAltColor();
    });
    connect(altAuto, &QToolButton::clicked, this, [this] { m_altColor->setProperty("color", QString()); refreshAltColor(); });
    connect(m_altRows, &QCheckBox::toggled, this, [this, altAuto](bool on) { m_altColor->setEnabled(on); altAuto->setEnabled(on); });
    auto* note = new QLabel(tr("<small>Ctrl+mouse wheel in the thumbnails view changes the size. Previews are made in "
                               "the background. On Windows they come from Explorer (photos, videos, PDFs, ...); on Linux "
                               "from the system's thumbnail cache, else pictures are scaled down. Files on servers "
                               "(sftp://) show their icon.</small>"));
    note->setWordWrap(true);
    form->addRow(note);
    return w;
}

QWidget* PreferencesDialog::buildArchivesPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Files with these extensions open like folders. Each extension names the library "
                               "that reads it: 7-Zip reads nearly every format (also RAR); UnRAR is RARLAB's own "
                               "reader for RAR archives. When UnRAR is missing, RAR archives are read by 7-Zip. "
                               "Archives are read-only: copy items out of them."));
    info->setWordWrap(true);
    lay->addWidget(info);

    m_archiveTable = new QTableWidget(0, 2);
    m_archiveTable->setObjectName("archiveTable");
    m_archiveTable->setHorizontalHeaderLabels({tr("Extension"), tr("Library")});
    m_archiveTable->horizontalHeader()->setStretchLastSection(true);
    m_archiveTable->verticalHeader()->hide();
    m_archiveTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_archiveTable->setColumnWidth(0, 140);
    lay->addWidget(m_archiveTable, 1);

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(tr("Add"));
    add->setObjectName("archiveAdd");
    auto* del = new QPushButton(tr("Remove"));
    del->setObjectName("archiveRemove");
    auto* defaults = new QPushButton(tr("Default Extensions"));
    defaults->setObjectName("archiveDefaults");
    row->addWidget(add);
    row->addWidget(del);
    row->addStretch(1);
    row->addWidget(defaults);
    lay->addLayout(row);
    connect(add, &QPushButton::clicked, this, [this] {
        addArchiveRow(QString(), QStringLiteral("7zip"));
        const int r = m_archiveTable->rowCount() - 1;
        m_archiveTable->setCurrentCell(r, 0);
        m_archiveTable->editItem(m_archiveTable->item(r, 0));
    });
    connect(del, &QPushButton::clicked, this, [this] {
        QList<int> rows;
        for (const QModelIndex& i : m_archiveTable->selectionModel()->selectedRows()) rows << i.row();
        if (rows.isEmpty() && m_archiveTable->currentRow() >= 0) rows << m_archiveTable->currentRow();
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        for (int r : rows) m_archiveTable->removeRow(r);
    });
    connect(defaults, &QPushButton::clicked, this, [this] {
        m_archiveTable->setRowCount(0);
        const auto def = C::defaultArchiveHandlers();
        for (auto it = def.begin(); it != def.end(); ++it) addArchiveRow(it.key(), it.value());
    });

    auto* box = new QGroupBox(tr("Libraries"));
    auto* form = new QFormLayout(box);
    for (const QString& id : Archive::libraryIds()) {
        auto* edit = new QLineEdit;
        edit->setObjectName("archiveLib" + id);
        edit->setPlaceholderText(tr("found automatically"));
        auto* browse = new QPushButton(tr("Browse..."));
        browse->setObjectName("archiveBrowse" + id);
        connect(browse, &QPushButton::clicked, this, [this, edit, id] {
#ifdef Q_OS_WIN
            const QString filter = tr("Libraries (*.dll)");
#else
            const QString filter = tr("Libraries (*.so *.so.*)");
#endif
            const QString f = QFileDialog::getOpenFileName(this, tr("%1 library").arg(Archive::libraryName(id)),
                                                           edit->text(), filter);
            if (!f.isEmpty()) edit->setText(QDir::toNativeSeparators(f));
        });
        auto* line = new QHBoxLayout;
        line->addWidget(edit, 1);
        line->addWidget(browse);
        form->addRow(Archive::libraryName(id), line);
        auto* status = new QLabel;
        status->setObjectName("archiveStatus" + id);
        status->setWordWrap(true);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(QString(), status);
        m_archiveLib.insert(id, edit);
        m_archiveStatus.insert(id, status);
    }
    lay->addWidget(box);
    auto* note = new QLabel(tr("<small>7-Zip: 7z.dll of an installed 7-Zip (Windows) or 7z.so of the 7zip package "
                               "(Linux), version 23 or newer. UnRAR: UnRAR64.dll from rarlab.com (UnRAR.dll for 32 bit "
                               "Windows) next to DirectoryMaestro.exe or in its UnrarDLL folder; libunrar.so on Linux.</small>"));
    note->setWordWrap(true);
    lay->addWidget(note);
    return w;
}

QWidget* PreferencesDialog::buildLanguagePage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_language = new QComboBox;
    m_language->setObjectName("language");
    m_language->addItem(tr("System language (%1)").arg(Language::nativeName(Language::systemLanguage())), QString());
    for (const QString& code : Language::available())
        m_language->addItem(QStringLiteral("%1 (%2)").arg(Language::nativeName(code), code), code);
    form->addRow(tr("Language of menus, dialogs and messages"), m_language);
    auto* note = new QLabel(tr("<small>A new language is used when Directory Maestro starts again (you are asked whether to restart "
                               "now). Your own toolbar labels and file names are not translated. More languages: copy "
                               "translations/maestro_de.ts to maestro_&lt;code&gt;.ts, translate it with Qt Linguist and "
                               "build again.</small>"));
    note->setWordWrap(true);
    form->addRow(note);
    return w;
}

QWidget* PreferencesDialog::buildAppearancePage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_colorScheme = new QComboBox;
    m_colorScheme->setObjectName("colorScheme");
    m_colorScheme->addItem(tr("As the system"), QStringLiteral("system"));
    m_colorScheme->addItem(tr("Light"), QStringLiteral("light"));
    m_colorScheme->addItem(tr("Dark"), QStringLiteral("dark"));
    m_colorScheme->setEnabled(ButtonStyle::colorSchemeSupported());
    m_colorScheme->setToolTip(ButtonStyle::colorSchemeSupported()
                                  ? tr("Light or dark windows, menus and file lists; \"As the system\" follows the system's setting")
                                  : tr("This build's Qt is older than 6.8: light or dark follows the system"));
    form->addRow(tr("Colours"), m_colorScheme);
    m_buttonRadius = new QSpinBox;
    m_buttonRadius->setObjectName("buttonRadius");
    m_buttonRadius->setRange(0, ButtonStyle::kMaxRadius);
    m_buttonRadius->setSuffix(tr(" px"));
    m_buttonRadius->setSpecialValueText(tr("as the style draws them"));
    form->addRow(tr("Button corners"), m_buttonRadius);
    // what OK / Cancel look like with it (only these samples, until OK or Apply)
    auto* samples = new QHBoxLayout;
    const QStringList names{tr("OK"), tr("Cancel"), tr("Disabled")};
    for (int i = 0; i < names.size(); ++i) {
        auto* b = new QPushButton(names[i]);
        b->setObjectName(QStringLiteral("buttonSample%1").arg(i));
        b->setAutoDefault(false);
        b->setEnabled(i < 2);
        m_buttonSamples << b;
        samples->addWidget(b);
    }
    samples->addStretch(1);
    form->addRow(tr("Preview"), samples);
    form->addRow(QString(), new QLabel(tr("<small>Rounded corners for push buttons such as OK, Cancel, Apply and Find; "
                                          "0 leaves them as the style draws them.</small>")));
    m_tooltipDelay = new QSpinBox;
    m_tooltipDelay->setObjectName("tooltipDelay");
    m_tooltipDelay->setRange(0, 5000);
    m_tooltipDelay->setSingleStep(100);
    m_tooltipDelay->setSuffix(tr(" ms"));
    m_tooltipDelay->setToolTip(tr("How long the mouse rests on a button or an item before its tooltip shows (700 ms by default)"));
    form->addRow(tr("Tooltip delay"), m_tooltipDelay);
    m_expertMode = new QCheckBox(tr("Expert mode: switches to turn entries off without deleting them"));
    m_expertMode->setObjectName("expertMode");
    m_expertMode->setToolTip(tr("Shows check boxes in front of toolbar, menu and context menu entries, keys, file types and "
                                "path aliases. Without it, entries that are switched off stay grey and struck through."));
    form->addRow(tr("Expert mode"), m_expertMode);
    connect(m_expertMode, &QCheckBox::toggled, this, &PreferencesDialog::showSwitches);
    connect(m_buttonRadius, &QSpinBox::valueChanged, this, [this](int px) {
        for (QPushButton* b : std::as_const(m_buttonSamples)) {
            b->setProperty("maestroButtonRadius", px);
            b->update();
        }
    });
    return w;
}

QWidget* PreferencesDialog::buildIconsPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_iconTheme = new QComboBox;
    m_iconTheme->setObjectName("iconTheme");
    auto* row = new QHBoxLayout;
    row->addWidget(m_iconTheme, 1);
    auto* newTheme = new QPushButton(tr("New Theme..."));
    newTheme->setObjectName("newIconTheme");
    auto* openFolder = new QPushButton(tr("Open Icon Folder"));
    openFolder->setObjectName("openIconFolder");
    row->addWidget(newTheme);
    row->addWidget(openFolder);
    form->addRow(tr("Icon theme"), row);
    m_iconPreview = new QLabel;
    m_iconPreview->setObjectName("iconThemePreview");
    m_iconPreview->setMinimumHeight(36);
    form->addRow(tr("Preview"), m_iconPreview);
    auto* note = new QLabel(tr("<small>An icon theme is a folder of pictures (SVG, PNG or ICO) named after the icons "
                               "they replace, such as edit-copy.png; icons it has no picture for come from the system. "
                               "Themes are the folders in %1 (and in the icons folder next to the program); "
                               "\"Maestro\" is built into the program. "
                               "\"New Theme...\" makes one with a list of all icon names. "
                               "An icon chosen for a single button (Customize Toolbars > Icon) always wins.</small>")
                                .arg(QDir::toNativeSeparators(Icons::userFolder()).toHtmlEscaped()));
    note->setWordWrap(true);
    form->addRow(note);
    connect(m_iconTheme, &QComboBox::currentIndexChanged, this, &PreferencesDialog::refreshIconPreview);
    connect(openFolder, &QPushButton::clicked, this, [this] {
        QString f = m_iconTheme->currentData().toString().isEmpty() ? Icons::userFolder()
                                                                    : Icons::themeFolder(m_iconTheme->currentData().toString());
        if (Icons::isBuiltIn(f)) f = Icons::userFolder();   // a theme inside the program: your folder, for your own
        QDir().mkpath(f.isEmpty() ? Icons::userFolder() : f);
        QDesktopServices::openUrl(QUrl::fromLocalFile(f.isEmpty() ? Icons::userFolder() : f));
    });
    connect(newTheme, &QPushButton::clicked, this, [this] {
        bool ok = false;
        const QString name = QInputDialog::getText(this, tr("New Icon Theme"), tr("Name of the theme:"), QLineEdit::Normal,
                                                   QString(), &ok);
        if (!ok || name.trimmed().isEmpty()) return;
        const QString dir = Icons::createTheme(name);
        if (dir.isEmpty()) { QMessageBox::warning(this, tr("New Icon Theme"), tr("The folder could not be made.")); return; }
        fillIconThemes(QFileInfo(dir).fileName());
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    return w;
}

void PreferencesDialog::fillIconThemes(const QString& select)
{
    QSignalBlocker b(m_iconTheme);
    m_iconTheme->clear();
    m_iconTheme->addItem(tr("None (system icons)"), QString());
    for (const QString& t : Icons::themes()) m_iconTheme->addItem(t, t);
    if (!select.isEmpty() && m_iconTheme->findData(select) < 0)
        m_iconTheme->addItem(tr("%1 (not found)").arg(select), select);
    m_iconTheme->setCurrentIndex(qMax(0, m_iconTheme->findData(select)));
    b.unblock();
    refreshIconPreview();
}

void PreferencesDialog::refreshIconPreview()
{
    if (!m_iconPreview) return;
    // a few common icons, drawn with the theme chosen on the page (without changing the one in use)
    const QString old = Icons::theme();
    Icons::setTheme(m_iconTheme->currentData().toString());
    const QStringList names{"go-previous", "go-next", "go-up", "view-refresh", "edit-copy", "edit-paste",
                            "edit-delete", "folder-new", "edit-rename", "builtin:filter"};
    QPixmap pm(int(names.size()) * 30, 26);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    for (int i = 0; i < names.size(); ++i) p.drawPixmap(i * 30, 1, Icons::get(names[i]).pixmap(24, 24));
    p.end();
    Icons::setTheme(old);
    m_iconPreview->setPixmap(pm);
}

QWidget* PreferencesDialog::buildDragPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    auto* info = new QLabel(tr("What is shown under the mouse pointer while files are dragged out of a file display."));
    info->setWordWrap(true);
    form->addRow(info);
    m_dragImage = new QComboBox;
    m_dragImage->setObjectName("dragImage");
    m_dragImage->addItem(tr("The rows as they look in the list"), "rows");
    m_dragImage->addItem(tr("Icons and names (compact)"), "names");
    m_dragImage->addItem(tr("One icon with the number of items"), "icon");
    m_dragImage->addItem(tr("Nothing, only the pointer"), "none");
    form->addRow(tr("Drag picture"), m_dragImage);
    auto* row = new QHBoxLayout;
    m_dragOpacity = new QSlider(Qt::Horizontal);
    m_dragOpacity->setObjectName("dragOpacity");
    m_dragOpacity->setRange(10, 100);
    m_dragOpacity->setSingleStep(5);
    m_dragOpacity->setPageStep(10);
    m_dragOpacityText = new QLabel;
    m_dragOpacityText->setMinimumWidth(QFontMetrics(font()).horizontalAdvance(QStringLiteral("100 %")) + 8);
    row->addWidget(m_dragOpacity, 1);
    row->addWidget(m_dragOpacityText);
    form->addRow(tr("Opacity"), row);
    auto* opNote = new QLabel(tr("<small>100 % is solid; lower values let what is below show through.</small>"));
    form->addRow(QString(), opNote);
    m_dragLabel = new QCheckBox(tr("Show \"Move to Photos\" / \"Copy to Photos\" (the target folder) next to the pointer"));
    m_dragLabel->setObjectName("dragLabel");
    m_dragLabel->setToolTip(tr("While files are dragged over a file display of Directory Maestro: what a drop there would do, and where."));
    form->addRow(tr("Drop target"), m_dragLabel);

    // A small list to show the picture with: what you would see when dragging these three items.
    m_dragSample = new QListWidget;
    m_dragSample->setObjectName("dragSample");
    m_dragSample->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_dragSample->addItem(new QListWidgetItem(style()->standardIcon(QStyle::SP_DirIcon), tr("Holiday photos")));
    m_dragSample->addItem(new QListWidgetItem(style()->standardIcon(QStyle::SP_FileIcon), tr("report.pdf")));
    m_dragSample->addItem(new QListWidgetItem(style()->standardIcon(QStyle::SP_FileIcon), tr("notes.txt")));
    m_dragSample->selectAll();
    m_dragSample->setFixedHeight(m_dragSample->sizeHintForRow(0) * 3 + 2 * m_dragSample->frameWidth() + 4);
    form->addRow(tr("Sample"), m_dragSample);
    m_dragPreview = new QLabel;
    m_dragPreview->setObjectName("dragPreview");
    m_dragPreview->setMinimumHeight(80);
    // the picture is as wide as the sample list: it must not widen the page itself, or every new
    // picture makes the list (and the window) wider again
    m_dragPreview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_dragPreview->setMinimumWidth(0);
    m_dragPreview->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    // a checkerboard behind it makes the transparency visible
    m_dragPreview->setStyleSheet(QStringLiteral("QLabel#dragPreview{background-color:#ffffff;"
                                                "background-image:url(:/defaults/checker.png);padding:6px;}"));
    form->addRow(tr("Preview"), m_dragPreview);
    connect(m_dragImage, &QComboBox::currentIndexChanged, this, &PreferencesDialog::refreshDragPreview);
    connect(m_dragOpacity, &QSlider::valueChanged, this, &PreferencesDialog::refreshDragPreview);
    connect(m_dragSample, &QListWidget::itemSelectionChanged, this, &PreferencesDialog::refreshDragPreview);
    return w;
}

QWidget* PreferencesDialog::buildJobsPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_jobsShown = new QSpinBox;
    m_jobsShown->setObjectName("jobsShown");
    m_jobsShown->setRange(1, 1000);
    form->addRow(tr("Jobs listed in the job queue"), m_jobsShown);
    auto* note = new QLabel(tr("<small>When there are more, the oldest finished jobs leave the list first; jobs still "
                               "waiting beyond that are counted below the list.</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    m_logEntries = new QSpinBox;
    m_logEntries->setObjectName("logEntries");
    m_logEntries->setRange(10, 100000);
    m_logEntries->setSingleStep(100);
    form->addRow(tr("Entries kept in the file action log"), m_logEntries);
    auto* note2 = new QLabel(tr("<small>Every copy, move, delete, rename and new folder, with its result. "
                                "Tools > Log shows them.</small>"));
    note2->setWordWrap(true);
    form->addRow(QString(), note2);
    auto* open = new QPushButton(tr("Open Log"));
    open->setObjectName("openFileLog");
    connect(open, &QPushButton::clicked, this, [] { FileLogWindow::showWindow(); });
    form->addRow(QString(), open);

    // The name of a copy that cannot keep its name: pasted into its own folder, or "Keep both"
    m_copyName = new QLineEdit;
    m_copyName->setObjectName("copyName");
    m_copyName->setPlaceholderText(Job::defaultCopyPattern());
    form->addRow(tr("Name of a copy"), m_copyName);
    m_copyNamePreview = new QLabel;
    m_copyNamePreview->setObjectName("copyNamePreview");
    m_copyNamePreview->setTextFormat(Qt::PlainText);
    form->addRow(QString(), m_copyNamePreview);
    auto* note3 = new QLabel(tr("<small>Used when the name is taken: Copy and Paste in the same folder, or \"Keep Both\" "
                                "when a copy meets an item of the same name. {name} is the name without its extension "
                                "(the extension comes last by itself), {n} the number, and a part in [ ] is left out "
                                "for the first copy. Example: {name} - Copy[ ({n})]</small>"));
    note3->setWordWrap(true);
    form->addRow(QString(), note3);
    connect(m_copyName, &QLineEdit::textChanged, this, [this] {
        const QString p = m_copyName->text().isEmpty() ? Job::defaultCopyPattern() : m_copyName->text();
        //: An example file name, under "Name of a copy" in Preferences > Jobs and Log
        const QString file = tr("Report.txt");
        //: An example folder name, under "Name of a copy" in Preferences > Jobs and Log
        const QString folder = tr("Pictures");
        m_copyNamePreview->setText(QStringLiteral("%1 \u2192 %2, %3, ...\n%4 \u2192 %5, %6, ...")
            .arg(file, Job::copyName(p, file, false, 1), Job::copyName(p, file, false, 2),
                 folder, Job::copyName(p, folder, true, 1), Job::copyName(p, folder, true, 2)));
    });
    return w;
}

QWidget* PreferencesDialog::buildSetsPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Every group of settings keeps named sets in a folder of its own (<config>/sets/<group>/<set>). "
                               "Choose the set a group uses: the one in use is saved, the chosen one takes its place at once "
                               "(changes not yet applied on the other pages are dropped). A toolbar button can switch "
                               "too: command settings.switchSet with {\"group\": \"toolbars\", \"set\": \"Minimal\"}."));
    info->setWordWrap(true);
    info->setTextFormat(Qt::PlainText);   // <config> is not a tag
    lay->addWidget(info);
    m_setsTable = new QTableWidget(0, 2);
    m_setsTable->setObjectName("setsTable");
    m_setsTable->setHorizontalHeaderLabels({tr("Group"), tr("Set in use")});
    m_setsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_setsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_setsTable->verticalHeader()->hide();
    m_setsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_setsTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_setsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_setsTable->setAlternatingRowColors(true);
    lay->addWidget(m_setsTable, 1);
    auto group = [this]() -> QString {
        const int r = m_setsTable->currentRow();
        return r < 0 ? QString() : m_setsTable->item(r, 0)->data(Qt::UserRole).toString();
    };
    auto ask = [this](const QString& title, const QString& start, QString* out) {
        bool ok = false;
        const QString n = QInputDialog::getText(this, title, tr("Name of the set:"), QLineEdit::Normal, start, &ok).trimmed();
        if (!ok || n.isEmpty()) return false;
        if (!SettingsSets::isValidName(n)) { QMessageBox::warning(this, title, tr("\"%1\" cannot be used as a name.").arg(n)); return false; }
        *out = n;
        return true;
    };
    auto report = [this](bool ok, const QString& err) {
        if (!ok) QMessageBox::warning(this, tr("Settings Sets"), err);
        refreshSets();
        m_loaded = C::load();
        load(m_loaded);
    };
    auto* row1 = new QHBoxLayout;
    auto button = [&](const QString& text, const char* name, QBoxLayout* into) {
        auto* b = new QPushButton(text);
        b->setObjectName(QLatin1String(name));
        into->addWidget(b);
        return b;
    };
    connect(button(tr("New Copy..."), "setNew", row1), &QPushButton::clicked, this, [=] {
        const QString g = group();
        QString n, err;
        if (g.isEmpty() || !ask(tr("New Set"), SettingsSets::active(g) + tr(" copy"), &n)) return;
        const bool ok = SettingsSets::create(g, n, false, &err) && SettingsSets::switchTo(g, n, &err);
        report(ok, err);
    });
    connect(button(tr("New from Defaults..."), "setNewDefaults", row1), &QPushButton::clicked, this, [=] {
        const QString g = group();
        QString n, err;
        if (g.isEmpty() || !ask(tr("New Set"), tr("Defaults"), &n)) return;
        const bool ok = SettingsSets::create(g, n, true, &err) && SettingsSets::switchTo(g, n, &err);
        report(ok, err);
    });
    connect(button(tr("Rename..."), "setRename", row1), &QPushButton::clicked, this, [=] {
        const QString g = group();
        QString n, err;
        if (g.isEmpty() || !ask(tr("Rename Set"), SettingsSets::active(g), &n)) return;
        report(SettingsSets::rename(g, SettingsSets::active(g), n, &err), err);
    });
    connect(button(tr("Delete..."), "setDelete", row1), &QPushButton::clicked, this, [=] {
        const QString g = group();
        if (g.isEmpty()) return;
        QStringList others = SettingsSets::sets(g);
        others.removeAll(SettingsSets::active(g));
        if (others.isEmpty()) { QMessageBox::information(this, tr("Delete Set"), tr("Only the set in use is there.")); return; }
        bool ok = false;
        const QString s = QInputDialog::getItem(this, tr("Delete Set"), tr("Delete which set of \"%1\"?").arg(SettingsSets::titleOf(g)), others, 0, false, &ok);
        if (!ok) return;
        QString err;
        report(SettingsSets::remove(g, s, &err), err);
    });
    row1->addStretch(1);
    lay->addLayout(row1);
    auto* row2 = new QHBoxLayout;
    connect(button(tr("Export..."), "setExport", row2), &QPushButton::clicked, this, [=] {
        const QString g = group();
        if (g.isEmpty()) return;
        const QString set = SettingsSets::active(g);
        const QString f = QFileDialog::getSaveFileName(this, tr("Export Set"),
            QDir::homePath() + QStringLiteral("/dirmaestro-%1-%2.zip").arg(g, set), tr("Zip files (*.zip)"));
        if (f.isEmpty()) return;
        QString err;
        report(SettingsSets::exportSet(g, set, f, &err), err);
    });
    connect(button(tr("Reset Group to Defaults"), "setResetGroup", row2), &QPushButton::clicked, this, [=] {
        const QString g = group();
        if (g.isEmpty()) return;
        if (QMessageBox::question(this, tr("Reset to Defaults"),
                tr("Put the built-in settings into \"%1\" of \"%2\"?").arg(SettingsSets::active(g), SettingsSets::titleOf(g))) != QMessageBox::Yes)
            return;
        report(SettingsSets::resetToDefaults(g), QString());
    });
    connect(button(tr("Open Folder"), "setOpenFolder", row2), &QPushButton::clicked, this, [] {
        QDir().mkpath(SettingsSets::setsDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(SettingsSets::setsDir()));
    });
    row2->addStretch(1);
    // Reset and Restore Configuration: the dialog closes first, so its own settings are not written back afterwards
    const auto replaceWith = [this](const char* cmd) {
        if (Window::all().isEmpty()) return;
        reject();
        Window* l = Window::all().first();
        QTimer::singleShot(0, l, [l, cmd] { l->runCommand(QLatin1String(cmd), {}); });
    };
    connect(button(tr("Reset Configuration..."), "resetAllSettings", row2), &QPushButton::clicked, this,
            [replaceWith] { replaceWith(Cmd::SettingsResetAll); });
    connect(button(tr("Restore Configuration..."), "restoreSettings", row2), &QPushButton::clicked, this,
            [replaceWith] { replaceWith(Cmd::SettingsRestoreBackup); });
    lay->addLayout(row2);
    refreshSets();
    return w;
}

void PreferencesDialog::refreshSets()
{
    const int keep = m_setsTable->currentRow();
    m_setsTable->setRowCount(0);
    for (const SettingsSets::Group& g : SettingsSets::groups()) {
        const int r = m_setsTable->rowCount();
        m_setsTable->insertRow(r);
        auto* item = new QTableWidgetItem(g.title);
        item->setData(Qt::UserRole, g.id);
        m_setsTable->setItem(r, 0, item);
        auto* box = new QComboBox;
        box->setObjectName(QStringLiteral("set_") + g.id);
        box->addItems(SettingsSets::sets(g.id));
        box->setCurrentText(SettingsSets::active(g.id));
        const QString gid = g.id;
        connect(box, &QComboBox::activated, this, [this, gid, box] {
            QString err;
            const bool ok = SettingsSets::switchTo(gid, box->currentText(), &err);
            if (!ok) QMessageBox::warning(this, tr("Settings Sets"), err);
            m_loaded = C::load();
            load(m_loaded);
            QTimer::singleShot(0, this, [this] { refreshSets(); });
        });
        m_setsTable->setCellWidget(r, 1, box);
    }
    m_setsTable->setCurrentCell(qBound(0, keep, m_setsTable->rowCount() - 1), 0);
}

/// Preferences > Windows > Preview: how text files are shown in the preview (wrapping, line numbers, the
/// width of a tab).
QWidget* PreferencesDialog::buildPreviewPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_previewWrap = new QCheckBox(tr("Wrap long lines at the width of the preview"));
    m_previewWrap->setObjectName("previewWrap");
    form->addRow(tr("Text files"), m_previewWrap);
    m_previewLineNumbers = new QCheckBox(tr("Show line numbers"));
    m_previewLineNumbers->setObjectName("previewLineNumbers");
    form->addRow(QString(), m_previewLineNumbers);
    m_previewTabWidth = new QSpinBox;
    m_previewTabWidth->setObjectName("previewTabWidth");
    m_previewTabWidth->setRange(1, 16);
    m_previewTabWidth->setSuffix(tr(" characters"));
    m_previewTabWidth->setToolTip(tr("How wide a tab is in the preview's text, counted in characters of its font"));
    form->addRow(tr("Tab width"), m_previewTabWidth);
    m_previewTextKB = new QSpinBox;
    m_previewTextKB->setObjectName("previewTextKB");
    m_previewTextKB->setRange(16, 64 * 1024);
    m_previewTextKB->setSingleStep(256);
    m_previewTextKB->setPrefix(tr("up to "));
    m_previewTextKB->setSuffix(tr(" KB"));
    m_previewTextKB->setToolTip(tr("Of a longer text only its start is shown (or its end, see below); a text shown "
                                   "only in part cannot be edited. More takes longer each time a file is shown."));
    form->addRow(tr("Text read"), m_previewTextKB);
    m_previewEnd = new QLineEdit;
    m_previewEnd->setObjectName("previewEndPatterns");
    m_previewEnd->setPlaceholderText(tr("e.g. *.log, *.out"));
    m_previewEnd->setToolTip(tr("Long text files with these names show their end, the newest lines of a log. The "
                                "End button above the preview switches any long text between its start and its end."));
    form->addRow(tr("Start at the end"), m_previewEnd);
    m_previewServerMB = new QSpinBox;
    m_previewServerMB->setObjectName("previewServerMB");
    m_previewServerMB->setRange(0, 1024);
    m_previewServerMB->setPrefix(tr("up to "));
    m_previewServerMB->setSuffix(tr(" MB"));
    m_previewServerMB->setSpecialValueText(tr("no preview"));
    m_previewServerMB->setToolTip(tr("Files on SFTP servers are downloaded for the preview each time they are shown. "
                                     "A larger picture is not shown; of other files only the start is fetched."));
    form->addRow(tr("Files on servers"), m_previewServerMB);
    auto* note = new QLabel(tr("<small>Wrapping and line numbers can also be switched with a right-click in the preview's text.</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    return w;
}

/// Preferences > File Displays > Servers (SFTP): how often a server folder shown is read again.
QWidget* PreferencesDialog::buildServersPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    m_serverRefresh = new QSpinBox;
    m_serverRefresh->setObjectName("serverRefresh");
    m_serverRefresh->setRange(0, 3600);
    m_serverRefresh->setPrefix(tr("every "));
    m_serverRefresh->setSuffix(tr(" seconds"));
    m_serverRefresh->setSpecialValueText(tr("Off (only Refresh, F5)"));
    m_serverRefresh->setToolTip(tr("Each time, the folder's list is fetched from the server: a short request, "
                                   "but one per open server folder"));
    form->addRow(tr("Read the folder shown again"), m_serverRefresh);
    auto* note = new QLabel(tr("<small>A server does not tell when its files change, unlike the local disks. A server "
                               "folder is read when it is opened, after Refresh (F5) and after a copy or move into "
                               "it; with this option also on its own. Selection and scroll position stay; the "
                               "preview reads its file again when the folder changed.</small>"));
    note->setWordWrap(true);
    outer->addWidget(note);
    outer->addStretch(1);
    return w;
}

QWidget* PreferencesDialog::buildUndoPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_undoSteps = new QSpinBox;
    m_undoSteps->setObjectName("undoSteps");
    m_undoSteps->setRange(0, 1000);
    m_undoSteps->setSpecialValueText(tr("Off (no undo)"));
    form->addRow(tr("File actions that can be undone"), m_undoSteps);
    m_undoTrash = new QCheckBox(tr("A file that a copy or move overwrites goes to the trash first, so Undo can bring it back"));
    m_undoTrash->setObjectName("undoTrashOverwritten");
    form->addRow(QString(), m_undoTrash);
    auto* note = new QLabel(tr("<small>Edit > Undo (Ctrl+Z) takes back the last file action, Edit > Undo History... "
                               "any of the last ones (and every newer one): renames, new folders, copies (the "
                               "copies go to the trash), moves (moved back) and deletes to the trash (back from "
                               "the trash). Not possible: permanent deletes (Shift+Del), actions on SFTP servers "
                               "or inside archives, and overwritten files unless the option above is on. The "
                               "history is kept until Directory Maestro quits.</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    return w;
}

/// Windows > Find: how many find results are kept for after a restart (DisplayConfig::findResultsKept).
QWidget* PreferencesDialog::buildFindPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_findKept = new QSpinBox;
    m_findKept->setObjectName("findResultsKept");
    m_findKept->setRange(0, 100);
    m_findKept->setSpecialValueText(tr("None (only until Directory Maestro quits)"));
    form->addRow(tr("Find results kept after quitting"), m_findKept);
    auto* note = new QLabel(tr("<small>Each search (and each refinement) is kept in a file of its own: the list of "
                               "the files found, not the files. The newest ones come back after a restart, in the "
                               "tabs of the last session and of layouts; older ones are deleted. Files that are "
                               "gone by then are left out.</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    return w;
}

QWidget* PreferencesDialog::buildTrayPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    m_trayIcon = new QCheckBox(tr("Show Directory Maestro in the notification area (tray)"));
    m_trayIcon->setObjectName("trayIcon");
    m_trayKeepRunning = new QCheckBox(tr("Keep Directory Maestro running there when the last window is closed"));
    m_trayKeepRunning->setObjectName("trayKeepRunning");
    auto* info = new QLabel(tr("A click on the icon brings the last window to the front, or opens a new one in the "
                               "folder used last. Its menu has New Window, the open windows, Preferences and Quit. "
                               "While Directory Maestro keeps running, file operations go on with every window closed; "
                               "File > Quit ends it."));
    info->setWordWrap(true);
    lay->addWidget(m_trayIcon);
    auto* indent = new QHBoxLayout;
    indent->addSpacing(20);
    indent->addWidget(m_trayKeepRunning, 1);
    lay->addLayout(indent);
    lay->addWidget(info);
    if (!Tray::available()) {
        auto* none = new QLabel(tr("<i>This desktop has no notification area: the icon cannot be shown.</i>"));
        none->setObjectName("trayUnavailable");
        none->setWordWrap(true);
        lay->addWidget(none);
    }
    // Start: kept in the system's own entry (Platform::autostart), not in the settings, read here and written by apply
    lay->addSpacing(12);
    lay->addWidget(new QLabel(tr("<b>Start</b>")));
    m_autostart = new QCheckBox(tr("Start Directory Maestro when I log in"));
    m_autostart->setObjectName("autostart");
    m_autostartTray = new QCheckBox(tr("Only the icon in the notification area, without a window"));
    m_autostartTray->setObjectName("autostartTray");
    m_autostartTray->setToolTip(tr("Needs the icon above and \"keep running\". A click on the icon then opens a "
                                   "window with the folders of the last session."));
    m_autostartOther = new QLabel;
    m_autostartOther->setObjectName("autostartOther");
    m_autostartOther->setWordWrap(true);
    m_autostartOther->hide();
    lay->addWidget(m_autostart);
    auto* startIndent = new QHBoxLayout;
    startIndent->addSpacing(20);
    startIndent->addWidget(m_autostartTray, 1);
    lay->addLayout(startIndent);
    lay->addWidget(m_autostartOther);
    const Platform::Autostart entry = Platform::autostart();
    m_autostart->setChecked(entry.on);
    m_autostartTray->setChecked(entry.args.contains(QStringLiteral("--tray")));
    if (entry.on && !Platform::pathsEqual(entry.program, Platform::autostartProgram())) {
        m_autostartOther->setText(tr("<small>It starts %1 now. OK makes it start this program.</small>")
                                      .arg(entry.program.toHtmlEscaped()));
        m_autostartOther->show();
    }
    m_singleInstance = new QCheckBox(tr("A new start opens a window in the Directory Maestro that runs already"));
    m_singleInstance->setObjectName("singleInstance");
    m_singleInstance->setToolTip(tr("Started again (its program, a shortcut, a folder opened with it): the running "
                                    "Directory Maestro opens the new window, with the folder if one was given. Off: "
                                    "each start is a Directory Maestro of its own, with its own windows."));
    lay->addWidget(m_singleInstance);
    // Folders: kept in the system's own entries (Platform::folderHandler), read here and written by apply
    if (Platform::folderHandlerSupported()) {
        lay->addSpacing(12);
        lay->addWidget(new QLabel(tr("<b>Folders</b>")));
#ifdef Q_OS_WIN
        m_folderHandler = new QCheckBox(tr("Open folders with Directory Maestro instead of Explorer"));
        auto* about = new QLabel(tr("<small>Folders and drives opened on the desktop or from other programs, and Win+E, "
                                    "open in Directory Maestro; their menu also has \"Open in Directory Maestro\". "
                                    "Explorer stays for the desktop and the taskbar, and some programs' \"Show in "
                                    "folder\" still opens it. Off: Explorer again.</small>"));
#else
        m_folderHandler = new QCheckBox(tr("Open folders with Directory Maestro instead of the desktop's file manager"));
        auto* about = new QLabel(tr("<small>Folders opened on the desktop or from other programs, and their \"Show in "
                                    "folder\", open in Directory Maestro. Off: the file manager used before again.</small>"));
#endif
        m_folderHandler->setObjectName("folderHandler");
        m_folderHandler->setChecked(Platform::folderHandler().on);
        about->setWordWrap(true);
        about->setContentsMargins(20, 0, 0, 0);
        lay->addWidget(m_folderHandler);
        lay->addWidget(about);
    }
    lay->addStretch(1);
    connect(m_trayIcon, &QCheckBox::toggled, m_trayKeepRunning, &QWidget::setEnabled);
    // without the icon kept running, a start in the notification area would show nothing
    auto trayStart = [this] {
        m_autostartTray->setEnabled(m_autostart->isChecked() && m_trayIcon->isChecked() && m_trayKeepRunning->isChecked());
    };
    for (QCheckBox* b : {m_autostart, m_trayIcon, m_trayKeepRunning}) connect(b, &QCheckBox::toggled, this, trayStart);
    trayStart();
    return w;
}

/// Writes the system's entry for starting with the login (Platform::setAutostart) when the Start options differ
/// from it, or when it starts another program file. Not a display setting: Settings Sets and the defaults leave
/// it alone. Used by apply.
void PreferencesDialog::applyAutostart()
{
    const bool on = m_autostart->isChecked();
    QStringList args{QStringLiteral("--autostart")};
    if (m_autostartTray->isChecked()) args << QStringLiteral("--tray");
    const Platform::Autostart now = Platform::autostart();
    if (on == now.on && (!on || (now.args == args && Platform::pathsEqual(now.program, Platform::autostartProgram()))))
        return;
    QString err;
    if (!Platform::setAutostart(on, args, &err))
        QMessageBox::warning(this, tr("Preferences"), err);
    else
        m_autostartOther->hide();
}

/// Writes or removes the system's entries for opening folders (Platform::setFolderHandler) when the box differs
/// from them, or when they open another program file; with them on, other programs' "Show in folder" reaches
/// this Directory Maestro at once (Linux). Not a display setting: Settings Sets and the defaults leave it alone.
/// Used by apply.
void PreferencesDialog::applyFolderHandler()
{
    if (!m_folderHandler) return;
    const bool on = m_folderHandler->isChecked();
    const Platform::FolderHandler now = Platform::folderHandler();
    if (on == now.on && (!on || Platform::pathsEqual(now.program, Platform::autostartProgram()))) return;
    QString err;
    if (!Platform::setFolderHandler(on, &err)) {
        QMessageBox::warning(this, tr("Preferences"), err);
        return;
    }
#ifdef DIRMAESTRO_DBUS
    if (on) FileManagerService::start();
#endif
}

QWidget* PreferencesDialog::buildAdminPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_adminDurations = new QLineEdit;
    m_adminDurations->setObjectName("adminDurations");
    m_adminDurations->setPlaceholderText(QStringLiteral("5, 15, 30, 60"));
    form->addRow(tr("Durations offered (minutes, comma separated)"), m_adminDurations);
    m_adminPreview = new QLabel;
    m_adminPreview->setObjectName("adminPreview");
    form->addRow(QString(), m_adminPreview);
    connect(m_adminDurations, &QLineEdit::textChanged, this, [this](const QString& t) {
        const QList<int> d = AdminMode::parseDurations(t);
        QStringList names;
        for (int m : d) names << AdminMode::durationText(m);
        m_adminPreview->setText(d.isEmpty() ? tr("<small>No valid value: the defaults (5, 15, 30, 60) are used.</small>")
                                            : tr("<small>Offered: %1</small>").arg(names.join(QStringLiteral(" \u00b7 "))));
    });
    auto* note = new QLabel(tr("<small>Tools > Administrator Mode starts a second Directory Maestro window with administrator "
                               "rights for the time you choose (Windows asks for permission first). It shows a red "
                               "note with the time left and closes itself when the time is up, after running jobs "
                               "are done. Your normal Directory Maestro window stays as it is. Values from 1 to 1440 minutes.</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    return w;
}

QWidget* PreferencesDialog::buildRenamePage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_renameInPlace = new QCheckBox(tr("Edit the name in the file display (otherwise in a dialog)"));
    m_renameInPlace->setObjectName("renameInPlace");
    form->addRow(tr("Rename (F2)"), m_renameInPlace);
    m_renameOnClick = new QCheckBox(tr("Also when the selected item's name is clicked again (after a short pause)"));
    m_renameOnClick->setObjectName("renameOnClick");
    form->addRow(QString(), m_renameOnClick);
    connect(m_renameInPlace, &QCheckBox::toggled, m_renameOnClick, &QWidget::setEnabled);
    m_renameSelect = new QComboBox;
    m_renameSelect->setObjectName("renameSelect");
    m_renameSelect->addItem(tr("The name without the extension"), "name");
    m_renameSelect->addItem(tr("The whole name"), "all");
    form->addRow(tr("Select at first"), m_renameSelect);
    auto* note = new QLabel(tr("<small>\"report.final.pdf\" starts with \"report.final\" selected. Folders and names "
                               "starting with a dot are always selected whole. Enter renames, Esc cancels.</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    return w;
}

QWidget* PreferencesDialog::buildTabsPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* form = new QFormLayout;
    outer->addLayout(form);
    outer->addStretch(1);
    m_tabsHideSingle = new QCheckBox(tr("Hide the tab row while a window has only one tab"));
    m_tabsHideSingle->setObjectName("tabsHideSingle");
    form->addRow(tr("Tab row"), m_tabsHideSingle);
    m_tabsCloseButtons = new QCheckBox(tr("Show a close button on each tab"));
    m_tabsCloseButtons->setObjectName("tabsCloseButtons");
    form->addRow(QString(), m_tabsCloseButtons);
    m_tabsRows = new QCheckBox(tr("Show all tabs: those that don't fit go on to further rows"));
    m_tabsRows->setObjectName("tabsRows");
    m_tabsRows->setToolTip(tr("Off: one row of tabs, with arrow buttons to scroll it"));
    form->addRow(QString(), m_tabsRows);
    m_tabDoubleClose = new QCheckBox(tr("Double-click closes a tab (locked tabs stay open)"));
    m_tabDoubleClose->setObjectName("tabDoubleClose");
    m_tabDoubleClose->setToolTip(tr("The same as Preferences > Mouse > Tab > Double-click: Close Tab"));
    form->addRow(QString(), m_tabDoubleClose);
    m_tabIcons = new QComboBox;
    m_tabIcons->setObjectName("tabIcons");
    m_tabIcons->addItem(tr("None"), "off");
    m_tabIcons->addItem(tr("Only a folder's own icon"), "custom");
    m_tabIcons->addItem(tr("Every folder (own icon, else the folder icon)"), "all");
    form->addRow(tr("Icon before the name"), m_tabIcons);
    auto* iconNote = new QLabel(tr("<small>A folder's own icon is the one set in its desktop.ini (Windows: "
                                   "Properties > Customize > Change Icon) or in its .directory file "
                                   "(Icon=, KDE and others).</small>"));
    iconNote->setWordWrap(true);
    form->addRow(QString(), iconNote);
    auto* keyRow = new QHBoxLayout;
    m_newTabKey = new QKeySequenceEdit;
    m_newTabKey->setObjectName("newTabShortcut");
    keyRow->addWidget(m_newTabKey, 1);
    auto* clearKey = new QToolButton;
    clearKey->setText(tr("Clear"));
    clearKey->setObjectName("newTabShortcutClear");
    connect(clearKey, &QToolButton::clicked, m_newTabKey, &QKeySequenceEdit::clear);
    keyRow->addWidget(clearKey);
    form->addRow(tr("New tab shortcut"), keyRow);
    auto* note = new QLabel(tr("<small>Right-click a tab for its menu: Rename Tab, Duplicate Tab, Lock Tab "
                               "(a locked tab cannot be closed, and going to another folder from it opens a new "
                               "tab), Close Other Tabs and Close Tabs to the Right. The same commands can be put "
                               "on toolbars and keys (Toolbars > Customize).</small>"));
    note->setWordWrap(true);
    form->addRow(QString(), note);
    return w;
}

QWidget* PreferencesDialog::buildDualPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("In dual pane layout (View > Dual Pane, or the toolbar button) each side has "
                               "its own row of tabs. The side you clicked last is the SOURCE: commands, copy and "
                               "move take its files, and the other side is the destination. Its path field "
                               "shows it in these colours; a single-pane window uses them too."));
    info->setWordWrap(true);
    outer->addWidget(info);
    auto* grid = new QGridLayout;
    outer->addLayout(grid);
    grid->addWidget(new QLabel(tr("Border")), 0, 1);
    grid->addWidget(new QLabel(tr("Background")), 0, 2);
    const char* keys[2][2] = {{"activeBorder", "activeBackground"}, {"inactiveBorder", "inactiveBackground"}};
    for (int row = 0; row < 2; ++row) {
        grid->addWidget(new QLabel(row == 0 ? tr("Active side (SOURCE)") : tr("Other side")), row + 1, 0);
        for (int col = 0; col < 2; ++col) {
            auto* b = new QToolButton;
            const QString key = QLatin1String(keys[row][col]);
            b->setObjectName(QStringLiteral("pathColor_") + key);
            b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            b->setMinimumWidth(130);
            b->setProperty("active", row == 0);
            b->setProperty("background", col == 1);
            connect(b, &QToolButton::clicked, this, [this, b] {
                const bool active = b->property("active").toBool(), back = b->property("background").toBool();
                const QString cur = b->property("color").toString();
                const QColor start = cur.isEmpty() ? FilePane::pathColor(active, back) : QColor::fromString(cur);
                const QColor c = QColorDialog::getColor(start, this, tr("Path Field Colour"));
                if (!c.isValid()) return;
                b->setProperty("color", c.name());
                refreshPathPreview();
            });
            auto* reset = new QToolButton;
            reset->setText(tr("System"));
            reset->setToolTip(tr("Use the system colours"));
            reset->setObjectName(QStringLiteral("pathColorReset_") + key);
            connect(reset, &QToolButton::clicked, this, [this, b] {
                b->setProperty("color", QString());
                refreshPathPreview();
            });
            auto* cell = new QHBoxLayout;
            cell->addWidget(b);
            cell->addWidget(reset);
            grid->addLayout(cell, row + 1, col + 1);
            m_pathColorButtons.insert(key, b);
        }
    }
    grid->setColumnStretch(3, 1);
    auto* previewBox = new QGroupBox(tr("Preview"));
    auto* pl = new QHBoxLayout(previewBox);
    for (int i = 0; i < 2; ++i) {
        m_pathPreview[i] = new QLineEdit(QDir::toNativeSeparators(i == 0 ? QDir::homePath() : QDir::tempPath()));
        m_pathPreview[i]->setReadOnly(true);
        m_pathPreview[i]->setObjectName(i == 0 ? "pathPreviewActive" : "pathPreviewOther");
        pl->addWidget(m_pathPreview[i]);
    }
    outer->addWidget(previewBox);
    m_pathButtonsInner = new QCheckBox(tr("Right side: the buttons beside the path field on its left, towards the left side"));
    m_pathButtonsInner->setObjectName("pathButtonsInner");
    m_pathButtonsInner->setToolTip(tr("\"Same Folder in the Other Pane\" and \"Swap Panes\" are on the right of every path "
                                      "field; with this, the right side has them on the left, between the two sides."));
    outer->addWidget(m_pathButtonsInner);
    outer->addStretch(1);
    return w;
}

// The row colour button shows its colour, or the automatic one in parentheses
void PreferencesDialog::refreshAltColor()
{
    const QString own = m_altColor->property("color").toString();
    QColor shown = own.isEmpty() ? FileView::rowColor(palette()) : QColor::fromString(own);
    shown.setAlpha(255);   // the swatch without the backdrop's transparency
    QPixmap pm(16, 16);
    pm.fill(shown);
    m_altColor->setIcon(QIcon(pm));
    m_altColor->setText(own.isEmpty() ? tr("Automatic (%1)").arg(shown.name()) : own);
}

void PreferencesDialog::refreshPathPreview()
{
    // the buttons show their colour (or the system's, in parentheses); the preview uses them
    auto value = [this](const char* key, bool active, bool back) {
        const QString own = m_pathColorButtons.value(QLatin1String(key))->property("color").toString();
        return own.isEmpty() ? FilePane::pathColor(active, back) : QColor::fromString(own);
    };
    for (auto it = m_pathColorButtons.cbegin(); it != m_pathColorButtons.cend(); ++it) {
        QToolButton* b = it.value();
        const QString own = b->property("color").toString();
        const QColor shown = value(it.key().toLatin1().constData(), b->property("active").toBool(), b->property("background").toBool());
        QPixmap pm(16, 16);
        pm.fill(shown);
        b->setIcon(QIcon(pm));
        b->setText(own.isEmpty() ? tr("System (%1)").arg(shown.name()) : own);
    }
    for (int i = 0; i < 2; ++i) {
        const bool active = i == 0;
        const QColor border = value(active ? "activeBorder" : "inactiveBorder", active, false);
        const QColor back = value(active ? "activeBackground" : "inactiveBackground", active, true);
        m_pathPreview[i]->setStyleSheet(QStringLiteral("QLineEdit{border:2px solid %1;padding:2px;background:%2;}")
                                            .arg(border.name(QColor::HexArgb), back.name(QColor::HexArgb)));
    }
}

QWidget* PreferencesDialog::buildBackdropsPage()
{
    auto* w = new QWidget;
    auto* outer = new QVBoxLayout(w);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("A picture behind the file displays and one behind the window window (around the "
                               "toolbars, tabs and panes). It stays in place while the list scrolls. A low opacity "
                               "keeps file names easy to read."));
    info->setWordWrap(true);
    outer->addWidget(info);
    const QString names[2] = {QStringLiteral("files"), QStringLiteral("window")};
    const QString titles[2] = {tr("File displays"), tr("Window window")};
    QString filter;
    {
        QStringList pats;
        for (const QByteArray& f : QImageReader::supportedImageFormats()) pats << QStringLiteral("*.") + QString::fromLatin1(f);
        filter = tr("Pictures (%1)").arg(pats.join(' ')) + QStringLiteral(";;") + tr("All files (*)");
    }
    for (int i = 0; i < 2; ++i) {
        auto* box = new QGroupBox(titles[i]);
        box->setObjectName(QStringLiteral("backdropBox_") + names[i]);
        auto* row = new QHBoxLayout(box);
        auto* form = new QFormLayout;
        row->addLayout(form, 1);
        BackdropUi& ui = m_backdrop[i];
        ui.image = new QLineEdit;
        ui.image->setObjectName(QStringLiteral("backdropImage_") + names[i]);
        ui.image->setPlaceholderText(tr("none"));
        ui.image->setClearButtonEnabled(true);
        auto* browse = new QToolButton;
        browse->setObjectName(QStringLiteral("backdropBrowse_") + names[i]);
        browse->setText(QStringLiteral("..."));
        browse->setToolTip(tr("Choose a picture"));
        auto* imageRow = new QHBoxLayout;
        imageRow->addWidget(ui.image, 1);
        imageRow->addWidget(browse);
        form->addRow(tr("Picture"), imageRow);
        ui.mode = new QComboBox;
        ui.mode->setObjectName(QStringLiteral("backdropMode_") + names[i]);
        for (const QString& m : Backdrop::modes()) ui.mode->addItem(Backdrop::modeTitle(m), m);
        form->addRow(tr("Placement"), ui.mode);
        ui.opacity = new QSpinBox;
        ui.opacity->setObjectName(QStringLiteral("backdropOpacity_") + names[i]);
        ui.opacity->setRange(5, 100);
        ui.opacity->setSingleStep(5);
        ui.opacity->setSuffix(QStringLiteral(" %"));
        form->addRow(tr("Opacity"), ui.opacity);
        ui.preview = new QLabel;
        ui.preview->setObjectName(QStringLiteral("backdropPreview_") + names[i]);
        ui.preview->setFixedSize(192, 120);
        ui.preview->setAlignment(Qt::AlignCenter);
        ui.preview->setFrameShape(QFrame::StyledPanel);
        row->addWidget(ui.preview, 0, Qt::AlignTop);
        outer->addWidget(box);

        connect(browse, &QToolButton::clicked, this, [this, i, filter] {
            const QString cur = m_backdrop[i].image->text().trimmed();
            const QString f = QFileDialog::getOpenFileName(this, tr("Backdrop picture"),
                                                           cur.isEmpty() ? QDir::homePath() : QFileInfo(cur).absolutePath(), filter);
            if (!f.isEmpty()) m_backdrop[i].image->setText(QDir::toNativeSeparators(f));
        });
        connect(ui.image, &QLineEdit::textChanged, this, [this, i] { refreshBackdropPreview(i); });
        connect(ui.mode, &QComboBox::currentIndexChanged, this, [this, i] { refreshBackdropPreview(i); });
        connect(ui.opacity, &QSpinBox::valueChanged, this, [this, i] { refreshBackdropPreview(i); });
    }
    outer->addStretch(1);
    return w;
}

Backdrop::Spec PreferencesDialog::backdropFromUi(int which) const
{
    const BackdropUi& ui = m_backdrop[which];
    Backdrop::Spec s;
    s.image = QDir::fromNativeSeparators(ui.image->text().trimmed());
    s.mode = ui.mode->currentData().toString();
    s.opacity = ui.opacity->value();
    return s;
}

// A small sample: the picture as placed, with a few lines of text over it for the file displays
void PreferencesDialog::refreshBackdropPreview(int which)
{
    const BackdropUi& ui = m_backdrop[which];
    if (!ui.preview) return;
    const Backdrop::Spec s = backdropFromUi(which);
    const qreal dpr = ui.preview->devicePixelRatioF();
    QPixmap pm(ui.preview->size() * dpr);
    pm.setDevicePixelRatio(dpr);
    const QRect area(QPoint(0, 0), ui.preview->size());
    QPainter p(&pm);
    const bool shown = Backdrop::paint(p, area, s, palette().color(which == 0 ? QPalette::Base : QPalette::Window));
    if (which == 0) {
        p.setPen(palette().color(QPalette::Text));
        const int h = fontMetrics().height() + 2;
        const QStringList sample{tr("Documents"), tr("Pictures"), QStringLiteral("notes.txt"), QStringLiteral("report.pdf")};
        for (int r = 0; r < sample.size(); ++r) p.drawText(QRect(8, 6 + r * h, area.width() - 16, h), Qt::AlignVCenter, sample[r]);
    }
    p.end();
    ui.preview->setPixmap(pm);
    const bool missing = s.isOn() && !shown;
    ui.preview->setToolTip(missing ? tr("The picture cannot be read") : QString());
    ui.image->setStyleSheet(missing ? QStringLiteral("QLineEdit{color:#c62828;}") : QString());
    ui.mode->setEnabled(s.isOn());
    ui.opacity->setEnabled(s.isOn());
}

QWidget* PreferencesDialog::buildAliasesPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Short names for folders. Type an alias into the path field (Ctrl+L) instead of the "
                               "whole path: \"docs\", \"docs/2024\" or \"/docs\". While you type, the matching "
                               "alias, file or folder is shown in gray; Tab takes it, Up and Down show the other "
                               "matches. A path may start with ~ (your home folder), be an sftp:// address, or name a Windows "
                               "folder as Explorer does: shell:Downloads, shell:Documents, shell:Local AppData. Those "
                               "are looked up each time, so they follow a folder that was moved."));
    info->setWordWrap(true);
    lay->addWidget(info);
    m_aliasTable = new QTableWidget(0, 2);
    m_aliasTable->setObjectName("aliasTable");
    m_aliasTable->setHorizontalHeaderLabels({tr("Alias"), tr("Path")});
    m_aliasTable->horizontalHeader()->setStretchLastSection(true);
    m_aliasTable->verticalHeader()->hide();
    m_aliasTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_aliasTable->setColumnWidth(0, 140);
    lay->addWidget(m_aliasTable, 1);

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(tr("Add"));
    add->setObjectName("aliasAdd");
    auto* browse = new QPushButton(tr("Choose Folder..."));
    browse->setObjectName("aliasBrowse");
    auto* del = new QPushButton(tr("Remove"));
    del->setObjectName("aliasRemove");
    auto* defaults = new QPushButton(tr("Default Aliases"));
    defaults->setObjectName("aliasDefaults");
    row->addWidget(add);
    row->addWidget(browse);
    row->addWidget(del);
    row->addStretch(1);
    row->addWidget(defaults);
    lay->addLayout(row);
    connect(add, &QPushButton::clicked, this, [this] {
        addAliasRow(QString(), QString());
        const int r = m_aliasTable->rowCount() - 1;
        m_aliasTable->setCurrentCell(r, 0);
        m_aliasTable->editItem(m_aliasTable->item(r, 0));
    });
    connect(browse, &QPushButton::clicked, this, [this] {
        int r = m_aliasTable->currentRow();
        const QString start = r >= 0 && m_aliasTable->item(r, 1)
            ? PathAliases::expandTarget(QDir::fromNativeSeparators(m_aliasTable->item(r, 1)->text())) : QDir::homePath();
        const QString dir = QFileDialog::getExistingDirectory(this, tr("Folder for the alias"), start);
        if (dir.isEmpty()) return;
        if (r < 0) {   // nothing chosen: a new alias named after the folder
            addAliasRow(QFileInfo(dir).fileName().toLower(), QString());
            r = m_aliasTable->rowCount() - 1;
        }
        m_aliasTable->item(r, 1)->setText(QDir::toNativeSeparators(dir));
    });
    connect(del, &QPushButton::clicked, this, [this] {
        QList<int> rows;
        for (const QModelIndex& i : m_aliasTable->selectionModel()->selectedRows()) rows << i.row();
        if (rows.isEmpty() && m_aliasTable->currentRow() >= 0) rows << m_aliasTable->currentRow();
        std::sort(rows.begin(), rows.end(), std::greater<int>());
        for (int r : rows) m_aliasTable->removeRow(r);
    });
    connect(defaults, &QPushButton::clicked, this, [this] {
        m_aliasTable->setRowCount(0);
        for (const C::PathAlias& p : C::defaultPathAliases()) addAliasRow(p.name, p.path, p.enabled);
    });
    return w;
}

// A path alias on or off (off: kept, but the path field does not know it): in expert mode a check box in
// front, else kept in kAliasOn and the row grey
static constexpr int kAliasOn = Qt::UserRole + 20;
static bool aliasOn(const QTableWidgetItem* it)
{
    return (it->flags() & Qt::ItemIsUserCheckable) ? it->checkState() == Qt::Checked : it->data(kAliasOn).toBool();
}
static void showAliasOn(QTableWidget* t, int row, bool on, bool expert)
{
    QTableWidgetItem* it = t->item(row, 0);
    if (!it) return;
    QSignalBlocker block(t);
    it->setData(kAliasOn, on);
    if (expert) {
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        it->setToolTip(QCoreApplication::translate("PreferencesDialog", "Uncheck to switch the alias off without deleting it"));
    } else {
        it->setFlags(it->flags() & ~Qt::ItemIsUserCheckable);
        it->setData(Qt::CheckStateRole, QVariant());
        it->setToolTip(on ? QString() : QCoreApplication::translate("PreferencesDialog", "Off: the path field does not know this alias"));
    }
    const QColor grey = t->palette().color(QPalette::Disabled, QPalette::Text);
    for (int c = 0; c < t->columnCount(); ++c)
        if (QTableWidgetItem* cell = t->item(row, c)) cell->setForeground(on || expert ? QBrush() : QBrush(grey));
}

void PreferencesDialog::addAliasRow(const QString& name, const QString& path, bool enabled)
{
    const int r = m_aliasTable->rowCount();
    m_aliasTable->insertRow(r);
    m_aliasTable->setItem(r, 0, new QTableWidgetItem(name));
    m_aliasTable->setItem(r, 1, new QTableWidgetItem(Vfs::shownPath(path)));
    showAliasOn(m_aliasTable, r, enabled, expertShown());
}

static void showTypeOn(QListWidgetItem* li, bool on, bool expert);   // below, with the file types

bool PreferencesDialog::expertShown() const { return m_expertMode ? m_expertMode->isChecked() : DisplayConfig::expert(); }

void PreferencesDialog::showSwitches()
{
    const bool expert = expertShown();
    for (int r = 0; r < m_aliasTable->rowCount(); ++r)
        if (const QTableWidgetItem* it = m_aliasTable->item(r, 0)) showAliasOn(m_aliasTable, r, aliasOn(it), expert);
    for (int r = 0; r < m_typeList->count() && r < m_types.size(); ++r) showTypeOn(m_typeList->item(r), m_types[r].enabled, expert);
}

void PreferencesDialog::refreshDragPreview()
{
    if (!m_dragPreview) return;
    m_dragOpacityText->setText(QStringLiteral("%1 %").arg(m_dragOpacity->value()));
    // drawn with the page's settings, without changing the ones in use
    const QString oldMode = DragImage::mode();
    const int oldOpacity = DragImage::opacity();
    DragImage::setStyle(m_dragImage->currentData().toString(), m_dragOpacity->value());
    QModelIndexList items;
    for (int r = 0; r < m_dragSample->count(); ++r)
        if (m_dragSample->item(r)->isSelected()) items << m_dragSample->model()->index(r, 0);
    QPoint hot;
    const QPixmap pm = m_dragSample->isVisible() || m_dragImage->currentData() != "rows"
                           ? DragImage::make(m_dragSample, items, QPoint(20, 10), &hot) : QPixmap();
    DragImage::setStyle(oldMode, oldOpacity);
    m_dragPreview->setPixmap(pm);
    if (pm.isNull()) m_dragPreview->setText(items.isEmpty() ? tr("(select items in the sample)") : tr("(no picture)"));
}

void PreferencesDialog::addArchiveRow(const QString& ext, const QString& library)
{
    const int r = m_archiveTable->rowCount();
    m_archiveTable->insertRow(r);
    m_archiveTable->setItem(r, 0, new QTableWidgetItem(ext));
    auto* combo = new QComboBox;
    combo->setObjectName("archiveLibrary");
    for (const QString& id : Archive::libraryIds()) combo->addItem(Archive::libraryName(id), id);
    combo->setCurrentIndex(qMax(0, combo->findData(library)));
    m_archiveTable->setCellWidget(r, 1, combo);
    // the library is also a text of the row, for the search
    auto* hidden = new QTableWidgetItem(Archive::libraryName(library));
    m_archiveTable->setItem(r, 1, hidden);
    connect(combo, &QComboBox::currentIndexChanged, this, [this, combo] {
        for (int i = 0; i < m_archiveTable->rowCount(); ++i)
            if (m_archiveTable->cellWidget(i, 1) == combo) m_archiveTable->item(i, 1)->setText(combo->currentText());
    });
}

void PreferencesDialog::refreshArchiveStatus()
{
    for (const QString& id : Archive::libraryIds()) {
        const Archive::Library lib = Archive::library(id);
        QLabel* l = m_archiveStatus.value(id);
        if (!l) continue;
        l->setText(lib.available ? tr("<small>Loaded %1 %2 from %3</small>").arg(lib.name, lib.version, lib.path.toHtmlEscaped())
                                 : tr("<small><font color=\"#a33\">Not available: %1</font></small>").arg(lib.error.toHtmlEscaped()));
    }
}

void PreferencesDialog::fillActionCombo(QComboBox* box)
{
    box->addItem(tr("(Do nothing)"), QString());
    // The useful ones first, then every other command (anything can be bound).
    const QStringList preferred{Cmd::ItemOpen, Cmd::ItemOpenInNewTab, Cmd::ItemOpenInNewWindow, Cmd::ItemOpenInDest,
                                Cmd::ItemToggleExpand, Cmd::NavUp, Cmd::NavBack, Cmd::NavForward, Cmd::TabNew, Cmd::TabClose,
                                Cmd::WindowNew, Cmd::LayoutToggleDual};
    auto& reg = CommandRegistry::instance();
    for (const QString& id : preferred)
        if (const Command* c = reg.find(id)) box->addItem(QStringLiteral("%1  (%2)").arg(c->text, id), id);
    box->insertSeparator(box->count());
    for (const Command* c : reg.all())
        if (!preferred.contains(c->id)) box->addItem(QStringLiteral("%1  (%2)").arg(c->text, c->id), c->id);
}

QWidget* PreferencesDialog::buildMousePage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("What each mouse button does, depending on what you click. Any command can be "
                               "used. Enter on the keyboard does the same as a double-click on the focused item. "
                               "When nothing is set, the button keeps its normal behaviour."));
    info->setWordWrap(true);
    lay->addWidget(info);
    auto* selForm = new QFormLayout;
    m_selectBy = new QComboBox;
    m_selectBy->setObjectName("selectBy");
    m_selectBy->addItem(tr("Clicking anywhere in its row"), false);
    m_selectBy->addItem(tr("Clicking its name only (the rest of the row is empty space)"), true);
    selForm->addRow(tr("Select a file by"), m_selectBy);
    m_selectFolderLeft = new QCheckBox(tr("Going up selects the folder you came from"));
    m_selectFolderLeft->setObjectName("selectFolderLeft");
    m_selectFolderLeft->setToolTip(tr("When a folder above the one shown opens (Up, Backspace, Back, a click in "
                                      "the path bar), the subfolder you came out of is the selected item"));
    selForm->addRow(QString(), m_selectFolderLeft);
    lay->addLayout(selForm);
    auto* targets = new QTabWidget;
    targets->setObjectName("mouseTargets");
    const QStringList targetTitles{tr("Folder"), tr("File"), tr("Empty Space"), tr("Tab")};
    const QStringList buttonTitles{tr("Double-click"), tr("Middle button"), tr("Right button"),
                                   tr("Back button"), tr("Forward button")};
    const QStringList ts = C::mouseTargets(), bs = C::mouseButtons();
    for (int t = 0; t < ts.size(); ++t) {
        auto* page = new QWidget;
        auto* form = new QFormLayout(page);
        for (int b = 0; b < bs.size(); ++b) {
            auto* box = new QComboBox;
            const QString key = ts[t] + '.' + bs[b];
            box->setObjectName("mouse." + key);
            fillActionCombo(box);
            m_mouseBoxes.insert(key, box);
            form->addRow(buttonTitles[b], box);
        }
        targets->addTab(page, targetTitles[t]);
    }
    lay->addWidget(targets);
    lay->addStretch(1);
    return w;
}

// Filters: hidden files and the filter bar.
QWidget* PreferencesDialog::buildFilterPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);

    auto* hidden = new QGroupBox(tr("Hidden Files"));
    auto* hl = new QVBoxLayout(hidden);
    m_showHidden = new QCheckBox(tr("Show hidden files and folders"));
    m_showHidden->setObjectName("showHidden");
    hl->addWidget(m_showHidden);
    auto* hInfo = new QLabel(tr("Applies to all windows when saved, and to every new window. The command "
                                "\u201cShow Hidden Files\u201d (View menu, Ctrl+H) still switches it for one window; "
                                "it can be put on a toolbar or a key in Customize Toolbars."));
    hInfo->setWordWrap(true);
    hl->addWidget(hInfo);
    lay->addWidget(hidden);

    auto* bar = new QGroupBox(tr("Filter Bar"));
    auto* form = new QFormLayout(bar);
    auto* info = new QLabel(tr("Typing the key below in a file display opens the filter bar above the status bar. "
                               "The list shows only the entries whose names contain what you type; with * or ? "
                               "it is a pattern for the whole name (e.g. *.txt). Esc clears and closes it, Enter or "
                               "Down returns to the list and keeps the filter. Each pane has its own filter."));
    info->setWordWrap(true);
    form->addRow(info);
    m_filterKey = new QLineEdit;
    m_filterKey->setObjectName("filterKey");
    m_filterKey->setMaxLength(1);
    m_filterKey->setMaximumWidth(40);
    m_filterKey->setPlaceholderText(tr("off"));
    form->addRow(tr("Key that opens the filter"), m_filterKey);
    m_filterFolders = new QCheckBox(tr("Hide folders whose names do not match"));
    m_filterFolders->setObjectName("filterFolders");
    form->addRow(QString(), m_filterFolders);
    m_filterCloseOnAction = new QCheckBox(tr("Clear the filter when a file or folder is opened"));
    m_filterCloseOnAction->setObjectName("filterCloseOnAction");
    m_filterCloseOnAction->setToolTip(tr("After the action of a file or folder (double-click, Enter, middle button, ...) "
                                         "the filter bar closes and the list shows everything again"));
    form->addRow(QString(), m_filterCloseOnAction);
    lay->addWidget(bar);
    lay->addStretch(1);
    return w;
}

QWidget* PreferencesDialog::buildTitlePage()
{
    auto* w = new QWidget;
    auto* form = new QFormLayout(w);
    form->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("The title of every window window. Codes in braces are replaced and follow the "
                               "folder you are in:<br>"
                               "<tt>{dir}</tt> folder path &nbsp; <tt>{name}</tt> folder name &nbsp; "
                               "<tt>{tab}</tt> number of the current tab &nbsp; <tt>{tabs}</tt> number of tabs<br>"
                               "<tt>{files}</tt> / <tt>{folders}</tt> entries shown &nbsp; "
                               "<tt>{dest}</tt> destination folder<br>"
                               "Every status bar code works here too (styles and icons are left out)."));
    info->setWordWrap(true);
    form->addRow(info);
    m_title = new QLineEdit;
    m_title->setObjectName("windowTitle");
    m_title->setPlaceholderText(QStringLiteral("{dir} - My free text"));
    form->addRow(tr("Title"), m_title);
    m_titlePreview = new QLabel;
    m_titlePreview->setObjectName("titlePreview");
    m_titlePreview->setTextFormat(Qt::PlainText);
    form->addRow(tr("Preview"), m_titlePreview);
    connect(m_title, &QLineEdit::textChanged, this, [this](const QString& t) {
        auto* l = qobject_cast<Window*>(parentWidget());
        m_titlePreview->setText(l ? l->expandTitle(t) : t);
    });
    return w;
}

// Status bar definition: each line is a section, codes in braces, a Codes menu to
// insert them and a live preview with the values of the window the dialog was opened from.
QWidget* PreferencesDialog::buildStatusBarPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Each line is one section of the status bar. Codes in braces are replaced by their "
                               "values, <tt>&lt;b&gt;</tt> <tt>&lt;i&gt;</tt> <tt>&lt;u&gt;</tt> and "
                               "<tt>&lt;#RRGGBB&gt;...&lt;/#&gt;</tt> style the text. "
                               "<tt>{h!}</tt> hides a section whose value is zero, <tt>{rpad}</tt> pushes the "
                               "sections after it to the right."));
    info->setWordWrap(true);
    lay->addWidget(info);

    m_statusDef = new QPlainTextEdit;
    m_statusDef->setObjectName("statusDefinition");
    m_statusDef->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_statusDef->setLineWrapMode(QPlainTextEdit::NoWrap);
    lay->addWidget(m_statusDef, 1);

    auto* buttons = new QHBoxLayout;
    auto* codes = new QToolButton;
    codes->setObjectName("statusCodes");
    codes->setText(tr("Codes"));
    codes->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(codes);
    for (const auto& group : StatusCodes::catalogue()) {
        QMenu* sub = menu->addMenu(group.first);
        for (const auto& code : group.second) {
            QAction* a = sub->addAction(QStringLiteral("%1\t%2").arg(code.first, code.second));
            a->setData(code.first);
            a->setObjectName(code.first);
        }
    }
    connect(menu, &QMenu::triggered, this, [this](QAction* a) {
        const QString code = a->data().toString();
        QTextCursor c = m_statusDef->textCursor();
        // style pairs: wrap the selection, or put the cursor between the tags
        const int mid = code.indexOf(QStringLiteral("></")) + 1;
        if (code.startsWith('<') && mid > 0) {
            const QString sel = c.selectedText();
            c.insertText(code.left(mid) + sel + code.mid(mid));
            if (sel.isEmpty()) c.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, int(code.size() - mid));
        } else {
            c.insertText(code);
        }
        m_statusDef->setTextCursor(c);
        m_statusDef->setFocus();
    });
    codes->setMenu(menu);
    buttons->addWidget(codes);
    auto* reset = new QPushButton(tr("Reset to Default"));
    reset->setObjectName("statusReset");
    connect(reset, &QPushButton::clicked, this, [this] { m_statusDef->setPlainText(StatusCodes::defaultDefinition()); });
    buttons->addWidget(reset);
    buttons->addStretch(1);
    lay->addLayout(buttons);

    lay->addWidget(new QLabel(tr("Preview")));
    // the window's own status bar (StatusBarWidget::makeBar), as wide as a side of the window when it fits
    QStatusBar* bar = StatusBarWidget::makeBar(w, &m_statusPreview);
    m_statusPreview->setObjectName("statusPreview");
    if (auto* l = qobject_cast<Window*>(parentWidget()); l && l->statusSections())
        bar->setMaximumWidth(l->statusSections()->parentWidget()->width());
    lay->addWidget(bar);   // no alignment: as wide as allowed, from the left

    connect(m_statusDef, &QPlainTextEdit::textChanged, this, &PreferencesDialog::refreshStatusPreview);
    connect(m_pages, &QStackedWidget::currentChanged, this, &PreferencesDialog::refreshStatusPreview);   // fresh values
    connect(m_pages, &QStackedWidget::currentChanged, this, [this] { QTimer::singleShot(0, this, &PreferencesDialog::refreshDragPreview); });
    return w;
}

static const char* kInherit = "@inherit";

// A file type on or off (off = kept, but no file counts as this type): a check box in expert mode, else
// grey when off
static void showTypeOn(QListWidgetItem* li, bool on, bool expert)
{
    if (!li) return;
    QSignalBlocker block(li->listWidget());
    if (expert) {
        li->setFlags(li->flags() | Qt::ItemIsUserCheckable);
        li->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        li->setToolTip(QCoreApplication::translate("PreferencesDialog", "Uncheck to switch the type off without deleting it"));
    } else {
        li->setFlags(li->flags() & ~Qt::ItemIsUserCheckable);
        li->setData(Qt::CheckStateRole, QVariant());
        li->setToolTip(on ? QString() : QCoreApplication::translate("PreferencesDialog", "Off: no file counts as this type"));
    }
    li->setForeground(on || expert || !li->listWidget() ? QBrush()
                      : QBrush(li->listWidget()->palette().color(QPalette::Disabled, QPalette::Text)));
}

// File types: patterns plus an action per mouse button that replaces the general file action.
QWidget* PreferencesDialog::buildFileTypesPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Files whose names match a type's patterns get that type's actions; buttons left at "
                               "\u201cLike other files\u201d use the Mouse page. The first matching type wins. "
                               "\u201cRun Program\u201d takes arguments like "
                               "<tt>{\"program\": \"notepad.exe\", \"arguments\": [\"{path}\"]}</tt> "
                               "({path} {name} {stem} {ext} {dir} {dest} {paths})."));
    info->setWordWrap(true);
    lay->addWidget(info);
    auto* row = new QHBoxLayout;
    lay->addLayout(row, 1);

    auto* left = new QVBoxLayout;
    m_typeList = new QListWidget;
    m_typeList->setObjectName("fileTypeList");
    left->addWidget(m_typeList, 1);
    auto* lb = new QHBoxLayout;
    auto* add = new QPushButton(tr("New"));
    add->setObjectName("fileTypeNew");
    auto* del = new QPushButton(tr("Delete"));
    del->setObjectName("fileTypeDelete");
    lb->addWidget(add);
    lb->addWidget(del);
    left->addLayout(lb);
    row->addLayout(left, 1);

    m_typeEditor = new QWidget;
    auto* form = new QFormLayout(m_typeEditor);
    form->setContentsMargins(0, 0, 0, 0);
    m_typeName = new QLineEdit;
    m_typeName->setObjectName("fileTypeName");
    m_typePatterns = new QLineEdit;
    m_typePatterns->setObjectName("fileTypePatterns");
    m_typePatterns->setPlaceholderText(QStringLiteral("*.txt; *.md; readme*"));
    form->addRow(tr("Name"), m_typeName);
    form->addRow(tr("Patterns"), m_typePatterns);
    const QStringList buttons = C::mouseButtons();
    const QStringList titles{tr("Double-click"), tr("Middle button"), tr("Right button"), tr("Back button"), tr("Forward button")};
    for (int b = 0; b < buttons.size(); ++b) {
        auto* box = new QComboBox;
        box->setObjectName("fileType." + buttons[b]);
        box->addItem(tr("(Like other files)"), QString::fromLatin1(kInherit));
        fillActionCombo(box);
        auto* args = new QLineEdit;
        args->setObjectName("fileType." + buttons[b] + ".args");
        args->setPlaceholderText(tr("value after the command"));
        args->setToolTip(tr("What follows the command, as in a toolbar button: a folder for Go To (D:\\Projects),\n"
                            "a program and its arguments for Run Program (notepad.exe {path}), NAME=value for the rest."));
        auto* cell = new QHBoxLayout;
        cell->addWidget(box, 3);
        cell->addWidget(args, 2);
        form->addRow(titles.value(b, buttons[b]), cell);
        m_typeBoxes.insert(buttons[b], box);
        m_typeArgs.insert(buttons[b], args);
        connect(box, &QComboBox::currentIndexChanged, this, &PreferencesDialog::storeFileType);
        connect(args, &QLineEdit::textChanged, this, &PreferencesDialog::storeFileType);
    }
    row->addWidget(m_typeEditor, 3);

    connect(m_typeName, &QLineEdit::textChanged, this, &PreferencesDialog::storeFileType);
    connect(m_typePatterns, &QLineEdit::textChanged, this, &PreferencesDialog::storeFileType);
    connect(m_typeList, &QListWidget::currentRowChanged, this, &PreferencesDialog::showFileType);
    connect(m_typeList, &QListWidget::itemChanged, this, [this](QListWidgetItem* li) {   // the check box: on / off
        if (!(li->flags() & Qt::ItemIsUserCheckable)) return;   // no check box (not in expert mode)
        const int r = m_typeList->row(li);
        if (r >= 0 && r < m_types.size()) m_types[r].enabled = li->checkState() == Qt::Checked;
    });
    connect(add, &QPushButton::clicked, this, [this] {
        C::FileType t;
        t.name = tr("New Type");
        t.patterns = {QStringLiteral("*.txt")};
        m_types << t;
        m_typeList->addItem(t.name);
        showTypeOn(m_typeList->item(m_typeList->count() - 1), true, expertShown());
        m_typeList->setCurrentRow(m_typeList->count() - 1);
        m_typeName->setFocus();
        m_typeName->selectAll();
    });
    connect(del, &QPushButton::clicked, this, [this] {
        const int r = m_typeList->currentRow();
        if (r < 0 || r >= m_types.size()) return;
        m_typeRow = -1;   // nothing to store for the removed row
        m_types.removeAt(r);
        delete m_typeList->takeItem(r);
        showFileType(m_typeList->currentRow());
    });
    showFileType(-1);
    return w;
}

void PreferencesDialog::showFileType(int row)
{
    m_typeLoading = true;
    m_typeRow = row;
    const bool valid = row >= 0 && row < m_types.size();
    m_typeEditor->setEnabled(valid);
    const C::FileType t = valid ? m_types[row] : C::FileType{};
    m_typeName->setText(t.name);
    m_typePatterns->setText(t.patterns.join(QStringLiteral("; ")));
    for (auto it = m_typeBoxes.cbegin(); it != m_typeBoxes.cend(); ++it) {
        QLineEdit* args = m_typeArgs.value(it.key());
        if (!t.mouse.contains(it.key())) {
            it.value()->setCurrentIndex(0);
            args->clear();
        } else {
            const C::Action a = t.mouse.value(it.key());
            setAction(it.value(), a);
            // the arguments as they would follow the command on a toolbar button ("D:\Projects")
            const QString line = CommandRegistry::formatLine(a.command, a.args);
            args->setText(line.startsWith(a.command + u' ') ? line.mid(a.command.size() + 1) : QString());
        }
        args->setStyleSheet(QString());
    }
    m_typeLoading = false;
}

void PreferencesDialog::storeFileType()
{
    if (m_typeLoading || m_typeRow < 0 || m_typeRow >= m_types.size()) return;
    C::FileType& t = m_types[m_typeRow];
    t.name = m_typeName->text();
    t.patterns = DisplayConfig::splitPatterns(m_typePatterns->text());
    for (auto it = m_typeBoxes.cbegin(); it != m_typeBoxes.cend(); ++it) {
        const QString cmd = it.value()->currentData().toString();
        QLineEdit* argsEdit = m_typeArgs.value(it.key());
        argsEdit->setEnabled(cmd != QLatin1String(kInherit) && !cmd.isEmpty());
        if (cmd == QLatin1String(kInherit)) { t.mouse.remove(it.key()); continue; }
        C::Action a{cmd, {}};
        const QString text = argsEdit->text().trimmed();
        const QString example = CommandRegistry::argumentExample(cmd);
        argsEdit->setPlaceholderText(example.startsWith(cmd + u' ') ? tr("e.g. %1").arg(example.mid(cmd.size() + 1))
                                                                    : tr("value after the command"));
        if (!text.isEmpty() && !cmd.isEmpty()) {
            QString id;
            if (!CommandRegistry::parseLine(cmd + u' ' + text, &id, &a.args) || id != cmd) a.args.clear();
        }
        t.mouse[it.key()] = a;
    }
    if (QListWidgetItem* li = m_typeList->item(m_typeRow)) li->setText(t.name.isEmpty() ? tr("(unnamed)") : t.name);
}

void PreferencesDialog::refreshStatusPreview()
{
    StatusInfo in;
    if (auto* l = qobject_cast<Window*>(parentWidget())) in = l->statusInfo();
    else { in.totFiles = 12; in.totDirs = 3; in.totBytes = 123456789; in.windowState = tr("SOURCE"); }   // sample values
    m_statusPreview->setDefinition(m_statusDef->toPlainText());
    m_statusPreview->setInfo(in);
}

QWidget* PreferencesDialog::buildToolbarsPage()
{
    auto* w = new QWidget;
    auto* lay = new QVBoxLayout(w);
    lay->setContentsMargins(0, 0, 0, 0);
    auto* info = new QLabel(tr("Menus, button bars and the drive bar are all toolbars. Each one is stored in its own "
                               "file (toolbar_menus.json, toolbar_buttons.json, toolbar_drive.json); "
                               "<tt>setup.json</tt> lists which of them a window has, where, and whether "
                               "they are shown. Folder:<br><tt>%1</tt>").arg(ToolbarBuilder::configDir().toHtmlEscaped()));
    info->setWordWrap(true);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(info);
    auto* btn = new QPushButton(tr("Customize Toolbars..."));
    btn->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(btn, &QPushButton::clicked, this, [this] {
        if (auto* l = qobject_cast<Window*>(parentWidget())) l->openToolbarEditor();
    });
    lay->addWidget(btn);
    m_menuHover = new QCheckBox(tr("Menus: once a menu is open, pointing at another menu title opens that menu"));
    m_menuHover->setObjectName("menuHover");
    m_menuHover->setToolTip(tr("Like a menu bar. Left / Right arrow keys always move to the neighbouring menu."));
    m_lockToolbars = new QCheckBox(tr("Lock toolbars (no grips: toolbars cannot be dragged, moved or undocked)"));
    m_lockToolbars->setObjectName("lockToolbars");
    m_lockToolbars->setToolTip(tr("Also in the Settings menu and in the right-click menu of the toolbars. Unlock to rearrange them."));
    lay->addSpacing(8);
    lay->addWidget(m_lockToolbars);
    lay->addWidget(m_menuHover);
    m_driveLabelChars = new QSpinBox;
    m_driveLabelChars->setObjectName("driveLabelChars");
    m_driveLabelChars->setRange(0, 200);
    m_driveLabelChars->setSpecialValueText(tr("no limit"));
    m_driveLabelChars->setSuffix(tr(" characters"));
    m_driveLabelChars->setToolTip(tr("A longer name of a drive is cut, ending in \"\u2026\"; its tool tip has the whole name. "
                                     "0: never cut."));
    auto* driveRow = new QHBoxLayout;
    driveRow->addWidget(new QLabel(tr("Drive buttons: longest name")));
    driveRow->addWidget(m_driveLabelChars);
    driveRow->addStretch(1);
    lay->addLayout(driveRow);
    lay->addStretch(1);
    return w;
}

// ------------------------------------------------------------------ data

void PreferencesDialog::setAction(QComboBox* box, const C::Action& a)
{
    int i = box->findData(a.command);
    if (i < 0) {   // unknown command (from a newer version or a typo): keep it selectable
        box->addItem(tr("Unknown command (%1)").arg(a.command), a.command);
        i = box->count() - 1;
    }
    box->setCurrentIndex(i);
}

C::Action PreferencesDialog::action(const QComboBox* box, const C::Action& old)
{
    const QString cmd = box->currentData().toString();
    return {cmd, cmd == old.command ? old.args : QVariantMap()};   // arguments survive if the command is unchanged
}

void PreferencesDialog::load(const DisplayConfig& c)
{
    m_displayed->clear();
    for (const C::ColumnSpec& col : c.columns) {
        m_displayed->setCurrentItem(nullptr);   // append
        addField(col.id, col.width);
    }
    QTreeWidgetItem* sortIt = nullptr;
    for (int i = 0; i < m_displayed->topLevelItemCount(); ++i)
        if (m_displayed->topLevelItem(i)->data(0, Qt::UserRole).toString() == c.sortColumn) sortIt = m_displayed->topLevelItem(i);
    setSortField(sortIt ? sortIt : m_displayed->topLevelItem(0));
    m_displayed->setCurrentItem(m_displayed->topLevelItem(0));
    m_reverse->setChecked(c.sortDescending);
    m_foldersFirst->setChecked(c.foldersFirst);
    m_propsEnabled->setChecked(c.propsEnabled);
    m_propsNetwork->setChecked(c.propsNetwork);
    m_propsCloud->setChecked(c.propsCloud);
    m_propsNetwork->setEnabled(c.propsEnabled);
    m_propsCloud->setEnabled(c.propsEnabled);
    for (auto it = m_mouseBoxes.cbegin(); it != m_mouseBoxes.cend(); ++it)
        setAction(it.value(), c.mouse.value(it.key()));
    m_selectBy->setCurrentIndex(c.selectByName ? 1 : 0);
    m_selectFolderLeft->setChecked(c.selectFolderLeft);
    m_filterKey->setText(c.filterKey);
    m_title->setText(c.windowTitle);
    m_statusDef->setPlainText(c.statusBar);
    m_types = c.fileTypes;
    m_typeRow = -1;
    m_typeList->clear();
    for (const C::FileType& t : std::as_const(m_types)) {
        m_typeList->addItem(t.name.isEmpty() ? tr("(unnamed)") : t.name);
        showTypeOn(m_typeList->item(m_typeList->count() - 1), t.enabled, expertShown());
    }
    if (!m_types.isEmpty()) m_typeList->setCurrentRow(0); else showFileType(-1);
    m_filterFolders->setChecked(c.filterFolders);
    m_filterCloseOnAction->setChecked(c.filterCloseOnAction);
    m_showHidden->setChecked(c.showHidden);
    m_recursive->setChecked(c.recursive);
    m_depth->setValue(c.recursiveDepth);
    m_viewDefault->setCurrentIndex(qMax(0, m_viewDefault->findData(c.viewMode)));
    m_menuHover->setChecked(c.openMenusOnHover);
    m_lockToolbars->setChecked(c.lockToolbars);
    m_driveLabelChars->setValue(c.driveLabelChars);
    m_thumbSize->setValue(c.thumbnailSize);
    m_thumbWheel->setValue(c.thumbnailWheelRows);
    m_thumbShape->setCurrentIndex(qMax(0, m_thumbShape->findData(c.thumbnailShape)));
    m_thumbGap->setValue(c.thumbnailGap);
    m_sizeFormat->setCurrentIndex(qMax(0, m_sizeFormat->findData(c.sizeFormat)));
    m_thumbLayout->setCurrentIndex(qMax(0, m_thumbLayout->findData(c.thumbnailLayout)));
    m_thumbShape->setEnabled(c.thumbnailLayout == QLatin1String("grid"));
    m_nameMargin->setValue(c.nameMargin);
    m_rowSpacing->setValue(c.rowSpacing);
    m_altRows->setChecked(c.alternateRows);
    m_altColor->setProperty("color", c.alternateColor);
    m_altColor->setEnabled(c.alternateRows);
    findChild<QToolButton*>("alternateColorAuto")->setEnabled(c.alternateRows);
    refreshAltColor();
    m_undoSteps->setValue(c.undoSteps);
    m_serverRefresh->setValue(c.serverRefreshSeconds);
    m_findKept->setValue(c.findResultsKept);
    m_adminDurations->setText(AdminMode::formatDurations(c.adminDurations));
    m_undoTrash->setChecked(c.undoTrashOverwritten);
    m_language->setCurrentIndex(qMax(0, m_language->findData(c.language)));
    m_dragImage->setCurrentIndex(qMax(0, m_dragImage->findData(c.dragImage)));
    m_dragOpacity->setValue(c.dragOpacity);
    m_buttonRadius->setValue(c.buttonRadius);
    m_tooltipDelay->setValue(c.tooltipDelay);
    { QSignalBlocker block(m_expertMode); m_expertMode->setChecked(c.expertMode); }
    m_colorScheme->setCurrentIndex(qMax(0, m_colorScheme->findData(c.colorScheme)));
    showSwitches();   // the file types above; the path aliases below follow it
    for (QPushButton* b : std::as_const(m_buttonSamples)) b->setProperty("maestroButtonRadius", c.buttonRadius);
    m_trayIcon->setChecked(c.trayIcon);
    m_trayKeepRunning->setChecked(c.trayKeepRunning);
    m_singleInstance->setChecked(c.singleInstance);
    m_trayKeepRunning->setEnabled(c.trayIcon);
    for (int i = 0; i < 2; ++i) {
        const Backdrop::Spec& s = i == 0 ? c.fileBackdrop : c.windowBackdrop;
        const QSignalBlocker b1(m_backdrop[i].image), b2(m_backdrop[i].mode), b3(m_backdrop[i].opacity);
        m_backdrop[i].image->setText(QDir::toNativeSeparators(s.image));
        m_backdrop[i].mode->setCurrentIndex(qMax(0, m_backdrop[i].mode->findData(s.mode)));
        m_backdrop[i].opacity->setValue(s.opacity);
        refreshBackdropPreview(i);
    }
    m_dragLabel->setChecked(c.dragLabel);
    refreshDragPreview();
    m_renameInPlace->setChecked(c.renameInPlace);
    m_tabsHideSingle->setChecked(c.tabsHideSingle);
    m_previewWrap->setChecked(c.previewWrap);
    m_previewLineNumbers->setChecked(c.previewLineNumbers);
    m_previewTabWidth->setValue(c.previewTabWidth);
    m_previewServerMB->setValue(c.previewServerMB);
    m_previewTextKB->setValue(c.previewTextKB);
    m_previewEnd->setText(c.previewEndPatterns.join(QStringLiteral(", ")));   // typed: also ";" or blanks
    m_tabsCloseButtons->setChecked(c.tabsCloseButtons);
    m_tabsRows->setChecked(c.tabsRows);
    m_pathButtonsInner->setChecked(c.pathButtonsInner);
    m_tabDoubleClose->setChecked(c.mouseAction("tab", "double").command == QLatin1String(Cmd::TabClose));
    m_pathColorButtons.value("activeBorder")->setProperty("color", c.pathActiveBorder);
    m_pathColorButtons.value("activeBackground")->setProperty("color", c.pathActiveBack);
    m_pathColorButtons.value("inactiveBorder")->setProperty("color", c.pathInactiveBorder);
    m_pathColorButtons.value("inactiveBackground")->setProperty("color", c.pathInactiveBack);
    refreshPathPreview();
    m_tabIcons->setCurrentIndex(qMax(0, m_tabIcons->findData(c.tabIcons)));
    m_loadedNewTabKey = ToolbarBuilder::commandShortcut(ToolbarBuilder::loadConfig(), Cmd::TabNew);
    m_newTabKey->setKeySequence(QKeySequence(m_loadedNewTabKey));
    m_renameOnClick->setChecked(c.renameOnClick);
    m_renameOnClick->setEnabled(c.renameInPlace);
    fillIconThemes(c.iconTheme);
    m_jobsShown->setValue(c.jobsShown);
    m_logEntries->setValue(c.logEntries);
    m_copyName->setText(c.copyName.isEmpty() ? Job::defaultCopyPattern() : Job::normalizeCopyPattern(c.copyName));
    m_renameSelect->setCurrentIndex(qMax(0, m_renameSelect->findData(c.renameSelect)));
    m_aliasTable->setRowCount(0);
    for (const C::PathAlias& p : c.pathAliases) addAliasRow(p.name, p.path, p.enabled);
    m_archiveTable->setRowCount(0);
    for (auto it = c.archiveHandlers.begin(); it != c.archiveHandlers.end(); ++it) addArchiveRow(it.key(), it.value());
    m_archiveLib.value("7zip")->setText(QDir::toNativeSeparators(c.sevenZipLibrary));
    m_archiveLib.value("unrar")->setText(QDir::toNativeSeparators(c.unrarLibrary));
    refreshArchiveStatus();
}

DisplayConfig PreferencesDialog::currentDisplay() const
{
    DisplayConfig c = m_loaded;
    c.columns.clear();
    c.sortColumn = "name";
    for (int i = 0; i < m_displayed->topLevelItemCount(); ++i) {
        const QTreeWidgetItem* it = m_displayed->topLevelItem(i);
        const QString id = it->data(0, Qt::UserRole).toString();
        c.columns << C::ColumnSpec{id, qMax(0, it->text(1).toInt())};   // "Auto" -> 0
        if (!it->text(2).isEmpty()) c.sortColumn = id;
    }
    c.sortDescending = m_reverse->isChecked();
    c.foldersFirst = m_foldersFirst->isChecked();
    c.propsEnabled = m_propsEnabled->isChecked();
    c.propsNetwork = m_propsNetwork->isChecked();
    c.propsCloud = m_propsCloud->isChecked();
    for (auto it = m_mouseBoxes.cbegin(); it != m_mouseBoxes.cend(); ++it)
        c.mouse[it.key()] = action(it.value(), m_loaded.mouse.value(it.key()));
    c.selectByName = m_selectBy->currentData().toBool();
    c.selectFolderLeft = m_selectFolderLeft->isChecked();
    c.filterKey = m_filterKey->text();
    c.windowTitle = m_title->text().isEmpty() ? C::defaults().windowTitle : m_title->text();
    c.statusBar = m_statusDef->toPlainText().trimmed().isEmpty() ? StatusCodes::defaultDefinition()
                                                                  : m_statusDef->toPlainText();
    c.filterFolders = m_filterFolders->isChecked();
    c.filterCloseOnAction = m_filterCloseOnAction->isChecked();
    c.showHidden = m_showHidden->isChecked();
    c.fileTypes = m_types;
    c.recursive = m_recursive->isChecked();
    c.recursiveDepth = m_depth->value();
    c.viewMode = m_viewDefault->currentData().toString();
    c.openMenusOnHover = m_menuHover->isChecked();
    c.lockToolbars = m_lockToolbars->isChecked();
    c.driveLabelChars = m_driveLabelChars->value();
    c.thumbnailSize = m_thumbSize->value();
    c.thumbnailWheelRows = m_thumbWheel->value();
    c.thumbnailShape = m_thumbShape->currentData().toString();
    c.thumbnailGap = m_thumbGap->value();
    c.sizeFormat = m_sizeFormat->currentData().toString();
    c.thumbnailLayout = m_thumbLayout->currentData().toString();
    c.nameMargin = m_nameMargin->value();
    c.rowSpacing = m_rowSpacing->value();
    c.alternateRows = m_altRows->isChecked();
    c.alternateColor = m_altColor->property("color").toString();
    c.undoSteps = m_undoSteps->value();
    c.serverRefreshSeconds = m_serverRefresh->value();
    c.findResultsKept = m_findKept->value();
    {
        const QList<int> d = AdminMode::parseDurations(m_adminDurations->text());
        c.adminDurations = d.isEmpty() ? DisplayConfig::defaults().adminDurations : d;
    }
    c.undoTrashOverwritten = m_undoTrash->isChecked();
    c.language = m_language->currentData().toString();
    c.dragImage = m_dragImage->currentData().toString();
    c.dragOpacity = m_dragOpacity->value();
    c.buttonRadius = m_buttonRadius->value();
    c.tooltipDelay = m_tooltipDelay->value();
    c.expertMode = m_expertMode->isChecked();
    c.colorScheme = m_colorScheme->currentData().toString();
    c.fileBackdrop = backdropFromUi(0);
    c.trayIcon = m_trayIcon->isChecked();
    c.trayKeepRunning = m_trayKeepRunning->isChecked();
    c.singleInstance = m_singleInstance->isChecked();
    c.windowBackdrop = backdropFromUi(1);
    c.dragLabel = m_dragLabel->isChecked();
    c.renameInPlace = m_renameInPlace->isChecked();
    c.tabsHideSingle = m_tabsHideSingle->isChecked();
    c.previewWrap = m_previewWrap->isChecked();
    c.previewLineNumbers = m_previewLineNumbers->isChecked();
    c.previewTabWidth = m_previewTabWidth->value();
    c.previewServerMB = m_previewServerMB->value();
    c.previewTextKB = m_previewTextKB->value();
    c.previewEndPatterns = DisplayConfig::splitPatterns(m_previewEnd->text());
    c.tabsCloseButtons = m_tabsCloseButtons->isChecked();
    c.tabsRows = m_tabsRows->isChecked();
    c.pathButtonsInner = m_pathButtonsInner->isChecked();
    c.pathActiveBorder = m_pathColorButtons.value("activeBorder")->property("color").toString();
    c.pathActiveBack = m_pathColorButtons.value("activeBackground")->property("color").toString();
    c.pathInactiveBorder = m_pathColorButtons.value("inactiveBorder")->property("color").toString();
    c.pathInactiveBack = m_pathColorButtons.value("inactiveBackground")->property("color").toString();
    c.tabIcons = m_tabIcons->currentData().toString();
    c.renameOnClick = m_renameOnClick->isChecked();
    c.iconTheme = m_iconTheme->currentData().toString();
    c.jobsShown = m_jobsShown->value();
    c.logEntries = m_logEntries->value();
    // stored made safe (normalizeCopyPattern); the built-in one as "", so it follows a later change of it
    c.copyName = Job::normalizeCopyPattern(m_copyName->text()) == Job::defaultCopyPattern() ? QString()
                                                                                     : Job::normalizeCopyPattern(m_copyName->text());
    c.renameSelect = m_renameSelect->currentData().toString();
    c.pathAliases.clear();
    for (int r = 0; r < m_aliasTable->rowCount(); ++r) {
        QString name = m_aliasTable->item(r, 0) ? m_aliasTable->item(r, 0)->text().trimmed() : QString();
        while (name.startsWith('/') || name.startsWith('\\')) name.remove(0, 1);
        const QString path = m_aliasTable->item(r, 1) ? m_aliasTable->item(r, 1)->text().trimmed() : QString();
        if (name.isEmpty() || path.isEmpty()) continue;
        c.pathAliases << C::PathAlias{name, Remote::isRemote(path) ? path : QDir::fromNativeSeparators(path),
                                      aliasOn(m_aliasTable->item(r, 0))};
    }
    c.archiveHandlers.clear();
    for (int r = 0; r < m_archiveTable->rowCount(); ++r) {
        QString ext = m_archiveTable->item(r, 0) ? m_archiveTable->item(r, 0)->text().trimmed().toLower() : QString();
        if (ext.startsWith(QLatin1String("*."))) ext.remove(0, 2);
        if (ext.startsWith('.')) ext.remove(0, 1);
        auto* combo = qobject_cast<QComboBox*>(m_archiveTable->cellWidget(r, 1));
        if (!ext.isEmpty() && combo) c.archiveHandlers.insert(ext, combo->currentData().toString());
    }
    c.sevenZipLibrary = QDir::fromNativeSeparators(m_archiveLib.value("7zip")->text().trimmed());
    c.unrarLibrary = QDir::fromNativeSeparators(m_archiveLib.value("unrar")->text().trimmed());
    return c;
}

bool PreferencesDialog::apply()
{
    const DisplayConfig c = currentDisplay();
    if (!C::save(c)) {
        QMessageBox::warning(this, tr("Preferences"), tr("Could not write %1").arg(ToolbarBuilder::userConfigPath()));
        return false;
    }
    const bool hiddenChanged = c.showHidden != m_loaded.showHidden;
    const bool languageChanged = c.language != m_loaded.language;
    const bool iconsChanged = c.iconTheme != m_loaded.iconTheme;
    m_loaded = c;
    MenuHover::setEnabled(c.openMenusOnHover);
    c.applyGlobal();
    applyAutostart();
    applyFolderHandler();
    refreshArchiveStatus();
    Window::applyDisplayToAll(c);
    // the new-tab key lives with the toolbar items (File > New Tab), not in the display settings
    const QString newKey = m_newTabKey->keySequence().toString(QKeySequence::PortableText);
    bool keyChanged = false;
    if (QKeySequence(newKey) != QKeySequence(m_loadedNewTabKey)) {
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        ToolbarBuilder::setCommandShortcut(cfg, Cmd::TabNew, newKey);
        if (ToolbarBuilder::saveUserConfig(cfg)) { m_loadedNewTabKey = newKey; keyChanged = true; }
    }
    if (iconsChanged || keyChanged) Window::reloadAllToolbars();   // every button and menu entry picks up the new icons
    if (hiddenChanged)   // the per-window toggles give way to the new setting
        for (Window* l : Window::all()) l->setShowHidden(c.showHidden);
    if (languageChanged && isVisible()) {
        QMessageBox box(this);
        box.setWindowTitle(tr("Language"));
        box.setText(tr("The new language is used when Directory Maestro starts again."));
        auto* now = box.addButton(tr("Restart Now"), QMessageBox::AcceptRole);
        box.addButton(tr("Later"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == now) {
            // the same windows again, in a fresh Directory Maestro (a start without a folder brings back the
            // session); this one closes (asking about running jobs)
            QTimer::singleShot(0, qApp, [] {
                if (Layouts::closeAllWindows()) {   // the session with all windows, as at Quit
                    QProcess::startDetached(QCoreApplication::applicationFilePath(), QStringList());
                    qApp->quit();
                }
            });
        }
    }
    return true;
}
