// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Headless tests for: configurable columns and sorting, configurable double-click actions
// (including "parent folder" on empty space), the "+" button right after the last tab,
// the recursive view, and the preferences dialog that edits all of it.
#include "TestResult.h"
#include "../src/BarMenu.h"
#include "../src/SvnStatus.h"
#include "../src/ShellProps.h"
#include "../src/AboutDialog.h"
#include "../src/FileModel.h"
#include "../src/FileIconView.h"
#include "../src/Thumbnails.h"
#include "../src/ButtonEditDialog.h"
#include "../src/SingleWindow.h"
#include "../src/FindPanel.h"
#include "../src/FindResults.h"
#include "../src/Instance.h"
#include "../src/Archive.h"
#include "../src/ComparePanel.h"
#include "../src/FolderCompare.h"
#include "../src/FolderWalk.h"
#include "../src/ButtonStyle.h"
#include "../src/CommandRegistry.h"
#include "../src/ContextMenu.h"
#include "../src/DragImage.h"
#include "../src/DisplayConfig.h"
#include "../src/FilePane.h"
#include "../src/FileView.h"
#include "../src/FileIconView.h"
#include "../src/Thumbnails.h"
#include "../src/MenuHover.h"
#include "../src/FileModel.h"
#include "../src/FolderSize.h"
#include "../src/PathEdit.h"
#include "../src/SftpUi.h"
#include "../src/InternalCommands.h"
#include "../src/ToolDialogs.h"
#include <QRandomGenerator>
#include "../src/ZipReader.h"
#include <QImage>
#include <QTableWidget>
#include "../src/Job.h"
#include "../src/JobQueue.h"
#include "../src/PathBar.h"
#include "../src/BatchRename.h"
#include "../src/Scripting.h"
#include "../src/Layouts.h"
#include "../src/FolderTab.h"
#include "../src/Undo.h"
#include "../src/InlineRename.h"
#include "../src/FileClipboard.h"
#include <QBuffer>
#include <QDockWidget>
#include "../src/SyntaxHighlighter.h"
#include "../src/PreviewPane.h"
#include "../src/FolderTreeWindow.h"
#include "../src/IcoReader.h"
#include "../src/Window.h"
#include "../src/PreferencesDialog.h"
#include "../src/Tray.h"
#include "../src/ProgramOutput.h"
#include "../src/StatusBar.h"
#include "../src/FadingScrollBar.h"
#include <QLayout>
#include "../src/TabArea.h"
#include "../src/ToolbarBuilder.h"
#include "../src/Messages.h"
#include "../src/FileLogWindow.h"
#include "../src/FileLog.h"
#include <QTabWidget>
#include "../src/ToolbarEditor.h"

#include <QAction>
#include <QApplication>
#include <QSet>
#include <QAbstractProxyModel>
#include <QAbstractFileIconProvider>
#include <QCheckBox>
#include <QClipboard>
#include <QRegularExpression>
#include <QMenu>
#include <QComboBox>
#include <QCompleter>
#include <QStringListModel>
#include <QDialogButtonBox>
#include <QKeySequenceEdit>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QListWidget>
#include <QSettings>
#include <QSpinBox>
#include <QFrame>
#include <QPainter>
#include <QtMath>
#include <QStandardPaths>
#include <QMap>
#include "../src/Platform.h"
#include <QStatusBar>
#include <QTabBar>
#include <QTableWidget>
#include <QJsonObject>
#include <QToolBar>
#include <QTemporaryDir>
#include <QSignalSpy>
#include <thread>
#include <QTest>
#include <QDialog>
#include <QTimer>
#include <QToolTip>
#include <QColorDialog>
#include <QStyle>
#include <QWheelEvent>
#include <QTextCursor>
#include <QTextBlock>
#include <QMessageBox>
#include <QFileSystemModel>
#include <QTreeView>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QDragEnterEvent>
#include <QMimeData>
#include <QWindow>
#include <QDrag>
#include <QPointer>
#include <QPlainTextEdit>
#include <QTextBrowser>
#include <QContextMenuEvent>
#include <QRubberBand>
#include <QScrollBar>
#include "../src/MountWatcher.h"
#include <memory>
#include <atomic>
#include <QThread>
#include <cstdio>
#include "../src/Icons.h"
#include "../src/DragImage.h"
#include "../src/AdminMode.h"
#include "../src/SettingsSets.h"
#include "../src/ZipWriter.h"
#include "../src/Secrets.h"
#include "../src/Utils.h"
#include "../src/UtilsJson.h"
#include <QProcess>
#include <QUrl>
#include <QImageWriter>
#include <functional>
#ifdef _WIN32
#include <windows.h>   // SetFileAttributesW: hidden files on Windows
#endif

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

static bool waitFor(const std::function<bool()>& cond, int ms = 4000)
{
    QElapsedTimer t;
    t.start();
    while (!cond()) {
        if (t.elapsed() > ms) return false;
        QEventLoop l;
        QTimer::singleShot(10, &l, &QEventLoop::quit);
        l.exec();
    }
    return true;
}

// What a real double-click delivers: press, release, double-click, release.
// (QTest::mouseDClick alone sends only the double-click event, which item views ignore.)
static void dblClick(QWidget* w, const QPoint& pos)
{
    QTest::mousePress(w, Qt::LeftButton, {}, pos);
    QTest::mouseRelease(w, Qt::LeftButton, {}, pos);
    QTest::mouseDClick(w, Qt::LeftButton, {}, pos);
    QTest::mouseRelease(w, Qt::LeftButton, {}, pos);
}

// The middle of an item's icon and name: with "select by name" (the default) the rest of the row is empty space
static QPoint onName(QAbstractItemView* v, const QModelIndex& idx)
{
    if (auto* fv = qobject_cast<FileView*>(v)) return fv->nameRect(idx).center();
    return v->visualRect(idx).center();
}

static void settle(int ms = 100) { waitFor([] { return false; }, ms); }

/// Counts toolbars shown as windows of their own: a bar shown before it has a parent flashes up as a small
/// window (seen as a dialog popping up on Customize Toolbars > Apply). Installed on qApp around a step.
struct TopLevelBarWatch : QObject
{
    int shown = 0;
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() == QEvent::Show)
            if (auto* tb = qobject_cast<QToolBar*>(o); tb && tb->isWindow()) ++shown;
        return false;
    }
};

static void touch(const QString& p, int size = 1)
{
    QDir().mkpath(QFileInfo(p).absolutePath());
    QFile f(p);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write(QByteArray(size, 'x'));
}

// A dot file is hidden on Linux/macOS; Windows goes by the hidden attribute instead.
static void makeHidden(const QString& p)
{
#ifdef _WIN32
    const QString native = QDir::toNativeSeparators(p);
    SetFileAttributesW(reinterpret_cast<const wchar_t*>(native.utf16()),
                       GetFileAttributesW(reinterpret_cast<const wchar_t*>(native.utf16())) | FILE_ATTRIBUTE_HIDDEN);
#else
    Q_UNUSED(p);
#endif
}

// Names of the rows below `parent` in display order.
static QStringList rowNames(QTreeView* v, const QModelIndex& parent)
{
    QStringList l;
    for (int i = 0; i < v->model()->rowCount(parent); ++i) l << v->model()->index(i, 0, parent).data().toString();
    return l;
}

static QModelIndex rowByName(QTreeView* v, const QModelIndex& parent, const QString& name)
{
    for (int i = 0; i < v->model()->rowCount(parent); ++i)
        if (v->model()->index(i, 0, parent).data().toString() == name) return v->model()->index(i, 0, parent);
    return {};
}

static QStringList visibleColumns(QTreeView* v)
{
    QStringList l;
    const QHeaderView* h = v->header();
    for (int vis = 0; vis < h->count(); ++vis) {
        const int log = h->logicalIndex(vis);
        if (!h->isSectionHidden(log)) l << DisplayConfig::columnId(log);
    }
    return l;
}


int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // FAIL lines must not be lost if a test crashes
    QTemporaryDir tmp;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QApplication::setOrganizationName("dirmaestro-test");
    QApplication::setApplicationName("dirmaestro-display-test");
    QStandardPaths::setTestModeEnabled(true);   // never touch the real user's config or settings
    // Linux: the trash lives in the data folder, and moving to the trash fails while that folder is missing
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).removeRecursively();
    QSettings().clear();
    CommandRegistry::instance().registerBuiltins();
    const QString R = tmp.path();

    // ------------------------------------------------------------ 1. config model
    {
        const DisplayConfig d = DisplayConfig::defaults();
        CHECK(DisplayConfig::fromJson(d.toJson()) == d);
        // the shipped JSON and the code agree, so an old config without "display" looks the same
        CHECK(DisplayConfig::fromJson(ToolbarBuilder::defaultConfig()["display"].toObject()) == d);
        CHECK(DisplayConfig::fromJson({}) == d);
        // a settings file that is not valid JSON (a comma too many) is named in Tools > Log, Output
        {
            const QString dir = ToolbarBuilder::ensureUserConfig();
            const QString file = dir + "/toolbar_menus.json";
            QFile mf(file);
            CHECK(mf.open(QIODevice::ReadOnly));
            const QByteArray good = mf.readAll();
            mf.close();
            QByteArray bad = good;
            bad.insert(bad.lastIndexOf('}'), ",");   // {"a": 1,}
            CHECK(mf.open(QIODevice::WriteOnly | QIODevice::Truncate) && mf.write(bad) == bad.size());
            mf.close();
            Messages::clear();
            ToolbarBuilder::loadConfig();
            bool named = false;
            for (const Messages::Line& l : Messages::lines())
                named |= l.level == Messages::Level::Error && l.text.contains(QDir::toNativeSeparators(file)) && l.text.contains("cannot be read");
            CHECK(named);
            CHECK(mf.open(QIODevice::WriteOnly | QIODevice::Truncate) && mf.write(good) == good.size());
            mf.close();
            Messages::clear();
            // every JSON file is read the same way: a broken one (here the saved find options) is reported too,
            // a missing one is not; written files read back
            const QString state = tmp.path() + "/json/state.json";
            CHECK(UtilsJson::write(state, QJsonObject{{"names", "*.txt"}}));          // the folder is created
            CHECK(UtilsJson::read(state).value("names") == "*.txt");
            QFile sf(state);
            CHECK(sf.open(QIODevice::WriteOnly | QIODevice::Truncate) && sf.write("{\"names\": ") > 0);
            sf.close();
            QJsonObject o{{"kept", true}};
            CHECK(!UtilsJson::read(state, &o) && o.value("kept").toBool() && UtilsJson::read(state).isEmpty());
            bool reported = false;
            for (const Messages::Line& l : Messages::lines())
                reported |= l.level == Messages::Level::Error && l.text.contains(QDir::toNativeSeparators(state));
            CHECK(reported);
            Messages::clear();
            CHECK(!UtilsJson::read(tmp.path() + "/json/missing.json", &o) && Messages::lines().isEmpty());
        }
        // one relative time for local and remote files, also for a time in the future
        {
            const QDateTime now = QDateTime::currentDateTime();
            CHECK(Utils::relativeTime(now.addSecs(3600)) == "in the future");
            CHECK(Utils::relativeTime(now.addSecs(-5)) == "just now");
            CHECK(Utils::relativeTime(now.addSecs(-3 * 3600)) == "3 hour(s) ago");
            CHECK(Utils::relativeTime(QDateTime()).isEmpty());
        }
        // the defaults ARE the shipped setup.json: it holds every setting the program saves (aliases aside:
        // they depend on the system's folders), so a new setting cannot quietly take its default from the code
        {
            QFile sf(":/defaults/setup.json");
            CHECK(sf.open(QIODevice::ReadOnly));
            const QJsonObject shipped = QJsonDocument::fromJson(sf.readAll()).object().value("display").toObject();
            const QJsonObject all = d.toJson();
            for (auto it = all.begin(); it != all.end(); ++it) {
                if (it.key() == "aliases") continue;
                if (!shipped.contains(it.key())) { std::printf("setup.json \"display\" lacks \"%s\"\n", qPrintable(it.key())); CHECK(false); continue; }
                if (!it.value().isObject() || it.key() == "mouse" || it.key() == "archives") continue;
                const QJsonObject sub = it.value().toObject(), have = shipped.value(it.key()).toObject();
                for (auto s = sub.begin(); s != sub.end(); ++s)
                    if (!have.contains(s.key())) {
                        std::printf("setup.json \"display\" lacks \"%s.%s\"\n", qPrintable(it.key()), qPrintable(s.key()));
                        CHECK(false);
                    }
            }
            CHECK(!shipped.contains("aliases"));
            const QJsonObject view = shipped.value("view").toObject();
            CHECK(d.nameMargin == view.value("nameMargin").toInt(-99) && d.alternateRows == view.value("alternateRows").toBool(!d.alternateRows));
        }
        CHECK(d.mouseAction("empty", "double").command == "nav.up");

        // unknown and duplicate columns are dropped, a missing name column is added, partial objects keep defaults
        const QJsonObject j = QJsonDocument::fromJson(
            R"({"columns":["size","bogus","size",{"id":"ext","width":42}],"sort":{"column":"ext","order":"descending"},
                "doubleClick":{"empty":null,"folder":"item.openInNewTab"},"recursive":{"depth":999}})").object();
        const DisplayConfig c = DisplayConfig::fromJson(j);
        CHECK(c.columns.size() == 3);
        CHECK(c.columns.value(0).id == "name" && c.columns.value(1).id == "size" && c.columns.value(2).id == "ext");
        CHECK(c.columns.value(2).width == 42);
        CHECK(c.sortColumn == "ext" && c.sortDescending);
        CHECK(c.mouseAction("empty", "double").command.isEmpty());                 // null = do nothing
        CHECK(c.mouseAction("folder", "double").command == "item.openInNewTab");   // string shorthand
        CHECK(c.mouseAction("file", "double").command == "item.open");             // untouched default
        CHECK(c.recursiveDepth == DisplayConfig::kMaxDepth);
        // mouse defaults: back/forward = history everywhere, middle on a folder = new tab, middle on a tab = close
        for (const QString& t : DisplayConfig::mouseTargets()) {
            CHECK(d.mouseAction(t, "back").command == "nav.back");
            CHECK(d.mouseAction(t, "forward").command == "nav.forward");
        }
        CHECK(d.mouseAction("folder", "middle").command == "item.openInNewTab");
        CHECK(d.mouseAction("tab", "middle").command == "tab.close");
        CHECK(d.mouseAction("file", "right").command == "item.contextMenu");
        CHECK(d.mouseAction("empty", "right").command == "folder.contextMenu");   // the folder's menu on empty space
        // the new "mouse" section wins over the old "doubleClick" one
        const DisplayConfig m = DisplayConfig::fromJson(QJsonDocument::fromJson(
            R"({"doubleClick":{"file":"nav.up"},"mouse":{"file":{"double":"item.openInDest","right":{"command":"nav.goto","args":{"path":"/"}}}}})").object());
        CHECK(m.mouseAction("file", "double").command == "item.openInDest");
        CHECK(m.mouseAction("file", "right").args.value("path") == "/");
        CHECK(DisplayConfig::fromJson(m.toJson()) == m);
        CHECK(!c.recursive);
    }

    // ------------------------------------------------------------ 2. columns and sorting
    touch(R + "/c/file10.txt", 5);
    touch(R + "/c/file2.txt", 100);
    touch(R + "/c/File3.txt", 50);
    touch(R + "/c/a.zip", 10);
    QDir().mkpath(R + "/c/zdir");
    {
        FilePane pane(R + "/c");
        pane.resize(700, 400);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 5; }));

        // default: Name | Size | Modified | Attr (Type is off by default), natural name order, folders first
        CHECK(visibleColumns(v) == (QStringList{"name", "size", "modified", "attr"}));
        CHECK(rowNames(v, v->rootIndex()) == (QStringList{"zdir", "a.zip", "file2.txt", "File3.txt", "file10.txt"}));

        DisplayConfig c = DisplayConfig::defaults();
        c.columns = {{"name", 0}, {"ext", 0}, {"size", 0}, {"created", 0}};
        c.sortColumn = "size";
        c.sortDescending = true;
        pane.applyDisplay(c);
        CHECK(visibleColumns(v) == (QStringList{"name", "ext", "size", "created"}));
        CHECK(rowNames(v, v->rootIndex()) == (QStringList{"zdir", "file2.txt", "File3.txt", "a.zip", "file10.txt"}));   // folder stays on top
        CHECK(v->model()->index(1, DisplayConfig::Ext, v->rootIndex()).data().toString() == "txt");

        c.foldersFirst = false;
        c.sortColumn = "ext";
        c.sortDescending = false;
        pane.applyDisplay(c);
        CHECK(rowNames(v, v->rootIndex()) == (QStringList{"zdir", "file2.txt", "File3.txt", "file10.txt", "a.zip"}));

        // the extra fields have values and sort numerically
        c.columns = {{"name", 0}, {"sizeBytes", 0}, {"path", 0}, {"parent", 0}, {"perms", 0}, {"pathLength", 0}};
        c.foldersFirst = true;
        pane.applyDisplay(c);
        pane.sortBy("sizeBytes", 0);
        CHECK(rowNames(v, v->rootIndex()) == (QStringList{"zdir", "file10.txt", "a.zip", "File3.txt", "file2.txt"}));
        const QModelIndex f2 = rowByName(v, v->rootIndex(), "file2.txt");
        CHECK(f2.siblingAtColumn(DisplayConfig::SizeBytes).data().toString() == "100");
        CHECK(f2.siblingAtColumn(DisplayConfig::Path).data().toString() == QDir::toNativeSeparators(R + "/c/file2.txt"));
        CHECK(f2.siblingAtColumn(DisplayConfig::Parent).data().toString() == "c");
        CHECK(f2.siblingAtColumn(DisplayConfig::Perms).data().toString().size() == 4);
        CHECK(f2.siblingAtColumn(DisplayConfig::PathLength).data().toInt() == (R + "/c/file2.txt").size());
        CHECK(rowByName(v, v->rootIndex(), "zdir").siblingAtColumn(DisplayConfig::SizeBytes).data().toString().isEmpty());
        c.foldersFirst = false;
        c.columns = {{"name", 0}, {"ext", 0}, {"size", 0}, {"created", 0}};
        pane.applyDisplay(c);

        // sortBy toggles the order on the same column, like a header click
        pane.sortBy("name");
        CHECK(rowNames(v, v->rootIndex()).first() == "a.zip");
        pane.sortBy("name");
        CHECK(rowNames(v, v->rootIndex()).first() == "zdir");

        // what the user did in the header (move a column) shows up in display()
        v->header()->moveSection(v->header()->visualIndex(DisplayConfig::Size), 1);
        const DisplayConfig now = pane.display();
        CHECK(now.columns.size() == 4 && now.columns[1].id == "size" && now.columns[2].id == "ext");
        CHECK(now.sortColumn == "name" && now.sortDescending);

        // a second click soon after the first comes as a double-click: it sorts too (Qt's header does not)
        {
            QHeaderView* h = v->header();
            const QPointF mid(h->sectionViewportPosition(DisplayConfig::Name) + h->sectionSize(DisplayConfig::Name) / 2.0,
                              h->height() / 2.0);
            QMouseEvent dbl(QEvent::MouseButtonDblClick, mid, h->viewport()->mapToGlobal(mid), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(h->viewport(), &dbl);
            CHECK(h->sortIndicatorSection() == DisplayConfig::Name && h->sortIndicatorOrder() == Qt::AscendingOrder);
            CHECK(rowNames(v, v->rootIndex()).first() == "a.zip");
        }
    }

    // ------------------------------------------------------------ 3. saving keeps the toolbars, the toolbar editor keeps the display
    {
        DisplayConfig c = DisplayConfig::defaults();
        c.columns = {{"name", 300}, {"type", 0}};
        CHECK(DisplayConfig::save(c));
        const QJsonObject all = ToolbarBuilder::loadConfig();
        CHECK(all["toolbars"] == ToolbarBuilder::defaultConfig()["toolbars"]);
        CHECK(DisplayConfig::load() == c);

        Window* host = Window::openNew(R);
        {
            ToolbarEditor ed(host);
            CHECK(ed.currentConfig()["display"] == c.toJson());
            CHECK(ed.save());
        }
        CHECK(DisplayConfig::load() == c);
        // new panes pick up the saved columns
        CHECK(visibleColumns(host->source()->view()) == (QStringList{"name", "type"}));
        CHECK(host->source()->view()->header()->sectionSize(DisplayConfig::Name) == 300);
        host->close();
        QFile::remove(ToolbarBuilder::userConfigPath());
    }

    // ------------------------------------------------------------ 3b. split configuration files
    {
        const QString root = ToolbarBuilder::configDir();
        const QString dir = ToolbarBuilder::defaultLayoutDir();   // no layout selected: Default
        auto readObj = [](const QString& path) {
            QFile f(path);
            CHECK(f.open(QIODevice::ReadOnly));
            return QJsonDocument::fromJson(f.readAll()).object();
        };
        QDir(root).removeRecursively();
        CHECK(ToolbarBuilder::currentLayout() == "Default" && ToolbarBuilder::settingsDir() == dir);

        // the defaults are written as setup.json + one file per toolbar
        CHECK(ToolbarBuilder::ensureUserConfig() == dir);
        for (const char* f : {"setup.json", "toolbar_menus.json", "toolbar_buttons.json", "toolbar_drive.json"})
            CHECK(QFile::exists(dir + '/' + f));
        const QJsonObject setup = readObj(dir + "/setup.json");
        const QJsonArray entries = setup["toolbars"].toArray();
        CHECK(entries.size() == 7);   // the last ones: the bar beside the path, the navigation bar
        CHECK(entries[2].toObject()["file"] == "toolbar_fileops.json" && entries[2].toObject()["area"] == "top");
        CHECK(entries[4].toObject()["file"] == "toolbar_netdrive.json" && entries[4].toObject()["area"] == "left");
        CHECK(entries[0].toObject()["file"] == "toolbar_menus.json" && entries[0].toObject()["visible"] == true);
        CHECK(entries[3].toObject()["file"] == "toolbar_drive.json" && entries[3].toObject()["area"] == "left");
        CHECK(setup.contains("display"));
        const QJsonObject drive = readObj(dir + "/toolbar_drive.json");
        CHECK(drive["id"] == "drives" && drive.contains("items") && !drive.contains("area") && !drive.contains("visible"));
        CHECK(ToolbarBuilder::loadConfig() == ToolbarBuilder::defaultConfig());

        // setup.json decides which bars a window gets and which are shown
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        QJsonArray bars = cfg["toolbars"].toArray();
        QJsonObject btn = bars[1].toObject();
        btn["visible"] = false;
        bars[1] = btn;
        bars.removeAt(6);                       // no navigation bar, no bar beside the path,
        bars.removeAt(5);
        bars.removeAt(4);                       // no drive bars, no file operations bar
        bars.removeAt(3);
        bars.removeAt(2);
        cfg["toolbars"] = bars;
        CHECK(ToolbarBuilder::saveUserConfig(cfg));
        {
            Window* l = Window::openNew(R);
            QStringList ids, shown;
            for (QToolBar* t : l->findChildren<QToolBar*>()) { ids << t->objectName(); if (!t->isHidden()) shown << t->objectName(); }
            CHECK(ids.size() == 2 && ids.contains("menus") && ids.contains("buttons"));
            CHECK(shown == QStringList{"menus"});
            // showing it from the toolbar context menu is remembered
            for (QToolBar* t : l->findChildren<QToolBar*>())
                if (t->objectName() == "buttons") t->toggleViewAction()->trigger();
            CHECK(readObj(dir + "/setup.json")["toolbars"].toArray()[1].toObject()["visible"] == true);
            l->close();
        }

        // a setup entry pointing outside the folder is reduced to a file name; a missing file is skipped
        QJsonObject evil = readObj(dir + "/setup.json");
        QJsonArray ev = evil["toolbars"].toArray();
        ev << QJsonObject{{"file", "../../etc/toolbar_menus.json"}} << QJsonObject{{"file", "toolbar_gone.json"}};
        evil["toolbars"] = ev;
        QFile sf(dir + "/setup.json");
        CHECK(sf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        sf.write(QJsonDocument(evil).toJson());
        sf.close();
        const QJsonArray loaded = ToolbarBuilder::loadConfig()["toolbars"].toArray();
        CHECK(loaded.size() == 3 && loaded[2].toObject()["id"] == "menus");   // the local toolbar_menus.json

        // a current configuration of your own is read as it is; one older than the oldest supported
        // version gets the default toolbars, its files are kept as <name>.v<version>.bak
        QDir(root).removeRecursively();
        QJsonObject m = ToolbarBuilder::defaultConfig();
        {
            QJsonArray ob = m["toolbars"].toArray();
            QJsonObject b = ob[1].toObject();
            b["title"] = "My Buttons";
            ob[1] = b;
            m["toolbars"] = ob;
        }
        QJsonObject ancient = m;
        ancient["configVersion"] = 17;
        CHECK(ToolbarBuilder::saveConfigTo(dir, ancient));
        const QJsonObject reset = ToolbarBuilder::loadConfig();
        CHECK(reset["configVersion"].toInt() == 51 && reset["toolbars"] == ToolbarBuilder::defaultConfig()["toolbars"]);
        CHECK(QFile::exists(dir + "/setup.json.v17.bak") && QFile::exists(dir + "/toolbar_buttons.json.v17.bak"));
        CHECK(readObj(dir + "/toolbar_buttons.json.v17.bak")["title"] == "My Buttons");
        CHECK(readObj(dir + "/setup.json")["configVersion"].toInt() == 51);   // saved: only once
        CHECK(ToolbarBuilder::saveConfigTo(dir, m));
        CHECK(ToolbarBuilder::loadConfig()["toolbars"] == m["toolbars"]);
        CHECK(readObj(dir + "/toolbar_buttons.json")["title"] == "My Buttons");
        CHECK(!ToolbarBuilder::migrateConfig(m));   // current: nothing to do

        // another layout in use: its folder; a file it lacks comes from Default, then the built-in one
        const QString other = ToolbarBuilder::layoutsDir() + "/Other";
        QJsonObject mine = m;
        QJsonArray mb = mine["toolbars"].toArray();
        QJsonObject b1 = mb[1].toObject();
        b1["title"] = "Other Buttons";
        mb[1] = b1;
        mine["toolbars"] = mb;
        CHECK(ToolbarBuilder::saveConfigTo(other, mine));
        CHECK(ToolbarBuilder::setCurrentLayout("Other") && ToolbarBuilder::currentLayout() == "Other");
        CHECK(ToolbarBuilder::userConfigPath() == other + "/setup.json");
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray()[1].toObject()["title"] == "Other Buttons");
        QFile::remove(other + "/" + b1["file"].toString());   // that toolbar: from Default
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray()[1].toObject()["title"] == "My Buttons");
        QFile::remove(other + "/setup.json");           // the whole setup: from Default
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray().size() == 7);
        QFile::remove(other + "/toolbar_drive.json");
        QFile::remove(dir + "/toolbar_drive.json");            // nowhere: the built-in one
        bool drives = false;
        for (const QJsonValue& v : ToolbarBuilder::loadConfig()["toolbars"].toArray())
            if (v.toObject()["id"] == "drives") drives = true;
        CHECK(drives);
        QDir(other).removeRecursively();                       // a missing layout: Default again
        CHECK(ToolbarBuilder::currentLayout() == "Default");
        QDir(root).removeRecursively();
    }

    // ------------------------------------------------------------ 4. double-click actions
    QDir().mkpath(R + "/d/sub/inner");
    touch(R + "/d/sub/x.txt");
    {
        Window* l = Window::openNew(R + "/d/sub");
        l->resize(800, 600);
        FilePane* p = l->source();
        QTreeView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 2; }));
        settle();

        // empty space -> parent folder (default)
        const QPoint empty(40, v->viewport()->height() - 8);
        CHECK(!v->indexAt(empty).isValid());
        dblClick(v->viewport(), empty);
        CHECK(p->path() == QDir::cleanPath(R + "/d"));

        // configured to do nothing
        DisplayConfig c = DisplayConfig::defaults();
        c.setMouseAction("empty", "double", {});
        p->applyDisplay(c);
        dblClick(v->viewport(), empty);
        CHECK(p->path() == QDir::cleanPath(R + "/d"));

        // folder double-click with the default "open": goes into it
        QModelIndex sub;
        CHECK(waitFor([&] { sub = rowByName(v, v->rootIndex(), "sub"); return sub.isValid(); }));
        dblClick(v->viewport(), onName(v, sub));
        CHECK(p->path() == QDir::cleanPath(R + "/d/sub"));

        // folder double-click configured as "open in new tab": the window gets a second tab there
        c.setMouseAction("folder", "double", {"item.openInNewTab", {}});
        p->applyDisplay(c);
        QModelIndex inner;
        CHECK(waitFor([&] { inner = rowByName(v, v->rootIndex(), "inner"); return inner.isValid(); }));
        const int tabs = l->tabs()->count();
        dblClick(v->viewport(), onName(v, inner));
        CHECK(l->tabs()->count() == tabs + 1);
        CHECK(l->source() && l->source()->path() == QDir::cleanPath(R + "/d/sub/inner"));
        CHECK(p->path() == QDir::cleanPath(R + "/d/sub"));   // the original pane stayed where it was

        // a command that does not exist does not crash, it just reports
        l->runCommand("no.such.command", {});
        l->close();
    }

    // ------------------------------------------------------------ 4a. selection codes, programs, path history
    QDir().mkpath(R + "/codes/sub one");
    QDir().mkpath(R + "/codes/sub2");
    touch(R + "/codes/a.txt");
    touch(R + "/codes/b c.txt");
    {
        Window* l = Window::openNew(R + "/codes");
        FilePane* p = l->source();
        QTreeView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 4; }));
        settle();
        const QString A = QDir::toNativeSeparators(QDir::cleanPath(R + "/codes/a.txt"));
        const QString B = QDir::toNativeSeparators(QDir::cleanPath(R + "/codes/b c.txt"));
        const QString S1 = QDir::toNativeSeparators(QDir::cleanPath(R + "/codes/sub one"));
        auto selectNames = [&](const QStringList& names) {
            v->selectionModel()->clearSelection();
            for (const QString& n : names)
                v->selectionModel()->select(rowByName(v, v->rootIndex(), n), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        };
        selectNames({"a.txt", "b c.txt", "sub one"});
        v->selectionModel()->setCurrentIndex(rowByName(v, v->rootIndex(), "b c.txt"), QItemSelectionModel::NoUpdate);

        // the text expansion: first = the focused one of that kind; all; quotes for blanks
        const CommandRegistry::Picked pk = CommandRegistry::picked(l);
        CHECK(pk.source.paths.size() == 3 && pk.source.folders.count(true) == 1);
        QString t = "x {f!} {F} {d} {D?} {o?}", err;
        CHECK(CommandRegistry::expandSelectionCodes(&t, pk, true, &err));
        CHECK(t == QString("x \"%1\" %2 \"%1\" \"%3\" \"%3\" \"%1\"").arg(B, A, S1));
        t = "{f?}";
        CommandRegistry::Picked none;
        CHECK(CommandRegistry::expandSelectionCodes(&t, none, true, &err) && t.isEmpty());
        t = "x {d!}";
        CHECK(!CommandRegistry::expandSelectionCodes(&t, none, true, &err) && err.contains("{d!}"));
        // a pane letter: s the source (as without one), d the destination
        {
            CommandRegistry::Picked both;
            both.source = pk.source;
            both.dest.paths = QStringList{R + "/other/x.txt", R + "/other/y"};
            both.dest.folders = {false, true};
            both.dest.focused = R + "/other/x.txt";
            const QString X = QDir::toNativeSeparators(R + "/other/x.txt"), Y = QDir::toNativeSeparators(R + "/other/y");
            t = "{fs!} {fd!} {dd} {Od?}";
            CHECK(CommandRegistry::expandSelectionCodes(&t, both, true, &err));
            CHECK(t == QString("\"%1\" %2 %3 %2 %3").arg(B, X, Y));
            CHECK(CommandRegistry::hasSelectionCodes(QString("{Fd!}")) && !CommandRegistry::hasSelectionCodes(QString("{fx!}")));
            CommandRegistry::Picked sourceOnly;
            sourceOnly.source = pk.source;
            t = "x {fd!}";   // nothing in the destination: nothing runs, and the message names it
            CHECK(!CommandRegistry::expandSelectionCodes(&t, sourceOnly, true, &err) && err.contains("destination") && err.contains("{fd!}"));
            t = "{fd?}{fs?}";
            CHECK(CommandRegistry::expandSelectionCodes(&t, sourceOnly, true, &err) && t == "\"" + B + "\"");
            QVariantMap a{{"paths", "{Od!}"}};   // alone in a value: a list
            CHECK(CommandRegistry::expandSelectionCodes(&a, both, &err) && a["paths"].toStringList() == QStringList({X, Y}));
        }
        CHECK(CommandRegistry::hasSelectionCodes(QString("{O}")) && !CommandRegistry::hasSelectionCodes(QString("{path} {x}")));
        // argument values: {F} alone becomes a list, {f} one path; script text is left alone
        QVariantMap args{{"paths", "{F!}"}, {"to", "{d}"}, {"code", "if (a) {d}"}, {"list", QVariantList{"{D}", "y"}}};
        CHECK(CommandRegistry::expandSelectionCodes(&args, pk, &err));
        CHECK(args["paths"].toStringList() == QStringList({A, B}) || args["paths"].toStringList() == QStringList({B, A}));
        CHECK(args["to"].toString() == S1 && args["code"].toString() == "if (a) {d}");
        CHECK(args["list"].toStringList() == QStringList({S1, "y"}));

        // a command with codes, run like a button: Copy Path of all selected files
        QApplication::clipboard()->clear();
        l->runCommand("edit.copyPath", {{"paths", "{F!}"}});
        CHECK(QApplication::clipboard()->text().split('\n', Qt::SkipEmptyParts).size() == 2);

        // a program: found on the PATH, the rest of the line its arguments, run in the source folder
#ifdef Q_OS_WIN
        const QString prog = "cmd";
#else
        const QString prog = "sh";
#endif
        QString program;
        CHECK(CommandRegistry::isExternalLine(prog + " {F!}", &program) && !program.isEmpty());
        CHECK(!CommandRegistry::isExternalLine("nosuchprogram_xyz {f}"));
        CHECK(!CommandRegistry::isExternalLine("{f} x"));
        const Command* lead = CommandRegistry::leadCommand(prog + " /c echo {F!}");
        CHECK(lead && lead->id == "item.exec");
        QString gotProgram, gotDir;
        QStringList gotArgs;
        int runs = 0;
        CommandRegistry::setExternalHook([&](const QString& pr, const QStringList& a, const QString& d) {
            gotProgram = pr; gotArgs = a; gotDir = d; ++runs;
        });
        l->runCommand(prog + " /c echo {F!} {d}", {});
        CHECK(runs == 1 && gotProgram == program && QDir(gotDir) == QDir(R + "/codes"));
        CHECK(gotArgs.size() == 5 && gotArgs.mid(0, 2) == QStringList({"/c", "echo"}) && gotArgs.last() == S1);
        CHECK(gotArgs.contains(A) && gotArgs.contains(B));   // "b c.txt" stays one argument
        // as a button: the action runs it too, named after the program
        QAction* act = CommandRegistry::instance().createAction(prog + " {f!}", {}, l);
        CHECK(act->isEnabled() && act->text().compare(prog, Qt::CaseInsensitive) == 0);
        act->trigger();
        CHECK(runs == 2 && gotArgs == QStringList{B});
        // in a function, after a command line
        l->runCommand("nav.refresh\n" + prog + " {o!}", {});
        CHECK(runs == 3 && gotArgs == QStringList{B});
        // dual-pane: a file selected on each side, both in one command ({fs!} the source, {fd!} the other side)
        {
            l->setDual(true);
            settle(50);
            FilePane* other = l->dest();
            CHECK(other && other != p);
            if (other) {
                other->goTo(R + "/codes");
                QTreeView* ov = other->view();
                CHECK(waitFor([&] { return ov->model()->rowCount(ov->rootIndex()) == 4; }));
                const QModelIndex a = rowByName(ov, ov->rootIndex(), "a.txt");
                ov->selectionModel()->setCurrentIndex(a, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                CHECK(l->source() == p);   // selecting there does not change the source
                l->runCommand(prog + " {fs!} {fd!}", {});
                CHECK(runs == 4 && gotArgs == QStringList({B, A}));
            }
            l->setDual(false);
            settle(50);
        }
        // required and missing: nothing runs, the status bar says why
        selectNames({"sub one"});
        v->selectionModel()->setCurrentIndex(rowByName(v, v->rootIndex(), "sub one"), QItemSelectionModel::NoUpdate);
        l->runCommand(prog + " {f!}", {});
        CHECK(runs == 4 && l->findChild<QStatusBar*>("windowStatus")->currentMessage().contains("{f!}"));
        l->runCommand(prog + " x {f?}", {});   // optional: runs without it
        CHECK(runs == 5 && gotArgs == QStringList{"x"});
        CommandRegistry::setExternalHook({});

        // console programs write into the Program Output window (also with @output); stdout and stderr
        CHECK(CommandRegistry::isExternalLine("@output " + prog + " x") && CommandRegistry::isExternalLine("@detach " + prog));
        selectNames({"a.txt", "b c.txt"});
#ifdef Q_OS_WIN
        CHECK(ProgramOutput::isConsoleProgram(program));
        const QString notepad = QStandardPaths::findExecutable("notepad");
        if (!notepad.isEmpty()) CHECK(!ProgramOutput::isConsoleProgram(notepad));
        l->runCommand("cmd /c echo hello {F!}", {});
#else
        l->runCommand("@output sh -c \"echo hello $0 $1\" {F!}", {});
#endif
        CHECK(waitFor([] { return !ProgramOutput::running() && ProgramOutput::text().contains("exit code 0"); }, 10000));
        CHECK(ProgramOutput::text().contains("hello") && ProgramOutput::text().contains("b c.txt"));
        auto* outWin = ProgramOutputWindow::instance(false);
        CHECK(outWin && outWin->isVisible() && outWin->findChild<QPushButton*>("programOutputStop")
              && !outWin->findChild<QPushButton*>("programOutputStop")->isEnabled());
#ifdef Q_OS_WIN
        l->runCommand("cmd /c dir nosuchfile_xyz", {});   // "File Not Found" on stderr, exit code 1
#else
        l->runCommand("@output sh -c \"ls nosuchfile_xyz\"", {});
#endif
        CHECK(waitFor([] { return !ProgramOutput::running()
                                  && (ProgramOutput::text().contains("exit code 1") || ProgramOutput::text().contains("exit code 2")); }, 10000));
        if (outWin) {
            outWin->findChild<QPushButton*>("programOutputClear")->click();
            CHECK(ProgramOutput::text().isEmpty());
            outWin->close();
        }

        // the path field's arrow: folders visited lately, a click goes there
        auto* arrow = p->findChild<QToolButton*>("pathHistory");   // this pane's (the other side's stays after dual-pane)
        CHECK(arrow && arrow->isVisible() && arrow->parentWidget() == p->pathBar());   // inside the field
        CHECK(p->findChild<QAction*>("pathEditHistory"));   // and in the text field while typing
        p->goTo(R + "/codes/sub2");
        CHECK(waitFor([&] { return p->path() == QDir::cleanPath(R + "/codes/sub2"); }));
        QMenu* hm = p->historyMenu(nullptr);
        QStringList targets;
        for (QAction* a : hm->actions()) if (a->data().isValid()) targets << a->data().toString();
        CHECK(targets.value(0) == QDir::cleanPath(R + "/codes/sub2") && targets.contains(QDir::cleanPath(R + "/codes")));
        for (QAction* a : hm->actions())
            if (a->data().toString() == QDir::cleanPath(R + "/codes")) { a->trigger(); break; }
        CHECK(waitFor([&] { return p->path() == QDir::cleanPath(R + "/codes"); }));
        CHECK(hm->findChild<QAction*>("clearPathHistory"));
        delete hm;
        l->close();
    }

    // ------------------------------------------------------------ 4b. other mouse buttons
    QDir().mkpath(R + "/m/sub");
    touch(R + "/m/f.txt");
    {
        Window* l = Window::openNew(R + "/m");
        l->resize(800, 600);
        FilePane* p = l->source();
        QTreeView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 2; }));
        settle();
        QPersistentModelIndex sub = rowByName(v, v->rootIndex(), "sub");
        const QPersistentModelIndex file = rowByName(v, v->rootIndex(), "f.txt");
        v->selectionModel()->select(file, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);

        // middle on a folder: new tab there; the selection in the old pane is untouched
        QTest::mouseClick(v->viewport(), Qt::MiddleButton, {}, onName(v, sub));
        CHECK(l->tabs()->count() == 2 && l->source()->path() == QDir::cleanPath(R + "/m/sub"));
        CHECK(p->selectedPaths() == QStringList{QDir::cleanPath(R + "/m/f.txt")});

        // back / forward buttons: folder history, on a row, on empty space and on the window itself
        FilePane* p2 = l->source();
        QTreeView* v2 = p2->view();
        p2->goTo(R + "/m");
        CHECK(p2->path() == QDir::cleanPath(R + "/m"));
        settle();
        QTest::mouseClick(v2->viewport(), Qt::BackButton, {}, QPoint(40, v2->viewport()->height() - 8));
        CHECK(p2->path() == QDir::cleanPath(R + "/m/sub"));
        QTest::mouseClick(v2->viewport(), Qt::ForwardButton, {}, QPoint(40, v2->viewport()->height() - 8));
        CHECK(p2->path() == QDir::cleanPath(R + "/m"));
        QTest::mouseClick(l, Qt::BackButton, {}, QPoint(5, 5));
        CHECK(p2->path() == QDir::cleanPath(R + "/m/sub"));

        // a configured right button on a file; an unconfigured button does nothing special
        DisplayConfig c = DisplayConfig::defaults();
        c.setMouseAction("file", "right", {"nav.goto", {{"path", R + "/m/sub"}}});
        c.setMouseAction("folder", "middle", {});
        p->applyDisplay(c);
        l->tabs()->setCurrentIndex(0);
        settle();
        sub = rowByName(v, v->rootIndex(), "sub");
        QTest::mouseClick(v->viewport(), Qt::MiddleButton, {}, onName(v, sub));
        CHECK(l->tabs()->count() == 2);
        QTest::mouseClick(v->viewport(), Qt::RightButton, {}, onName(v, rowByName(v, v->rootIndex(), "f.txt")));
        CHECK(p->path() == QDir::cleanPath(R + "/m/sub"));

        // tab: middle button closes the clicked tab (not the current one)
        WindowTabBar* bar = l->tabs()->tabBar();
        QWidget* second = l->tabs()->widget(1);
        l->tabs()->setCurrentIndex(0);
        QTest::mouseClick(bar, Qt::MiddleButton, {}, bar->tabRect(1).center());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(l->tabs()->count() == 1 && l->tabs()->indexOf(second) < 0);
        l->close();
    }

    // ------------------------------------------------------------ 4b2. select by clicking the name only
    QDir().mkpath(R + "/s/folder");
    touch(R + "/s/a-file.txt");
    {
        Window* l = Window::openNew(R + "/s");
        l->resize(900, 600);
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 2; }));
        settle();
        const QModelIndex file = rowByName(v, v->rootIndex(), "a-file.txt");
        const QModelIndex folder = rowByName(v, v->rootIndex(), "folder");
        const QPoint onName = v->visualRect(file).topLeft() + QPoint(30, 4);
        const QPoint inRow(v->viewport()->width() - 20, v->visualRect(file).center().y());   // far right, same row
        const QPoint folderRow(v->viewport()->width() - 20, v->visualRect(folder).center().y());

        // default: only the name selects (Preferences > Mouse); "row": anywhere in the row
        CHECK(v->selectByName());
        DisplayConfig c = DisplayConfig::defaults();
        c.selectByName = false;
        p->applyDisplay(c);
        CHECK(!v->selectByName() && v->indexAt(inRow).isValid());
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, inRow);
        CHECK(p->selectedPaths().size() == 1);

        c.selectByName = true;
        p->applyDisplay(c);
        CHECK(v->selectByName());
        CHECK(v->indexAt(onName).isValid() && !v->indexAt(inRow).isValid());
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, inRow);       // the rest of the row = empty: deselects
        CHECK(p->selectedPaths().isEmpty());
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, onName);
        CHECK(p->selectedPaths() == QStringList{QDir::cleanPath(R + "/s/a-file.txt")});

        // double-click and the other buttons follow the same rule
        QTest::mouseClick(v->viewport(), Qt::MiddleButton, {}, folderRow);  // empty space: no middle action
        CHECK(l->tabs()->count() == 1);
        dblClick(v->viewport(), folderRow);                                  // empty space: parent folder
        CHECK(p->path() == QDir::cleanPath(R));
        p->goBack();
        CHECK(DisplayConfig::fromJson(c.toJson()).selectByName);
        CHECK(DisplayConfig::defaults().selectByName);
        CHECK(!DisplayConfig::fromJson(QJsonObject{{"selectBy", "row"}}).selectByName);
        l->close();
    }

    // ------------------------------------------------------------ 4b1. sizes after copying and moving
    // The system tells the list that a file appeared (often still empty), but not when it grew: once a job
    // ends, the folders it wrote to are read again, so sizes are right.
    QDir().mkpath(R + "/cp/src");
    QDir().mkpath(R + "/cp/dst");
    for (int i = 0; i < 30; ++i) touch(R + QString("/cp/dst/old%1.txt").arg(i, 2, 10, QChar('0')));
    {
        const QByteArray big(3 * 1024 * 1024, 'x');
        for (const char* n : {"big1.bin", "big2.bin", "moved.bin"}) {
            QFile f(R + "/cp/src/" + n);
            CHECK(f.open(QIODevice::WriteOnly) && f.write(big) == big.size());
        }
        Window* l = Window::openNew(R + "/cp/dst");
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 30; }));
        settle();
        const QModelIndex keep = rowByName(v, v->rootIndex(), "old05.txt");
        v->selectionModel()->setCurrentIndex(keep, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        auto* fm = qobject_cast<QFileSystemModel*>(qobject_cast<QAbstractProxyModel*>(v->model())->sourceModel());
        auto sizeOf = [&](const QString& name) { return fm ? fm->size(fm->index(R + "/cp/dst/" + name)) : -1; };
        // one job at a time, nothing else changing in the folder afterwards (the last file of a job stayed at 0)
        for (const QString& n : {QString("big1.bin"), QString("big2.bin")}) {
            JobQueue::instance().enqueue(new Job(Job::Copy, {R + "/cp/src/" + n}, R + "/cp/dst"));
            CHECK(waitFor([] { return !JobQueue::instance().hasActiveJobs(); }, 20000));
            CHECK(waitFor([&] { return sizeOf(n) == big.size(); }, 3000));
            std::printf("size of %s after copying: %lld\n", qPrintable(n), sizeOf(n));
        }
        JobQueue::instance().enqueue(new Job(Job::Move, {R + "/cp/src/moved.bin"}, R + "/cp/dst"));
        CHECK(waitFor([] { return !JobQueue::instance().hasActiveJobs(); }, 20000));
        CHECK(waitFor([&] { return sizeOf("moved.bin") == big.size(); }, 3000));
        // reading the folder again keeps the focus and the selection
        CHECK(v->currentIndex().siblingAtColumn(0).data().toString() == "old05.txt" && p->selectedPaths().size() == 1);
        l->close();
    }

    // ------------------------------------------------------------ 4b2. many items (deleting thousands of files)
    QDir().mkpath(R + "/many/sub");
    for (int i = 0; i < 40; ++i) touch(R + QString("/many/f%1.txt").arg(i, 2, 10, QChar('0')));
    touch(R + "/many/noext");
    {
        Window* l = Window::openNew(R + "/many");
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 42; }));
        settle();
        // the selected rows from the selection's ranges are the ones selectedRows gives, in pieces too
        auto same = [&] {
            QSet<QModelIndex> a, b;
            for (const QModelIndex& i : p->selectedRowIndexes()) a.insert(i);
            for (const QModelIndex& i : v->selectionModel()->selectedRows(0)) b.insert(i);
            return a == b && p->selectedRowIndexes().size() == b.size();
        };
        p->selectAll();
        CHECK(p->selectedRowIndexes().size() == 42 && same());
        v->selectionModel()->select(v->model()->index(5, 0, v->rootIndex()), QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
        v->selectionModel()->select(v->model()->index(20, 0, v->rootIndex()), QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
        CHECK(p->selectedRowIndexes().size() == 40 && same() && p->selectedPaths().size() == 40);
        CHECK(p->stats().selFiles + p->stats().selDirs == 40);
        // the Type text comes from a cache per extension, and is what Qt says
        auto* fm = qobject_cast<QFileSystemModel*>(qobject_cast<QAbstractProxyModel*>(v->model())->sourceModel());
        CHECK(fm && fm->iconProvider());
        if (fm && fm->iconProvider()) {
            QAbstractFileIconProvider qt;
            const QFileInfo txt(R + "/many/f01.txt"), none(R + "/many/noext"), dir(R + "/many/sub");
            CHECK(fm->iconProvider()->type(txt) == qt.type(txt) && !qt.type(txt).isEmpty());
            CHECK(fm->iconProvider()->type(none) == qt.type(none));
            CHECK(fm->iconProvider()->type(dir) == qt.type(dir));
            const QModelIndex row = fm->index(R + "/many/f02.txt");
            CHECK(fm->type(row) == qt.type(QFileInfo(R + "/many/f02.txt")));
        }
        l->close();
        // the file log tells its listeners once for many entries added at once
        int notices = 0;
        auto conn = QObject::connect(FileLog::Notifier::instance(), &FileLog::Notifier::changed, [&] { ++notices; });
        settle(50);
        notices = 0;
        for (int i = 0; i < 200; ++i) FileLog::add("delete", R + QString("/many/gone%1").arg(i), {}, "ok");
        settle(50);
        CHECK(notices == 1);
        FileLog::add("delete", R + "/many/later", {}, "ok");   // a later one: a new notice
        settle(50);
        CHECK(notices == 2);
        QObject::disconnect(conn);
    }

    // ------------------------------------------------------------ 4b3. filter bar
    touch(R + "/f/readme.txt");
    touch(R + "/f/notes.TXT");
    touch(R + "/f/image.png");
    touch(R + "/f/docs/manual.txt");
    touch(R + "/f/docs/cover.png");
    QDir().mkpath(R + "/f/build");
    {
        FilePane pane(R + "/f");
        pane.resize(700, 400);
        pane.show();
        FileView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 5; }));
        auto* bar = pane.findChild<QWidget*>("filterBar");
        auto* edit = pane.findChild<QLineEdit*>("filterEdit");
        auto* showAll = pane.findChild<QCheckBox*>("filterShowAll");
        auto label = [&](const char* n) { return pane.findChild<QLabel*>(n)->text(); };
        CHECK(bar && edit && showAll && bar->isHidden());

        // typing "*" in the list opens the bar and focuses it; typing filters live
        v->setFocus();
        QTest::keyClick(v, Qt::Key_Asterisk, {}, -1);
        CHECK(pane.filterBarVisible());
        QTest::keyClicks(edit, "txt");
        CHECK(rowNames(v, v->rootIndex()) == (QStringList{"notes.TXT", "readme.txt"}));   // case-insensitive, folders too
        CHECK(label("filterFiles") == "2" && label("filterDirs") == "0");
        CHECK(label("filterHiddenFiles") == "1" && label("filterHiddenDirs") == "2");
        CHECK(waitFor([&] { const auto s = pane.stats(); return s.totFiles == 2 && s.totDirs == 0; }));

        // wildcards match the whole name
        edit->setText("*.png");
        CHECK(rowNames(v, v->rootIndex()) == QStringList{"image.png"});
        edit->setText("re*");
        CHECK(rowNames(v, v->rootIndex()) == QStringList{"readme.txt"});

        // Show everything: all entries for now, the text stays
        showAll->setChecked(true);
        CHECK(v->model()->rowCount(v->rootIndex()) == 5 && edit->text() == "re*");
        showAll->setChecked(false);
        CHECK(v->model()->rowCount(v->rootIndex()) == 1);

        // folders are kept when configured so
        DisplayConfig c = DisplayConfig::defaults();
        c.filterFolders = false;
        pane.applyDisplay(c);
        CHECK(rowNames(v, v->rootIndex()) == (QStringList{"build", "docs", "readme.txt"}));

        // recursive view: a folder with matches inside stays, with only the matches below it
        c.filterFolders = true;
        c.recursiveDepth = 2;
        pane.applyDisplay(c);
        pane.setRecursive(true);
        edit->setText("manual");
        QModelIndex docs;
        CHECK(waitFor([&] { docs = rowByName(v, v->rootIndex(), "docs"); return docs.isValid() && rowByName(v, docs, "manual.txt").isValid(); }));
        CHECK(rowNames(v, v->rootIndex()) == QStringList{"docs"});
        CHECK(rowNames(v, docs) == QStringList{"manual.txt"});
        pane.setRecursive(false);

        // Esc clears and closes; the text is in the history next time
        QTest::keyClick(edit, Qt::Key_Escape);
        CHECK(!pane.filterBarVisible() && pane.filterText().isEmpty());
        CHECK(v->model()->rowCount(v->rootIndex()) == 5);
        pane.openFilterBar();
        auto* combo = pane.findChild<QComboBox*>("filterCombo");
        CHECK(combo->count() >= 1 && combo->itemText(0) == "manual" && edit->text().isEmpty());
        QTest::keyClick(edit, Qt::Key_Escape);

        // like a real keyboard: keys go to the focus widget (the combo box, not its line edit)
        pane.activateWindow();
        v->setFocus();
        QTest::keyClick(v, Qt::Key_Asterisk, {}, -1);
        CHECK(pane.filterBarVisible());
        QWidget* fw = QApplication::focusWidget();
        CHECK(fw == combo || fw == edit);
        QTest::keyClicks(fw, "re");
        CHECK(pane.filterText() == "re");
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
        CHECK(!pane.filterBarVisible() && pane.filterText().isEmpty());
        CHECK(QApplication::focusWidget() == v);   // back in the list
        // Enter from the focus widget keeps the filter and goes back to the list
        QTest::keyClick(v, Qt::Key_Asterisk, {}, -1);
        QTest::keyClicks(QApplication::focusWidget(), "png");
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
        CHECK(pane.filterBarVisible() && pane.filterText() == "png" && QApplication::focusWidget() == v);
        QTest::keyClick(v, Qt::Key_Escape);
        CHECK(!pane.filterBarVisible());

        // opening an item (here: Enter on a folder) clears the filter; switched off, the filter stays
        {
            const QString home = pane.path();
            auto openDocs = [&] {
                pane.openFilterBar("doc");
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
                CHECK(rowNames(v, v->rootIndex()) == QStringList{"docs"});
                v->setCurrentIndex(rowByName(v, v->rootIndex(), "docs"));
                QTest::keyClick(v, Qt::Key_Return);
                CHECK(waitFor([&] { return pane.path() == QDir::cleanPath(home + "/docs"); }));
            };
            CHECK(c.filterCloseOnAction);
            openDocs();
            CHECK(!pane.filterBarVisible() && pane.filterText().isEmpty());
            pane.goTo(home);
            CHECK(waitFor([&] { return pane.path() == home && v->model()->rowCount(v->rootIndex()) == 5; }));
            c.filterCloseOnAction = false;
            pane.applyDisplay(c);
            openDocs();
            CHECK(pane.filterBarVisible() && pane.filterText() == "doc");
            QTest::keyClick(v, Qt::Key_Escape);
            pane.goTo(home);
            CHECK(waitFor([&] { return pane.path() == home && v->model()->rowCount(v->rootIndex()) == 5; }));
            CHECK(!DisplayConfig::fromJson(c.toJson()).filterCloseOnAction && DisplayConfig::defaults().filterCloseOnAction);
            c.filterCloseOnAction = true;
            pane.applyDisplay(c);

            // pinned, the filter stays when a folder is opened; closing the bar takes the pin away
            pane.openFilterBar("doc");
            pane.setFilterPinned(true);
            CHECK(pane.filterPinned());
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);
            v->setCurrentIndex(rowByName(v, v->rootIndex(), "docs"));
            QTest::keyClick(v, Qt::Key_Return);
            CHECK(waitFor([&] { return pane.path() == QDir::cleanPath(home + "/docs"); }));
            CHECK(pane.filterBarVisible() && pane.filterText() == "doc" && pane.filterPinned());
            QTest::keyClick(v, Qt::Key_Escape);
            CHECK(!pane.filterBarVisible() && !pane.filterPinned());
            pane.openFilterBar();
            CHECK(!pane.filterPinned());
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
            pane.goTo(home);
            CHECK(waitFor([&] { return pane.path() == home && v->model()->rowCount(v->rootIndex()) == 5; }));
        }

        // the drop-down shows the filters remembered while the bar is open (it fills itself when it opens)
        {
            pane.openFilterBar("cover");
            CHECK(combo->findText("cover") < 0);
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Return);   // remembered
            combo->showPopup();
            CHECK(combo->count() >= 1 && combo->itemText(0) == "cover" && pane.filterText() == "cover");
            combo->hidePopup();
            QTest::keyClick(v, Qt::Key_Escape);
            // the history: newest first, no doubles or empty texts, at most 20
            QStringList many{"a", " ", "b", "a"};
            for (int i = 0; i < 30; ++i) many << QString("x%1").arg(i);
            FilePane::setFilterHistory(many);
            const QStringList h = FilePane::filterHistory();
            CHECK(h.size() == 20 && h.at(0) == "a" && h.at(1) == "b" && h.count("a") == 1 && !h.contains(" "));
        }

        // configurable key ("" = off)
        c.filterKey = "#";
        pane.applyDisplay(c);
        v->setFocus();
        QTest::keyClick(v, Qt::Key_Asterisk, {}, -1);
        CHECK(!pane.filterBarVisible());
        QTest::keyClicks(v, "#");
        CHECK(pane.filterBarVisible());
        CHECK(DisplayConfig::fromJson(c.toJson()).filterKey == "#");
    }

    // back in a folder above (Up, Back, the path bar): the subfolder left is selected; switched off, it is not
    {
        FilePane pane(R + "/f");
        pane.resize(700, 400);
        pane.show();
        FileView* v = pane.view();
        auto selectedName = [&] {
            const QModelIndexList rows = v->selectionModel()->selectedRows();
            return rows.size() == 1 && v->currentIndex().row() == rows.first().row() ? rows.first().data().toString() : QString();
        };
        const QString f = QDir::cleanPath(R + "/f");
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 5; }));
        pane.goTo(f + "/docs");
        CHECK(waitFor([&] { return pane.path() == f + "/docs"; }));
        pane.goUp();
        CHECK(waitFor([&] { return pane.path() == f && selectedName() == "docs"; }));
        pane.goTo(f + "/build");
        pane.goBack();
        CHECK(waitFor([&] { return pane.path() == f && selectedName() == "build"; }));
        // opened with Enter, back with Backspace
        v->setFocus();
        v->setCurrentIndex(rowByName(v, v->rootIndex(), "docs"));
        QTest::keyClick(v, Qt::Key_Return);
        CHECK(waitFor([&] { return pane.path() == f + "/docs" && v->model()->rowCount(v->rootIndex()) == 2; }));
        v->setCurrentIndex(rowByName(v, v->rootIndex(), "manual.txt"));
        QTest::keyClick(v, Qt::Key_Backspace);
        CHECK(waitFor([&] { return pane.path() == f && selectedName() == "docs"; }));
        settle();
        CHECK(selectedName() == "docs");
        pane.goTo(f + "/docs");
        pane.goTo(QDir::cleanPath(R));   // two levels up by the path bar: the folder on the way
        CHECK(waitFor([&] { return pane.path() == QDir::cleanPath(R) && selectedName() == "f"; }));
        DisplayConfig c = DisplayConfig::defaults();
        CHECK(c.selectFolderLeft && !DisplayConfig::fromJson(QJsonObject{{"selectFolderLeft", false}}).selectFolderLeft);
        c.selectFolderLeft = false;
        pane.applyDisplay(c);
        CHECK(!pane.display().selectFolderLeft);
        pane.goTo(f + "/docs");
        CHECK(waitFor([&] { return pane.path() == f + "/docs"; }));
        pane.goUp();
        CHECK(waitFor([&] { return pane.path() == f && v->model()->rowCount(v->rootIndex()) == 5; }));
        settle();
        CHECK(selectedName() != "docs");
    }

    // ------------------------------------------------------------ 4b4. right-click context menu (our own; Windows uses Explorer's)
    touch(R + "/k/one.txt");
    touch(R + "/k/two.txt");
    QDir().mkpath(R + "/k/dir");
    {
        Window* l = Window::openNew(R + "/k");
        l->resize(800, 600);
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 3; }));
        settle();
        QStringList entries;
        QMenu* last = nullptr;
        ContextMenu::setTestHook([&](QMenu* m) {
            entries.clear();
            for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->objectName();
            last = m;
            for (QAction* a : m->actions()) if (a->objectName() == "copyPath") a->trigger();
        });
        const QModelIndex one = rowByName(v, v->rootIndex(), "one.txt");
        const QModelIndex two = rowByName(v, v->rootIndex(), "two.txt");

        // right-click on an unselected file: it alone gets selected, the menu is for it
        v->selectionModel()->select(two, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        QTest::mouseClick(v->viewport(), Qt::RightButton, {}, onName(v, one));
        CHECK(last != nullptr);
        CHECK(p->selectedPaths() == QStringList{QDir::cleanPath(R + "/k/one.txt")});
        CHECK(entries.contains("item.open") && entries.contains("file.rename") && entries.contains("file.delete")
              && entries.contains("file.deletePermanent") && entries.contains("file.copy"));
        CHECK(!entries.contains("item.openInNewTab"));   // only for a folder
        CHECK(!entries.contains("openLocation"));        // only in find results
        CHECK(!entries.contains("file.getFolderSize"));
        CHECK(QApplication::clipboard()->text() == QDir::toNativeSeparators(R + "/k/one.txt"));

        // right-click on a selected file keeps the whole selection
        v->selectionModel()->select(two, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        QTest::mouseClick(v->viewport(), Qt::RightButton, {}, onName(v, two));
        CHECK(p->selectedPaths().size() == 2 && !entries.contains("file.rename"));

        // on a folder: open in new tab / window / destination
        QTest::mouseClick(v->viewport(), Qt::RightButton, {}, onName(v, rowByName(v, v->rootIndex(), "dir")));
        CHECK(entries.contains("item.openInNewTab") && entries.contains("item.openInDest"));
        CHECK(entries.contains("file.getFolderSize"));

        // on empty space: the folder's menu (New Folder, Paste, ...), the selection is cleared
        last = nullptr;
        QTest::mouseClick(v->viewport(), Qt::RightButton, {}, QPoint(40, v->viewport()->height() - 8));
        CHECK(last && entries.contains("file.newFolder") && p->selectedPaths().isEmpty());
        // the same menu as a command
        last = nullptr;
        l->runCommand("folder.contextMenu", {});
        CHECK(last && entries.contains("file.newFolder") && entries.contains("file.getFolderSize"));
        CHECK(QApplication::clipboard()->text() == QDir::toNativeSeparators(QDir::cleanPath(R + "/k")));
        // the menu opens when the right button is let go, not on the press
        const QString onePath = QDir::cleanPath(R + "/k/one.txt");
        const QPoint onOne = onName(v, rowByName(v, v->rootIndex(), "one.txt"));
        last = nullptr;
        QTest::mousePress(v->viewport(), Qt::RightButton, {}, onOne);
        CHECK(!last && p->selectedPaths() == QStringList{onePath});
        QTest::mouseRelease(v->viewport(), Qt::RightButton, {}, onOne);
        CHECK(last && entries.contains("file.rename"));
        // moving with the right button held drags the selection instead (with that button): no menu
        int drags = 0;
        Qt::MouseButton dragButton = Qt::NoButton;
        DragImage::setTestHook([&](QAbstractItemView*, Qt::MouseButton b) { ++drags; dragButton = b; });
        last = nullptr;
        QTest::mousePress(v->viewport(), Qt::RightButton, {}, onOne);
        {
            const QPoint to = onOne + QPoint(0, QApplication::startDragDistance() + 5);
            QMouseEvent mv(QEvent::MouseMove, QPointF(to), v->viewport()->mapToGlobal(QPointF(to)),
                           Qt::NoButton, Qt::RightButton, Qt::NoModifier);
            QApplication::sendEvent(v->viewport(), &mv);
        }
        QTest::mouseRelease(v->viewport(), Qt::RightButton, {}, onOne);
        CHECK(drags == 1 && dragButton == Qt::RightButton && !last);
        // from empty space no drag: the menu on release
        QTest::mousePress(v->viewport(), Qt::RightButton, {}, QPoint(40, v->viewport()->height() - 8));
        {
            const QPoint to(40, v->viewport()->height() - 30);
            QMouseEvent mv(QEvent::MouseMove, QPointF(to), v->viewport()->mapToGlobal(QPointF(to)),
                           Qt::NoButton, Qt::RightButton, Qt::NoModifier);
            QApplication::sendEvent(v->viewport(), &mv);
        }
        QTest::mouseRelease(v->viewport(), Qt::RightButton, {}, QPoint(40, v->viewport()->height() - 30));
        CHECK(drags == 1 && last && entries.contains("file.newFolder"));
        DragImage::setTestHook({});
        // a drop dragged with the right button asks: Copy here / Move here, the proposal first and default
        {
            QString pick = "dropCopy";
            QString firstEntry, defaultEntry;
            ContextMenu::setTestHook([&](QMenu* m) {
                last = m;
                firstEntry.clear();
                for (QAction* a : m->actions()) if (!a->isSeparator() && firstEntry.isEmpty()) firstEntry = a->objectName();
                defaultEntry = m->defaultAction() ? m->defaultAction()->objectName() : QString();
                for (QAction* a : m->actions()) if (a->objectName() == pick) a->trigger();
            });
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(R + "/k/two.txt")});
            const QPoint at = onName(v, rowByName(v, v->rootIndex(), "dir"));
            int asked = -1;
            auto c = QObject::connect(v, &FileView::filesDropped,
                                      [&](const QStringList&, const QString&, Qt::DropAction, bool ask) { asked = ask; });
            QDragEnterEvent enter(dragPos(at), Qt::CopyAction | Qt::MoveAction, &mime, Qt::RightButton, {});
            QApplication::sendEvent(v->viewport(), &enter);
            QDragMoveEvent move(dragPos(at), Qt::CopyAction | Qt::MoveAction, &mime, Qt::RightButton, {});
            QApplication::sendEvent(v->viewport(), &move);
            last = nullptr;
            QDropEvent drop(QPointF(at), Qt::CopyAction | Qt::MoveAction, &mime, Qt::NoButton, {});   // the button is up by now
            QApplication::sendEvent(v->viewport(), &drop);
            CHECK(asked == 1);
            CHECK(waitFor([&] { return last != nullptr; }));
            CHECK(firstEntry == "dropMove" && defaultEntry == "dropMove");   // same drive: move is proposed
            CHECK(waitFor([&] { return QFile::exists(R + "/k/dir/two.txt"); }) && QFile::exists(R + "/k/two.txt"));
            // Cancel: nothing happens
            pick = "dropCancel";
            last = nullptr;
            emit v->filesDropped({R + "/k/one.txt"}, R + "/k/dir", Qt::MoveAction, true);
            CHECK(waitFor([&] { return last != nullptr; }));
            settle(300);
            CHECK(QFile::exists(R + "/k/one.txt") && !QFile::exists(R + "/k/dir/one.txt"));
            // a left-button drop does not ask
            asked = -1;
            last = nullptr;
            QMimeData lmime;   // another file: two.txt is there already (a conflict dialog would wait)
            lmime.setUrls({QUrl::fromLocalFile(R + "/k/one.txt")});
            QDragEnterEvent lenter(dragPos(at), Qt::CopyAction, &lmime, Qt::LeftButton, {});
            QApplication::sendEvent(v->viewport(), &lenter);
            QDropEvent ldrop(QPointF(at), Qt::CopyAction, &lmime, Qt::NoButton, {});
            QApplication::sendEvent(v->viewport(), &ldrop);
            settle();
            CHECK(asked == 0 && !last);
            CHECK(waitFor([&] { return QFile::exists(R + "/k/dir/one.txt"); }));
            QObject::disconnect(c);
            QFile::remove(R + "/k/dir/one.txt");
            QFile::remove(R + "/k/dir/two.txt");
        }
        ContextMenu::setTestHook({});
        l->close();
    }
    // files dropped on a folder of the path bar go into that folder (here: moved one up)
    {
        touch(R + "/k/dir/up.txt");
        Window* l = Window::openNew(R + "/k/dir");
        l->resize(800, 600);
        FilePane* p = l->source();
        CHECK(waitFor([&] { return p->view()->model()->rowCount(p->view()->rootIndex()) == 1; }));
        settle();
        auto* bar = p->findChild<PathBar*>("pathBar");
        QToolButton* k = nullptr;
        if (bar) for (auto* b : bar->findChildren<QToolButton*>("crumb"))
            if (QDir::cleanPath(b->property("dirPath").toString()) == QDir::cleanPath(R + "/k")) k = b;
        CHECK(bar && k && !k->isHidden());
        if (bar && k) {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(R + "/k/dir/up.txt")});
            const QPoint free(bar->width() - 40, bar->height() / 2);   // free space: nothing to drop on
            QDragMoveEvent off(dragPos(free), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(bar, &off);
            CHECK(!off.isAccepted());
            const QPoint at = k->geometry().center();
            QDragEnterEvent enter(dragPos(at), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(bar, &enter);
            CHECK(enter.isAccepted() && enter.dropAction() == Qt::MoveAction && k->isDown());
            CHECK(DragImage::dropLabelText().contains("k"));
            QDropEvent drop(QPointF(at), Qt::CopyAction | Qt::MoveAction, &mime, Qt::NoButton, {});
            QApplication::sendEvent(bar, &drop);
            CHECK(drop.isAccepted() && !k->isDown());
            CHECK(waitFor([&] { return QFile::exists(R + "/k/up.txt") && !QFile::exists(R + "/k/dir/up.txt"); }));
        }
        QFile::remove(R + "/k/up.txt");
        l->close();
    }

    // ------------------------------------------------------------ 4c. tabs between windows
    {
        Window* a = Window::openNew(R + "/m");
        a->newTab(R + "/m/sub");
        Window* b = Window::openNew(R);
        CHECK(a->tabs()->count() == 2 && b->tabs()->count() == 1);
        auto* moving = qobject_cast<FolderTab*>(a->tabs()->widget(1));

        // a real drop event, as the window system delivers it, onto b's tab row before its first tab
        std::unique_ptr<QMimeData> mime(Window::tabMimeData(moving));
        WindowTabBar* bbar = b->tabs()->tabBar();
        const QPoint at = bbar->mapTo(b, bbar->tabRect(0).center());
        QDragEnterEvent enter(dragPos(at), Qt::MoveAction, mime.get(), Qt::LeftButton, {});
        QApplication::sendEvent(b, &enter);
        CHECK(enter.isAccepted());
        QDropEvent drop(QPointF(at), Qt::MoveAction, mime.get(), Qt::LeftButton, {});
        QApplication::sendEvent(b, &drop);
        CHECK(drop.isAccepted());
        CHECK(a->tabs()->count() == 1 && b->tabs()->count() == 2);
        CHECK(b->tabs()->widget(0) == moving && b->currentTab() == moving);
        CHECK(b->source()->path() == QDir::cleanPath(R + "/m/sub"));   // keeps its folder and history

        // the moved tab now talks to its new window: double-click on empty space goes up, title follows
        settle();
        FilePane* mp = moving->source();
        dblClick(mp->view()->viewport(), QPoint(40, mp->view()->viewport()->height() - 8));
        CHECK(mp->path() == QDir::cleanPath(R + "/m"));
        CHECK(b->tabs()->tabText(0) == "m");
        CHECK(b->windowTitle().startsWith(QDir::toNativeSeparators(R + "/m")));

        // garbage or stale tab data is refused
        QMimeData bogus;
        bogus.setData(WindowTabBar::kMime, "12345");
        QDragEnterEvent enter2(dragPos(at), Qt::MoveAction, &bogus, Qt::LeftButton, {});
        QApplication::sendEvent(b, &enter2);
        CHECK(!enter2.isAccepted());

        // dragging a tab vertically away from the bar starts the drag between windows (sideways = reorder)
        {
            TabArea area;
            QWidget p1, p2;
            area.addTab(&p1, "one");
            area.addTab(&p2, "two");
            area.resize(400, 300);
            area.show();
            settle(50);
            QSignalSpy spy(&area, &TabArea::tabDraggedOut);
            WindowTabBar* tb = area.tabBar();
            const QPoint start = tb->tabRect(1).center();
            QTest::mousePress(tb, Qt::LeftButton, {}, start);
            QMouseEvent side(QEvent::MouseMove, QPointF(start + QPoint(10, 0)), tb->mapToGlobal(QPointF(start + QPoint(10, 0))),
                             Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(tb, &side);
            CHECK(spy.isEmpty());
            const QPoint away = start + QPoint(0, 4 * tb->height());
            QMouseEvent out(QEvent::MouseMove, QPointF(away), tb->mapToGlobal(QPointF(away)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(tb, &out);
            CHECK(spy.size() == 1 && spy.value(0).value(0).toInt() == 1);
            QTest::mouseRelease(tb, Qt::LeftButton, {}, away);
            CHECK(tb->plusIndex() == tb->count() - 1);
            area.removeTab(1);
            area.removeTab(0);
        }

        // a tab dragged out to nowhere becomes a window of its own
        const int before = Window::all().size();
        Window* c = b->detachTab(moving, QPoint(300, 300));
        CHECK(c && Window::all().size() == before + 1 && c->currentTab() == moving && b->tabs()->count() == 1);
        CHECK(!b->detachTab(qobject_cast<FolderTab*>(b->tabs()->widget(0)), QPoint()));   // a lone tab stays

        // moving the last tab away closes the old window
        QPointer<Window> pa(a);
        a->moveTabTo(qobject_cast<FolderTab*>(a->tabs()->widget(0)), c);
        CHECK(waitFor([&] { QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); return pa.isNull(); }));
        CHECK(c->tabs()->count() == 2);
        b->close();
        c->close();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    // ------------------------------------------------------------ 5. "+" sits right after the last tab
    {
        Window* l = Window::openNew(R);
        l->resize(900, 600);
        settle(150);
        TabArea* ta = l->tabs();
        WindowTabBar* bar = ta->tabBar();
        // the "+" is the bar's last tab: same height as a folder tab, directly after the last real tab
        auto plusOk = [&] {
            const int p = bar->plusIndex();
            return p == bar->count() - 1 && p == ta->count()
                && bar->tabRect(p).left() == bar->tabRect(p - 1).right() + 1
                && bar->tabRect(p).height() == bar->tabRect(p - 1).height()
                && bar->tabRect(p).width() < bar->tabRect(p - 1).width();
        };
        CHECK(ta->count() == 1 && bar->count() == 2);
        CHECK(plusOk());
        CHECK(!bar->tabButton(bar->plusIndex(), QTabBar::RightSide));   // not closable
        CHECK(bar->tabRect(bar->plusIndex()).right() < ta->width() / 2);   // not in the far corner

        QTest::mouseClick(bar, Qt::LeftButton, {}, bar->tabRect(bar->plusIndex()).center());
        settle(100);
        CHECK(ta->count() == 2);
        CHECK(ta->currentIndex() == 1 && bar->currentIndex() == 1);      // the new tab, never the "+"
        CHECK(plusOk());

        // keyboard/programmatic selection of the "+" tab bounces back to a real tab
        bar->setCurrentIndex(bar->plusIndex());
        CHECK(bar->currentIndex() != bar->plusIndex() && ta->currentWidget() != nullptr);
        // a tab moved behind the "+" goes back in front of it
        bar->moveTab(0, bar->plusIndex());
        CHECK(plusOk());

        // closing a tab and moving tabs keeps pages and tabs paired
        QWidget* second = ta->widget(1);
        bar->moveTab(1, 0);
        CHECK(ta->widget(0) == second);
        ta->setCurrentIndex(0);
        CHECK(ta->currentWidget() == second && l->currentTab() == second);
        emit bar->tabCloseRequested(0);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(ta->count() == 1 && ta->currentWidget() != second && l->currentTab() != nullptr);
        CHECK(plusOk());
        emit bar->tabCloseRequested(bar->plusIndex());   // the "+" itself cannot be closed
        CHECK(ta->count() == 1 && bar->plusIndex() == 1);

        // the status bar sits under the file display, right of the drive bar, and is flat
        auto* sb = l->findChild<QStatusBar*>("windowStatus");
        QToolBar* drives = nullptr;
        for (QToolBar* t : l->findChildren<QToolBar*>()) if (t->objectName() == "drives") drives = t;
        CHECK(sb && drives && sb->parentWidget() == l->findChild<QWidget*>("leftSide"));   // under the left side's tabs
        CHECK(l->findChildren<QStatusBar*>().size() == 2);           // one per side, no full-width one
        CHECK(l->statusBarOf(1) && l->statusBarOf(1)->isHidden() == false && !l->statusBarOf(1)->isVisible());   // the right one: with its side
        if (sb && drives) {
            CHECK(sb->mapTo(l, QPoint(0, 0)).x() >= drives->geometry().right());
            CHECK(sb->mapTo(l, QPoint(0, 0)).x() == ta->mapTo(l, QPoint(0, 0)).x());   // lines up with the tabs
            CHECK(sb->styleSheet().contains("border:none"));
        }
        l->close();
    }

    // ------------------------------------------------------------ 6. recursive view
    touch(R + "/r/top.txt");
    touch(R + "/r/d1/f1.txt");
    touch(R + "/r/d1/d2/f2.txt");
    touch(R + "/r/d1/d2/d3/f3.txt");
    touch(R + "/r/link-target/t.txt");
    {
        FilePane pane(R + "/r");
        pane.resize(600, 500);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 3; }));
        CHECK(!pane.isRecursive() && !v->rootIsDecorated());

        DisplayConfig c = DisplayConfig::defaults();
        c.recursiveDepth = 2;
        pane.applyDisplay(c);
        pane.setRecursive(true);
        CHECK(v->rootIsDecorated());

        QPersistentModelIndex d1, d2, d3;   // the recursive view keeps loading and re-sorting meanwhile
        CHECK(waitFor([&] {
            d1 = rowByName(v, v->rootIndex(), "d1");
            d2 = d1.isValid() ? rowByName(v, d1, "d2") : QModelIndex();
            return d2.isValid() && rowByName(v, d2, "f2.txt").isValid();
        }));
        CHECK(v->isExpanded(d1) && v->isExpanded(d2));
        d3 = rowByName(v, d2, "d3");
        CHECK(d3.isValid() && !v->isExpanded(d3));          // level 3 > depth 2: listed, not opened
        // folders first at every level, the content of a folder right below it, indented
        CHECK(rowNames(v, d1) == (QStringList{"d2", "f1.txt"}));
        settle();
        const QPersistentModelIndex f1 = rowByName(v, d1, "f1.txt");
        CHECK(v->visualRect(f1).left() > v->visualRect(d1).left());
        CHECK(v->visualRect(f1).top() > v->visualRect(d1).top());
        CHECK(v->visualRect(rowByName(v, v->rootIndex(), "top.txt")).top() > v->visualRect(f1).top());

        // stats count everything that is shown
        CHECK(waitFor([&] { const auto s = pane.stats(); return s.totFiles == 4 && s.totDirs == 4; }));
        // (top.txt, f1, f2, t.txt; d1, d2, d3, link-target)

        // the arrows still open deeper levels by hand
        const QPersistentModelIndex pd3 = rowByName(v, rowByName(v, rowByName(v, v->rootIndex(), "d1"), "d2"), "d3");
        v->expand(pd3);
        CHECK(waitFor([&] { return rowByName(v, pd3, "f3.txt").isValid(); }));

        // dropping onto a file inside a subfolder targets that subfolder
        // (drop target logic is exercised through the view in dndtest; here only the mapping)

        // navigating keeps the mode and expands the new folder too
        pane.goTo(R + "/r/d1");
        QModelIndex nd2;
        CHECK(waitFor([&] { nd2 = rowByName(v, v->rootIndex(), "d2"); return nd2.isValid() && v->isExpanded(nd2); }));

        pane.setRecursive(false);
        CHECK(!v->rootIsDecorated() && !v->isExpanded(nd2));
        CHECK(waitFor([&] { const auto s = pane.stats(); return s.totFiles == 1 && s.totDirs == 1; }));
    }

    // ------------------------------------------------------------ 7. recursive view as a window command
    {
        Window* l = Window::openNew(R + "/r");
        QAction* rec = nullptr;
        for (QAction* a : l->findChildren<QAction*>())
            if (a->property("commandId").toString() == "view.recursive") { rec = a; break; }
        CHECK(rec != nullptr && rec->isCheckable());
        if (rec) {
            rec->setChecked(true);
            CHECK(l->source()->isRecursive());
            l->newTab(R);                                 // a new tab starts flat: the button follows
            CHECK(!rec->isChecked() && !l->source()->isRecursive());
            l->tabs()->setCurrentIndex(0);
            CHECK(rec->isChecked());
        }
        l->close();
    }

    // ------------------------------------------------------------ 7b. View menu: Recursive View and Folders First, synced per pane
    {
        auto viewMenuCommands = [](const QJsonObject& cfg) {
            QStringList l;
            for (const QJsonValue& b : cfg["toolbars"].toArray())
                if (b.toObject()["id"] == "menus")
                    for (const QJsonValue& m : b.toObject()["items"].toArray())
                        if (m.toObject()["label"] == "View")
                            for (const QJsonValue& e : m.toObject()["items"].toArray()) l << e.toObject()["command"].toString();
            return l;
        };
        auto folderMenuCommands = [](const QJsonObject& cfg) {
            QStringList l;
            for (const QJsonValue& b : cfg["toolbars"].toArray())
                if (b.toObject()["id"] == "menus")
                    for (const QJsonValue& m : b.toObject()["items"].toArray())
                        if (m.toObject()["label"] == "Folder")
                            for (const QJsonValue& e : m.toObject()["items"].toArray())
                                l << (e.toObject()["type"] == "menu" ? e.toObject()["label"].toString() : e.toObject()["command"].toString());
            return l;
        };
        // config v25: what is shown of a folder is in the Folder menu, View has the view modes
        CHECK(viewMenuCommands(ToolbarBuilder::defaultConfig()) == (QStringList{"view.details", "view.list", "view.smallIcons", "view.thumbnails"}));
        CHECK(folderMenuCommands(ToolbarBuilder::defaultConfig())
              == (QStringList{"nav.refresh", "", "view.showHidden", "view.recursive", "view.foldersFirst", "Sort By", "view.filter"}));
        // the default keys: Del = trash, Shift+Del = delete permanently
        CHECK(ToolbarBuilder::commandShortcut(ToolbarBuilder::defaultConfig(), "file.delete") == "Del");
        CHECK(ToolbarBuilder::commandShortcut(ToolbarBuilder::defaultConfig(), "file.deletePermanent") == "Shift+Del");

        Window* l = Window::openNew(R + "/c");
        QAction *rec = nullptr, *ff = nullptr;
        for (QAction* a : l->findChildren<QAction*>()) {
            if (a->property("commandId") == "view.recursive" && !rec) rec = a;
            if (a->property("commandId") == "view.foldersFirst" && !ff) ff = a;
        }
        CHECK(rec && ff && ff->isCheckable());
        QAction *trash = nullptr, *perm = nullptr;
        for (QAction* a : l->findChildren<QAction*>()) {
            if (a->property("commandId") == "file.delete" && !a->shortcut().isEmpty()) trash = a;
            if (a->property("commandId") == "file.deletePermanent" && !a->shortcut().isEmpty()) perm = a;
        }
        CHECK(trash && trash->shortcut() == QKeySequence(QKeySequence::Delete));
        CHECK(perm && perm->shortcut() == QKeySequence("Shift+Del"));
        if (ff && rec) {
            CHECK(ff->isChecked() && !rec->isChecked());   // default: folders first, flat
            ff->setChecked(false);
            CHECK(!l->source()->foldersFirst());
            l->newTab(R + "/c");                           // new tab: default again
            CHECK(ff->isChecked());
            l->tabs()->setCurrentIndex(0);
            CHECK(!ff->isChecked());
            l->source()->setFoldersFirst(true);            // changed elsewhere (header menu): menu follows
            CHECK(ff->isChecked());
        }
        l->close();
        QFile::remove(ToolbarBuilder::userConfigPath());
    }

    // ------------------------------------------------------------ 8. preferences dialog
    {
        Window* l = Window::openNew(R + "/c");
        auto& dlg = *new PreferencesDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        CHECK(dlg.currentDisplay() == DisplayConfig::defaults());   // unchanged dialog = unchanged config
        CHECK(dlg.currentPage() == "columns");

        auto* avail = dlg.findChild<QTreeWidget*>("availableFields");
        auto* shown = dlg.findChild<QTreeWidget*>("displayedFields");
        auto* add = dlg.findChild<QToolButton*>("fieldAdd");
        auto* remove = dlg.findChild<QToolButton*>("fieldRemove");
        auto* up = dlg.findChild<QToolButton*>("fieldUp");
        CHECK(avail && shown && add && remove && up);
        auto shownIds = [shown] {
            QStringList l;
            for (int i = 0; i < shown->topLevelItemCount(); ++i) l << shown->topLevelItem(i)->data(0, Qt::UserRole).toString();
            return l;
        };
        auto availItem = [avail](const QString& id) -> QTreeWidgetItem* {
            for (QTreeWidgetItemIterator it(avail); *it; ++it) if ((*it)->data(0, Qt::UserRole) == id) return *it;
            return nullptr;
        };
        CHECK(shownIds() == (QStringList{"name", "size", "modified", "attr"}));
        CHECK(avail->topLevelItemCount() == DisplayConfig::categories().size());    // grouped
        CHECK(availItem("size") && availItem("size")->isDisabled());               // shown already
        CHECK(availItem("sizeBytes") && !availItem("sizeBytes")->isDisabled());

        // the search box narrows the catalogue
        auto* fsearch = dlg.findChild<QLineEdit*>("fieldSearch");
        fsearch->setText("path");
        CHECK(!availItem("path")->isHidden() && availItem("modified")->isHidden());
        fsearch->clear();

        // remove "size", add "ext" right after the name, add "Size (bytes)" via double-click
        shown->setCurrentItem(shown->topLevelItem(shownIds().indexOf("size")));
        emit remove->clicked();
        shown->setCurrentItem(shown->topLevelItem(0));
        shown->setCurrentItem(nullptr);
        avail->setCurrentItem(availItem("ext"));
        emit add->clicked();                                        // appended ...
        while (shownIds().indexOf("ext") > 1) emit up->clicked();   // ... and moved right after the name
        shown->setCurrentItem(shown->topLevelItem(shownIds().size() - 1));
        emit avail->itemDoubleClicked(availItem("sizeBytes"), 0);
        CHECK(shownIds() == (QStringList{"name", "ext", "modified", "attr", "sizeBytes"}));
        shown->setCurrentItem(shown->topLevelItem(0));
        emit remove->clicked();                                     // the name cannot be removed
        CHECK(shownIds().first() == "name");

        // width of "attr": 75; sort by "modified", reversed
        QTreeWidgetItem* attr = shown->topLevelItem(shownIds().indexOf("attr"));
        attr->setText(1, "75");
        emit shown->itemClicked(shown->topLevelItem(shownIds().indexOf("modified")), 2);
        dlg.findChild<QCheckBox*>("reverseOrder")->setChecked(true);
        auto* empty = dlg.findChild<QComboBox*>("mouse.empty.double");
        CHECK(empty->currentData().toString() == "nav.up");
        empty->setCurrentIndex(empty->findData("tab.new"));
        auto* folder = dlg.findChild<QComboBox*>("mouse.folder.double");
        folder->setCurrentIndex(folder->findData("item.openInNewWindow"));
        dlg.findChild<QCheckBox*>("recursiveDefault")->setChecked(true);
        dlg.findChild<QSpinBox*>("recursiveDepth")->setValue(5);
        dlg.findChild<QComboBox*>("selectBy")->setCurrentIndex(1);

        CHECK(dlg.apply());
        const DisplayConfig saved = DisplayConfig::load();
        CHECK(saved.columns.size() == 5 && saved.columns[0].id == "name" && saved.columns[1].id == "ext");
        CHECK(saved.columns[3].id == "attr" && saved.columns[3].width == 75);
        CHECK(saved.columns[4].id == "sizeBytes");
        CHECK(saved.sortColumn == "modified" && saved.sortDescending);
        CHECK(saved.mouseAction("empty", "double").command == "tab.new" && saved.mouseAction("folder", "double").command == "item.openInNewWindow");
        CHECK(saved.recursive && saved.recursiveDepth == 5);
        CHECK(saved.selectByName && l->source()->view()->selectByName());
        CHECK(ToolbarBuilder::loadConfig()["toolbars"] == ToolbarBuilder::defaultConfig()["toolbars"]);

        // applied to the open window at once (columns/sort); the recursive default is for new displays
        CHECK(visibleColumns(l->source()->view()).mid(0, 2) == (QStringList{"name", "ext"}));
        CHECK(l->source()->view()->header()->sortIndicatorSection() == DisplayConfig::Modified);
        CHECK(!l->source()->isRecursive());
        l->newTab(R + "/c");
        CHECK(l->source()->isRecursive());

        // window title template, live
        auto* title = dlg.findChild<QLineEdit*>("windowTitle");
        CHECK(title->text() == DisplayConfig::defaults().windowTitle);
        title->setText("{name} - My free text [{tab}/{tabs}] {bogus}");
        CHECK(dlg.findChild<QLabel*>("titlePreview")->text() == "c - My free text [2/2] {bogus}");
        CHECK(dlg.apply());
        CHECK(l->windowTitle() == "c - My free text [2/2] {bogus}");
        l->source()->goTo(R + "/c/zdir");
        CHECK(l->windowTitle() == "zdir - My free text [2/2] {bogus}");
        l->tabs()->setCurrentIndex(0);
        CHECK(l->windowTitle() == "c - My free text [1/2] {bogus}");
        CHECK(waitFor([&] { return l->source()->stats().totDirs == 1; }));   // the folder is read in the background
        CHECK(l->expandTitle("{dir}|{DIR}|{folders}") == QDir::toNativeSeparators(QDir::cleanPath(R + "/c")) + "|"
              + QDir::toNativeSeparators(QDir::cleanPath(R + "/c")) + "|1");
        title->setText(DisplayConfig::defaults().windowTitle);
        CHECK(dlg.apply());

        // search narrows the tree to matching pages
        auto* search = dlg.findChild<QLineEdit*>("prefSearch");
        auto* tree = dlg.findChild<QTreeWidget*>("prefTree");
        search->setText("double-click");
        int visible = 0;
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if (!(*it)->isHidden() && (*it)->childCount() == 0) ++visible;
        CHECK(visible >= 1);
        bool mouseShown = false;
        for (QTreeWidgetItemIterator it(tree); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toString() == "mouse") mouseShown = !(*it)->isHidden();
        CHECK(mouseShown);
        // every text of every page is searched: a label deep in a page opens that page and is outlined
        search->setText("expand folders up");
        CHECK(dlg.currentPage() == "recursive");
        CHECK(dlg.searchHits().size() == 1 && dlg.searchHits().value(0).text.startsWith("Expand folders up to"));
        auto* hl = dlg.findChild<QFrame*>("prefSearchHighlight");
        CHECK(hl && hl->isVisibleTo(&dlg) && hl->parentWidget() == dlg.searchHits().value(0).widget->parentWidget());
        CHECK(dlg.findChild<QLabel*>("prefSearchInfo")->text().startsWith("1 of 1"));
        // a check box text on another page
        search->setText("names do not match");
        CHECK(dlg.searchHits().size() == 1 && dlg.currentPage() == "filters");
        CHECK(qobject_cast<QCheckBox*>(dlg.searchHits().value(0).widget.data()) != nullptr);
        // the choices of a drop-down are found; its value stays as it was
        auto* viewBox = dlg.findChild<QComboBox*>("viewDefault");
        const int before = viewBox->currentIndex();
        search->setText("Thumbnails");
        bool comboHit = false;
        for (const auto& h : dlg.searchHits()) comboHit |= h.widget == viewBox;
        CHECK(comboHit && viewBox->currentIndex() == before);
        // Enter goes to the next match (and does not press OK), around at the end
        const int n = int(dlg.searchHits().size());
        CHECK(n >= 2 && dlg.currentHit() == 0);
        QTest::keyClick(search, Qt::Key_Return);
        CHECK(dlg.currentHit() == 1 && dlg.isVisible() == dlg.isVisible());
        for (int i = 1; i < n; ++i) QTest::keyClick(search, Qt::Key_Return);
        CHECK(dlg.currentHit() == 0);
        // entries of lists and tables: the row is selected and scrolled to
        search->setText("Path Length");   // a field in the column list
        bool listHit = false;
        for (int i = 0; i < dlg.searchHits().size(); ++i)
            if (dlg.searchHits()[i].index.isValid()) {
                dlg.showHit(i);
                auto* v = qobject_cast<QAbstractItemView*>(dlg.searchHits()[i].widget.data());
                listHit = v && v->currentIndex() == QModelIndex(dlg.searchHits()[i].index);
                break;
            }
        CHECK(listHit);
        search->setText("zzqq-nothing");
        CHECK(dlg.searchHits().isEmpty() && dlg.findChild<QLabel*>("prefSearchInfo")->text() == "No text found");
        CHECK(!dlg.findChild<QFrame*>("prefSearchHighlight") || !dlg.findChild<QFrame*>("prefSearchHighlight")->isVisible());
        search->clear();
        dlg.showPage("recursive");
        CHECK(dlg.currentPage() == "recursive");
        l->close();
        QFile::remove(ToolbarBuilder::userConfigPath());
    }


    // ------------------------------------------------------------ 9. configurable status bar
    {
        // the code engine
        StatusInfo in;
        in.selFiles = 1; in.totFiles = 4; in.selDirs = 0; in.totDirs = 2;
        in.selBytes = 2048; in.totBytes = 3 * 1024 * 1024;
        in.hidFiles = 2; in.hidDirs = 1; in.hidBytes = 512;
        in.diskFree = 25; in.diskTotal = 100;
        in.windowState = "SOURCE"; in.dir = "/x/y"; in.name = "y"; in.tab = 2; in.tabs = 3;
        CHECK(in.value("sf") == "1" && in.value("tf") == "4" && in.value("si") == "1" && in.value("ti") == "6");
        CHECK(in.value("hi") == "3" && in.value("hf") == "2" && in.value("hd") == "1");
        CHECK(in.value("sbb") == QLocale().toString(2048) && in.value("tbm") == QLocale().toString(3.0, 'f', 1) + " MB");
        CHECK(in.value("sbk") == QLocale().toString(2.0, 'f', 1) + " KB");
        CHECK(in.value("hb") == QLocale().formattedDataSize(512));
        CHECK(in.value("pu") == "75%" && in.value("pf") == "25%");
        CHECK(in.value("TF") == "4");                       // case does not matter
        CHECK(in.value("bogus").isNull() && in.value("sbx").isNull());
        StatusInfo unknownDisk;
        CHECK(!unknownDisk.value("df").isNull() && unknownDisk.value("df").isEmpty());   // known code, no value yet
        CHECK(StatusCodes::expandPlain("<b>{name}</b> {ls} [{tab}/{tabs}] {nope}", in) == "y SOURCE [2/3] {nope}");

        // the widget: sections, icons, {h!} / {h?}, bar graph, styles
        StatusBarWidget w;
        w.setDefinition("{i:file} {sf} / {tf}\n{h!}<#D03030>{hi} hidden</#>\n{h?}nothing hidden{hi}\n<b>{ls}</b> {rpad}\n{pu} {bg:w=50}");
        w.setInfo(in);
        CHECK(w.visibleSectionTexts() == (QStringList{"[file] 1 / 4", "3 hidden", "SOURCE", "75% [bar 75%]"}));
        CHECK(w.findChildren<QFrame*>("statusSeparator").size() == 4);
        CHECK(w.findChild<QWidget*>("statusBarGraph")->width() == 50);
        in.hidFiles = in.hidDirs = 0;
        w.setInfo(in);
        CHECK(w.visibleSectionTexts() == (QStringList{"[file] 1 / 4", "nothing hidden0", "SOURCE", "75% [bar 75%]"}));
        {   // blanks at the end of a line keep their width: they move the bar to the left; the right margin
            // leaves the room of the file list's scrollbar
            StatusBarWidget plain, spaced;
            plain.setDefinition("x {rpad}\n{pu} {bg:w=50}");
            spaced.setDefinition("x {rpad}\n{pu} {bg:w=50}      ");
            for (StatusBarWidget* b : {&plain, &spaced}) { b->setInfo(in); b->resize(500, 20); b->show(); }
            QApplication::processEvents();
            const int barRight = plain.findChild<QWidget*>("statusBarGraph")->geometry().right();
            CHECK(spaced.findChild<QWidget*>("statusBarGraph")->mapTo(&spaced, QPoint(0, 0)).x()
                  < plain.findChild<QWidget*>("statusBarGraph")->mapTo(&plain, QPoint(0, 0)).x() - 15);
            CHECK(plain.findChild<QWidget*>("statusBarGraph")->mapTo(&plain, QPoint(50, 0)).x() <= 500 - FadingScrollBar::kExtent);
            CHECK(spaced.visibleSectionTexts() == plain.visibleSectionTexts() && barRight > 0);
        }

        // in a window: the default definition looks like the old fixed status bar
        QDir().mkpath(R + "/sbar/sub");
        { QFile f(R + "/sbar/a.txt"); CHECK(f.open(QIODevice::WriteOnly)); f.write(QByteArray(100, 'a')); }
        { QFile f(R + "/sbar/b.log"); CHECK(f.open(QIODevice::WriteOnly)); f.write(QByteArray(200, 'b')); }
        Window* l = Window::openNew(R + "/sbar");
        l->markActive();
        StatusBarWidget* sec = l->statusSections();
        CHECK(sec && sec->parentWidget() == l->findChild<QStatusBar*>("windowStatus") && sec == l->statusSections(0));
        CHECK(sec->definition() == StatusCodes::defaultDefinition());
        const QString total = QLocale().formattedDataSize(300);
        CHECK(waitFor([&] {
            const QStringList t = sec->visibleSectionTexts();
            return t.size() == 5 && t[0] == "[dir] 0 / 1" && t[1] == "[file] 0 / 2"
                && t[2] == QLocale().formattedDataSize(0) + " / " + total && t[3] == "SOURCE" && t[4].contains("[bar ");
        }));
        CHECK(l->statusInfo().diskFree >= 0 && !l->statusInfo().fileSystem.isNull());
        CHECK(l->expandTitle("{ls} {tf} {vm}") == "SOURCE 2 Details");

        // the hidden count appears once the filter hides something
        FilePane* p = l->source();
        p->openFilterBar("*.txt");
        CHECK(waitFor([&] { return sec->visibleSectionTexts().value(2) == "2 hidden"; }));   // b.log + sub
        CHECK(l->statusInfo().hidBytes == 200);
        p->findChild<QCheckBox*>("filterShowAll")->setChecked(true);
        CHECK(waitFor([&] { return sec->visibleSectionTexts().size() == 5; }));
        p->closeFilterBar();

        // Preferences page: editor, Codes menu, live preview, saved and applied
        auto& dlg = *new PreferencesDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        dlg.showPage("statusbar");
        CHECK(dlg.currentPage() == "statusbar");
        auto* def = dlg.findChild<QPlainTextEdit*>("statusDefinition");
        auto* preview = dlg.findChild<StatusBarWidget*>("statusPreview");
        auto* codes = dlg.findChild<QToolButton*>("statusCodes");
        CHECK(def && preview && codes && codes->menu());
        {   // the preview is the window's own status bar (StatusBarWidget::makeBar), no wider than a side
            auto* pbar = qobject_cast<QStatusBar*>(preview->parentWidget());
            auto* wbar = l->findChild<QStatusBar*>("windowStatus");
            CHECK(pbar && wbar && pbar->styleSheet() == wbar->styleSheet() && pbar->isSizeGripEnabled() == wbar->isSizeGripEnabled());
            CHECK(preview->sizePolicy() == sec->sizePolicy() && preview->layout()->contentsMargins() == sec->layout()->contentsMargins());
            CHECK(pbar && pbar->maximumWidth() == wbar->width());
        }
        CHECK(def->toPlainText() == StatusCodes::defaultDefinition());
        def->setPlainText("{tf} files {rpad}\n{bogus}\n");
        CHECK(preview->visibleSectionTexts() == (QStringList{"2 files", "{bogus}"}));   // unknown codes stay visible
        def->moveCursor(QTextCursor::End);
        QAction* hi = codes->menu()->findChild<QAction*>("{td}");
        CHECK(hi);
        if (hi) hi->trigger();
        CHECK(def->toPlainText().endsWith("{td}"));
        CHECK(preview->visibleSectionTexts() == (QStringList{"2 files", "{bogus}", "1"}));
        QAction* bold = codes->menu()->findChild<QAction*>("<b></b>");
        CHECK(bold);
        if (bold) bold->trigger();
        CHECK(def->toPlainText().endsWith("{td}<b></b>") && def->textCursor().position() == def->toPlainText().size() - 4);
        def->setPlainText("{tf} files\n{h!}{hi} hidden");
        CHECK(dlg.apply());
        CHECK(DisplayConfig::load().statusBar == "{tf} files\n{h!}{hi} hidden");
        CHECK(sec->definition() == "{tf} files\n{h!}{hi} hidden");
        CHECK(sec->visibleSectionTexts() == QStringList{"2 files"});
        const QJsonArray lines = ToolbarBuilder::loadConfig()["display"].toObject()["statusBar"].toArray();
        CHECK(lines.size() == 2 && lines[1].toString() == "{h!}{hi} hidden");   // one JSON entry per section
        dlg.findChild<QPushButton*>("statusReset")->click();
        CHECK(def->toPlainText() == StatusCodes::defaultDefinition());
        CHECK(dlg.apply());
        CHECK(sec->definition() == StatusCodes::defaultDefinition());
        l->close();
        QFile::remove(ToolbarBuilder::userConfigPath());
    }


    // ------------------------------------------------------------ 10. right-click on bars, Alt+right-click edit menu
    {
        QFile::remove(ToolbarBuilder::userConfigPath());
        Window* l = Window::openNew(R + "/sbar");
        l->resize(900, 1400);   // the navigation bar sits below the drive bars: room for all its buttons, also with many mounts
        settle(200);
        // the menu is deleted after it was "shown": keep what the checks need
        QPointer<QMenu> last;
        QString lastName, lastFirst;
        QStringList lastNames, lastAdds;   // lastAdds: the entries of its Add menu
        ContextMenu::setTestHook([&](QMenu* m) {
            last = m;
            lastName = m->objectName();
            lastFirst = m->actions().isEmpty() ? QString() : m->actions().first()->text();
            lastNames.clear();
            for (QAction* a : m->actions()) if (!a->objectName().isEmpty()) lastNames << a->objectName();
            lastAdds.clear();
            for (QAction* a : m->actions())
                if (a->objectName() == "barAdd" && a->menu())
                    for (QAction* s : a->menu()->actions()) lastAdds << s->objectName();
        });
        auto rightClick = [&](QWidget* w, QPoint local, bool alt) {
            last = nullptr; lastName.clear(); lastFirst.clear(); lastNames.clear();
            QContextMenuEvent ev(QContextMenuEvent::Mouse, local, w->mapToGlobal(local), alt ? Qt::AltModifier : Qt::NoModifier);
            QApplication::sendEvent(w, &ev);
        };

        QToolBar* buttons = l->findChild<QToolBar*>("navigation");
        QAction* refresh = nullptr;
        for (QAction* a : buttons->actions()) if (a->property("commandId") == "nav.refresh") refresh = a;
        CHECK(refresh && refresh->property("cfgBar") == "navigation");
        const QString refreshPath = refresh ? refresh->property("cfgPath").toString() : QString();
        CHECK(BarMenu::itemType("navigation", refreshPath) == "");
        QWidget* refreshBtn = buttons->widgetForAction(refresh);
        CHECK(waitFor([&] { return refreshBtn && refreshBtn->isVisible(); }));   // not in the bar's overflow menu

        // plain right-click on a button, the tab row and the file list's free space: no menu
        rightClick(refreshBtn, QPoint(5, 5), false);
        CHECK(lastName.isEmpty() && lastNames.isEmpty());
        rightClick(l->tabs()->tabBar(), QPoint(5, 5), false);
        CHECK(lastName.isEmpty() && lastNames.isEmpty());

        // plain right-click on a bar's free space: the toolbar menu (bars to show, Lock, Customize Toolbars);
        // the right mouse button there does not run the file display's "empty space" action (the folder menu)
        {
            QPoint free(-1, -1);
            for (int x = buttons->width() - 2; x > 0 && free.x() < 0; --x) {
                const QPoint at(x, buttons->height() / 2);
                QAction* a = buttons->actionAt(at);
                if (!a || a->isSeparator() || !qobject_cast<QToolButton*>(buttons->widgetForAction(a))) free = at;
            }
            CHECK(free.x() >= 0);
            if (free.x() >= 0) {
                rightClick(buttons, free, false);
                CHECK(lastName == "barMenu" && lastNames.contains("customizeToolbars") && lastNames.contains("lockToolbars"));
                last = nullptr; lastName.clear(); lastNames.clear();
                QMouseEvent press(QEvent::MouseButtonPress, QPointF(free), buttons->mapToGlobal(QPointF(free)),
                                  Qt::RightButton, Qt::RightButton, Qt::NoModifier);
                QApplication::sendEvent(buttons, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, QPointF(free), buttons->mapToGlobal(QPointF(free)),
                                    Qt::RightButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(buttons, &release);
                settle(50);
                CHECK(lastName.isEmpty() && lastNames.isEmpty());
            }
        }

        // Alt+right-click on a button: its edit menu
        rightClick(refreshBtn, QPoint(5, 5), true);
        CHECK(lastName == "barEditMenu");
        CHECK(lastNames == (QStringList{"barEdit", "barAdd", "barDelete", "barHide", "barCustomize"}));
        {
            QStringList adds;
            if (QAction* add = last->findChild<QAction*>("barAdd"); add && add->menu())
                for (QAction* a : add->menu()->actions()) adds << a->objectName();
            CHECK(adds == (QStringList{"barAddButton", "barAddMenu", "barAddClickButton", "barAddSpacer", "barAddSeparator"}));
        }

        // add a separator after it, then delete it again through the menu
        const int before = buttons->actions().size();
        const auto navItems = [] {   // the navigation bar's items as saved (found by its id, not its place in the list)
            for (const QJsonValue& b : ToolbarBuilder::loadConfig()["toolbars"].toArray())
                if (b.toObject().value("id") == "navigation") return b.toObject()["items"].toArray();
            return QJsonArray();
        };
        const QJsonArray itemsBefore = navItems();
        last->findChild<QAction*>("barAddSeparator")->trigger();
        settle(100);
        buttons = l->findChild<QToolBar*>("navigation");   // rebuilt
        CHECK(buttons && buttons->actions().size() == before + 1);
        const QString sepPath = QString::number(refreshPath.toInt() + 1);
        CHECK(BarMenu::itemType("navigation", sepPath) == "separator");
        QMenu* del = BarMenu::editMenu(l, "navigation", sepPath, l);
        del->findChild<QAction*>("barDelete")->trigger();
        delete del;
        settle(100);
        CHECK(navItems() == itemsBefore);
        CHECK(BarMenu::itemType("navigation", "999").isNull() && !BarMenu::removeItem("navigation", "999"));
        // Add > Spacer after the button; Add at the end of the bar (free space)
        {
            QMenu* em = BarMenu::editMenu(l, "navigation", refreshPath, l);
            em->findChild<QAction*>("barAddSpacer")->trigger();
            delete em;
            settle(100);
            CHECK(BarMenu::itemType("navigation", sepPath) == "spacer");
            CHECK(BarMenu::removeItem("navigation", sepPath));
            const QString at = BarMenu::appendItem("navigation", QJsonObject{{"type", "separator"}});
            CHECK(at == QString::number(itemsBefore.size()) && BarMenu::itemType("navigation", at) == "separator");
            CHECK(BarMenu::removeItem("navigation", at));
            CHECK(BarMenu::appendItem("no such bar", QJsonObject{{"type", "separator"}}).isEmpty());
            settle(100);
            CHECK(navItems() == itemsBefore);
            // inside a drop-down menu there is no spacer
            QMenu* inMenu = BarMenu::editMenu(l, "menus", "0/0", l);
            CHECK(inMenu->findChild<QAction*>("barAddSeparator") && !inMenu->findChild<QAction*>("barAddSpacer")
                  && !inMenu->findChild<QAction*>("barAddClickButton"));
            delete inMenu;
        }
        // Add > Button..., Menu..., 3-Click Button...: the entry is made at once (a menu or 3-click button with
        // a new button in it), the Command Editor opens on that button; Cancel removes the entry again
        auto addAndEdit = [&](const char* name) -> ButtonEditDialog* {
            QMenu* em = BarMenu::editMenu(l, "navigation", refreshPath, l);
            em->findChild<QAction*>(name)->trigger();
            delete em;
            settle(100);
            return findSingle<ButtonEditDialog>();
        };
        {
            ButtonEditDialog* d = addAndEdit("barAddButton");
            CHECK(d && d->isVisible() && d->path() == sepPath && BarMenu::itemType("navigation", sepPath) == "");
            if (d) d->reject();
            settle(100);
            CHECK(navItems() == itemsBefore);
            d = addAndEdit("barAddMenu");
            CHECK(d && d->isVisible() && d->path() == sepPath + "/0" && BarMenu::itemType("navigation", sepPath) == "menu");
            if (d) d->reject();
            settle(100);
            CHECK(navItems() == itemsBefore);
        }
        {
            ButtonEditDialog* d = addAndEdit("barAddClickButton");
            CHECK(d && d->isVisible() && d->path() == sepPath + "/0" && BarMenu::itemType("navigation", sepPath) == "clicks");
            // Advanced...: Customize Toolbars takes over, the new 3-click button stays
            if (QPushButton* adv = d ? d->findChild<QPushButton*>("buttonAdvanced") : nullptr) adv->click();
            settle(100);
            CHECK(BarMenu::itemType("navigation", sepPath) == "clicks");
            ToolbarEditor* ed = findSingle<ToolbarEditor>();
            CHECK(ed && ed->isVisible());
            if (ed) { ed->reject(); delete ed; }
            settle(100);
            // with an action in it: Add on that action goes after the 3-click button on the bar, not into it
            QJsonObject cfg = ToolbarBuilder::loadConfig();
            QJsonArray bars = cfg["toolbars"].toArray();
            QJsonObject bar = bars.at(6).toObject();
            QJsonArray items = bar["items"].toArray();
            QJsonObject box = items.at(sepPath.toInt()).toObject();
            box["items"] = QJsonArray{QJsonObject{{"command", "nav.up"}}};
            items[sepPath.toInt()] = box;
            bar["items"] = items;
            bars[6] = bar;
            cfg["toolbars"] = bars;
            CHECK(ToolbarBuilder::saveUserConfig(cfg));
            QMenu* onAction = BarMenu::editMenu(l, "navigation", sepPath + "/0", l);
            onAction->findChild<QAction*>("barAddSeparator")->trigger();
            delete onAction;
            settle(100);
            const QString afterBox = QString::number(sepPath.toInt() + 1);
            CHECK(BarMenu::itemType("navigation", afterBox) == "separator" && BarMenu::itemType("navigation", sepPath + "/1").isNull());
            CHECK(BarMenu::removeItem("navigation", afterBox) && BarMenu::removeItem("navigation", sepPath));
            settle(100);
            CHECK(navItems() == itemsBefore);
        }

        // "area" and "break" changed in the configuration win over the window's saved state (it held the old rows)
        {
            const QJsonObject saved = ToolbarBuilder::loadConfig();
            const auto setPlace = [](const QString& id, const QString& area, bool brk) {
                QJsonObject cfg = ToolbarBuilder::loadConfig();
                QJsonArray bars = cfg["toolbars"].toArray();
                for (int i = 0; i < bars.size(); ++i) {
                    QJsonObject b = bars[i].toObject();
                    if (b.value("id") != id) continue;
                    b["area"] = area;
                    if (brk) b["break"] = true; else b.remove("break");
                    bars[i] = b;
                }
                cfg["toolbars"] = bars;
                CHECK(ToolbarBuilder::saveUserConfig(cfg));
            };
            setPlace("fileops", "top", true);   // shipped in the row of the button bar
            l->reloadToolbars();
            settle(100);
            QToolBar* ops = l->findChild<QToolBar*>("fileops");
            QToolBar* btns = l->findChild<QToolBar*>("buttons");
            CHECK(ops && btns && l->toolBarBreak(ops) && ops->y() > btns->y());   // a row of its own
            setPlace("fileops", "bottom", false);
            l->reloadToolbars();
            settle(100);
            ops = l->findChild<QToolBar*>("fileops");
            CHECK(ops && l->toolBarArea(ops) == Qt::BottomToolBarArea);
            const QByteArray state = l->saveState();   // a state saved under this placement keeps a dragged bar
            l->addToolBar(Qt::RightToolBarArea, ops);
            CHECK(l->restoreWindowState(state, l->barPlacement()) && l->toolBarArea(ops) == Qt::BottomToolBarArea);
            l->addToolBar(Qt::RightToolBarArea, ops);
            CHECK(l->restoreWindowState(l->saveState(), l->barPlacement()) && l->toolBarArea(ops) == Qt::RightToolBarArea);
            CHECK(l->restoreWindowState(l->saveState(), "fileops:top") && l->toolBarArea(ops) == Qt::BottomToolBarArea);
            CHECK(l->restoreWindowState(state, QString()) && l->toolBarArea(ops) == Qt::BottomToolBarArea);   // older state: as saved
            CHECK(ToolbarBuilder::saveUserConfig(saved));
            l->reloadToolbars();
            settle(100);
            ops = l->findChild<QToolBar*>("fileops");
            CHECK(ops && l->toolBarArea(ops) == Qt::TopToolBarArea && !l->toolBarBreak(ops));
        }

        // entries of a drop-down menu: Alt+right-click closes the menu and shows the edit menu
        QToolBar* menus = l->findChild<QToolBar*>("menus");
        QToolButton* fileBtn = nullptr;
        for (QToolButton* b : menus->findChildren<QToolButton*>()) if (b->text() == "File") fileBtn = b;
        CHECK(fileBtn && fileBtn->menu());
        if (fileBtn && fileBtn->menu()) {
            QMenu* fm = fileBtn->menu();
            fm->popup(fileBtn->mapToGlobal(QPoint(0, fileBtn->height())));
            CHECK(waitFor([&] { return fm->isVisible(); }));
            QAction* first = nullptr;
            for (QAction* a : fm->actions()) if (!a->isSeparator() && a->isVisible()) { first = a; break; }
            CHECK(first && first->property("cfgPath").toString().startsWith("0/"));
            const QPoint at = fm->actionGeometry(first).center();
            // pressing Alt (to Alt+click an entry) leaves the menu open (QMenu would close itself)
            QTest::keyPress(fm, Qt::Key_Alt, Qt::AltModifier);
            QTest::keyRelease(fm, Qt::Key_Alt);
            settle();
            CHECK(fm->isVisible());
            lastName.clear();
            QTest::mousePress(fm, Qt::RightButton, Qt::AltModifier, at);
            QTest::mouseRelease(fm, Qt::RightButton, Qt::AltModifier, at);
            CHECK(waitFor([&] { return !lastName.isEmpty(); }));
            CHECK(!fm->isVisible() && lastName == "barEditMenu" && lastNames.contains("barEdit"));
            // Alt+left-click on the entry: its small editor (Cancel changes nothing)
            {
                const QJsonObject cfgBefore = ToolbarBuilder::loadConfig();
                QString shownFor;
                auto* poll = new QTimer;
                poll->setInterval(20);
                QObject::connect(poll, &QTimer::timeout, [&, poll] {
                    for (QWidget* w : QApplication::topLevelWidgets())
                        if (auto* d = qobject_cast<ButtonEditDialog*>(w); d && d->isVisible()) {
                            poll->stop();
                            shownFor = d->findChild<QPlainTextEdit*>("buttonCommand")->toPlainText();
                            d->reject();
                            return;
                        }
                });
                poll->start();
                fm->popup(fileBtn->mapToGlobal(QPoint(0, fileBtn->height())));
                CHECK(waitFor([&] { return fm->isVisible(); }));
                QTest::mousePress(fm, Qt::LeftButton, Qt::AltModifier, at);
                QTest::mouseRelease(fm, Qt::LeftButton, Qt::AltModifier, at);
                CHECK(waitFor([&] { return !shownFor.isEmpty(); }));
                delete poll;
                CHECK(!fm->isVisible() && shownFor == ToolbarEditor::commandText(first->property("cfgPath").isValid()
                          ? BarMenu::item("menus", first->property("cfgPath").toString()) : QJsonObject()));
                CHECK(ToolbarBuilder::loadConfig() == cfgBefore);
            }
            // Alt+right-click on the "File" button itself edits the menu entry
            rightClick(fileBtn, QPoint(3, 3), true);
            CHECK(lastName == "barEditMenu" && lastFirst.contains("Menu"));
        }

        // the editor opens on the entry
        {
            ToolbarEditor ed(l);
            CHECK(ed.selectItem("navigation", refreshPath));
            CHECK(ed.findChild<QTreeWidget*>("itemTree")->currentItem()->data(0, Qt::UserRole).toMap().value("command") == "nav.refresh");
            CHECK(ed.selectItem("menus", "0/0") && !ed.selectItem("menus", "0/999") && !ed.selectItem("nope", "0"));
        }

        // Alt+left-click on a button: the small editor for it, instead of running it
        {
            const QJsonObject original = BarMenu::item("navigation", refreshPath);
            CHECK(original["command"] == "nav.refresh");
            QString seenCommand;
            bool sawDialog = false;
            auto* poll = new QTimer;
            poll->setInterval(20);
            QObject::connect(poll, &QTimer::timeout, [&, poll] {
                for (QWidget* w : QApplication::topLevelWidgets()) {
                    auto* d = qobject_cast<ButtonEditDialog*>(w);
                    if (!d || !d->isVisible()) continue;
                    poll->stop();
                    sawDialog = true;
                    auto* cmd = d->findChild<QPlainTextEdit*>("buttonCommand");
                    seenCommand = cmd->toPlainText();
                    cmd->setPlainText("nav.goto D:\\Work Files");   // the value right after the command
                    d->findChild<QLineEdit*>("buttonLabel")->setText("Work");
                    d->findChild<QLineEdit*>("buttonTip")->setText("Go to the work folder");
                    CHECK(d->findChild<QLabel*>("buttonCommandStatus")->text().contains("nav.goto D:"));   // the example
                    d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                    return;
                }
            });
            poll->start();
            const QString before = l->source()->path();
            QToolBar* bar = l->findChild<QToolBar*>("navigation");   // rebuilt since: the button of now
            QAction* now = nullptr;
            for (QAction* a : bar->actions()) if (a->property("commandId") == "nav.refresh") now = a;
            QWidget* btn = now ? bar->widgetForAction(now) : nullptr;
            CHECK(btn);
            if (btn) {
                QTest::mousePress(btn, Qt::LeftButton, Qt::AltModifier, QPoint(5, 5));
                QTest::mouseRelease(btn, Qt::LeftButton, Qt::AltModifier, QPoint(5, 5));
            }
            CHECK(waitFor([&] { return sawDialog; }));
            delete poll;
            CHECK(seenCommand == "nav.refresh");
            const QJsonObject edited = BarMenu::item("navigation", refreshPath);
            CHECK(edited["command"] == "nav.goto" && edited["args"].toObject()["path"] == "D:\\Work Files");
            CHECK(edited["label"] == "Work" && edited["tip"] == "Go to the work folder");
            CHECK(l->source()->path() == before);   // the click did not run anything
            settle(100);
            QAction* work = nullptr;
            for (QAction* a : l->findChild<QToolBar*>("navigation")->actions()) if (a->text() == "Work") work = a;
            CHECK(work && work->toolTip() == "Go to the work folder" && work->property("commandId") == "nav.goto");
            // Shift+Alt+click: a popup with what the button is (no editor, nothing run); Esc closes it
            if (QWidget* wb = work ? l->findChild<QToolBar*>("navigation")->widgetForAction(work) : nullptr) {
                const QString pathBefore = l->source()->path();
                QTest::mousePress(wb, Qt::LeftButton, Qt::ShiftModifier | Qt::AltModifier, QPoint(5, 5));
                QTest::mouseRelease(wb, Qt::LeftButton, Qt::ShiftModifier | Qt::AltModifier, QPoint(5, 5));
                QWidget* info = nullptr;
                CHECK(waitFor([&] {
                    for (QWidget* w : QApplication::topLevelWidgets())
                        if (w->objectName() == "buttonInfo" && w->isVisible()) info = w;
                    return info != nullptr;
                }));
                bool editor = false;
                for (QWidget* w : QApplication::topLevelWidgets()) if (qobject_cast<ButtonEditDialog*>(w) && w->isVisible()) editor = true;
                CHECK(!editor && l->source()->path() == pathBefore);
                if (info) {
                    const QString text = info->findChild<QLabel*>("buttonInfoText")->text();
                    CHECK(text.contains("Work") && text.contains("nav.goto") && text.contains("Work Files")
                          && text.contains("Go to the work folder") && text.contains("navigation"));
                    QPointer<QWidget> gone(info);
                    QTest::keyClick(info, Qt::Key_Escape);
                    CHECK(waitFor([&] { return !gone || !gone->isVisible(); }));
                }
                // Alt held over a button, no click: its settings as a tooltip; let go: gone
                {
                    const QPoint at(5, 5);
                    QMouseEvent move(QEvent::MouseMove, QPointF(at), QPointF(wb->mapToGlobal(at)), Qt::NoButton, Qt::NoButton,
                                     Qt::AltModifier);
                    QApplication::sendEvent(wb, &move);
                    CHECK(waitFor([&] { return QToolTip::isVisible(); }));
                    CHECK(QToolTip::text().contains("nav.goto") && QToolTip::text().contains("Work Files"));
                    QMouseEvent plain(QEvent::MouseMove, QPointF(at), QPointF(wb->mapToGlobal(at)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(wb, &plain);
                    CHECK(waitFor([&] { return !QToolTip::isVisible(); }));
                }
                // the tooltip delay (Preferences > General > Appearance): through the app's style
                {
                    DisplayConfig dc = DisplayConfig::load();
                    CHECK(dc.tooltipDelay == 700);
                    dc.tooltipDelay = 250;
                    CHECK(DisplayConfig::fromJson(dc.toJson()).tooltipDelay == 250);
                    dc.applyGlobal();
                    CHECK(QApplication::style()->styleHint(QStyle::SH_ToolTip_WakeUpDelay) == 250);
                    dc.tooltipDelay = 700;
                    dc.applyGlobal();
                    CHECK(QApplication::style()->styleHint(QStyle::SH_ToolTip_WakeUpDelay) == 700);
                    // expert mode: off by default, kept in the file, handed on by applyGlobal
                    CHECK(!dc.expertMode && !DisplayConfig::expert());
                    dc.expertMode = true;
                    CHECK(DisplayConfig::fromJson(dc.toJson()).expertMode);
                    dc.applyGlobal();
                    CHECK(DisplayConfig::expert());
                    dc.expertMode = false;
                    dc.applyGlobal();
                    CHECK(!DisplayConfig::expert());
                }
                // the text: what is wrong shows too (a missing icon file, an unknown command)
                QJsonObject broken = BarMenu::item("navigation", refreshPath);
                broken["icon"] = "missing-picture.svg";
                broken["command"] = "no.such.command";
                const QJsonObject keep = BarMenu::item("navigation", refreshPath);
                CHECK(BarMenu::replaceItem("navigation", refreshPath, broken));
                const QString d = BarMenu::describe("navigation", refreshPath);
                CHECK(d.contains("file not found") && d.contains("no.such.command") && d.contains("Problem"));
                CHECK(BarMenu::replaceItem("navigation", refreshPath, keep));
                CHECK(BarMenu::describe("navigation", "999").isEmpty());
                settle(100);
            }
            // a bar's background colour: saved in its config, drawn with a style sheet (white text on dark)
            {
                CHECK(BarMenu::barBackground("navigation").isEmpty());
                CHECK(BarMenu::setBarBackground("navigation", "#203040"));
                CHECK(waitFor([&] { QToolBar* b = l->findChild<QToolBar*>("navigation"); return b && b->styleSheet().contains("#203040"); }));
                CHECK(BarMenu::barBackground("navigation") == "#203040");
                CHECK(l->findChild<QToolBar*>("navigation")->styleSheet().contains("color: #ffffff"));
                // Alt+click on a free place of the bar: the bar's menu (as Alt+right-click), with the colour in it
                QToolBar* bar = l->findChild<QToolBar*>("navigation");
                QPoint freeAt(-1, -1);
                for (int x = bar->width() - 3; x > 0 && freeAt.x() < 0; x -= 4)
                    if (!bar->actionAt(QPoint(x, bar->height() / 2))) freeAt = QPoint(x, bar->height() / 2);
                CHECK(freeAt.x() >= 0);   // the test bar has room at its end
                QTest::mousePress(bar, Qt::LeftButton, Qt::AltModifier, freeAt);
                QTest::mouseRelease(bar, Qt::LeftButton, Qt::AltModifier, freeAt);
                CHECK(waitFor([&] { return lastNames.contains("barBackground"); }));
                CHECK(lastNames.contains("barAdd") && lastNames.contains("barBackgroundDefault"));   // a colour is set: Default too
                // its Add menu is the one of a button's menu (at the end of the bar)
                CHECK(lastAdds == (QStringList{"barAddButton", "barAddMenu", "barAddClickButton", "barAddSpacer", "barAddSeparator"}));
                // its entry: the colour dialog
                bool dialogSeen = false;
                auto* poll = new QTimer;
                poll->setInterval(30);
                QObject::connect(poll, &QTimer::timeout, [&] {
                    for (QWidget* w : QApplication::topLevelWidgets())
                        if (auto* d = qobject_cast<QColorDialog*>(w); d && d->isVisible()) {
                            dialogSeen = true;
                            d->setCurrentColor(QColor("#f0e0a0"));
                            d->accept();
                            poll->stop();
                            return;
                        }
                });
                poll->start();
                BarMenu::chooseBarBackground(l, "navigation");
                CHECK(dialogSeen);
                delete poll;
                CHECK(waitFor([&] { QToolBar* b = l->findChild<QToolBar*>("navigation"); return b && b->styleSheet().contains("#f0e0a0"); }));
                CHECK(l->findChild<QToolBar*>("navigation")->styleSheet().contains("color: #000000"));   // dark text on light
                // back to the style's
                CHECK(BarMenu::setBarBackground("navigation", QString()));
                CHECK(waitFor([&] { QToolBar* b = l->findChild<QToolBar*>("navigation"); return b && b->styleSheet().isEmpty(); }));
                CHECK(BarMenu::barBackground("navigation").isEmpty() && !BarMenu::setBarBackground("no-such-bar", "#ffffff"));
            }
            // the dialog without clicks: a line in, command + args out; one-line commands as typed
            {
                ButtonEditDialog d(l, "navigation", refreshPath);
                CHECK(d.isValid() && d.findChild<QPlainTextEdit*>("buttonCommand")->toPlainText() == "nav.goto \"D:\\Work Files\"");
                d.findChild<QPlainTextEdit*>("buttonCommand")->setPlainText("Go D:\\Work NEWTAB");
                CHECK(d.result()["command"] == "Go D:\\Work NEWTAB" && !d.result().contains("args"));
                ButtonEditDialog sep(l, "navigation", "999");
                CHECK(!sep.isValid() && !sep.save());
            }
            CHECK(BarMenu::replaceItem("navigation", refreshPath, original));
            settle(100);
            // settings windows do not block the windows; one of each, asked again it comes to the front
            {
                l->openPreferences("filters");
                CHECK(!QApplication::activeModalWidget());
                auto* prefs = findSingle<PreferencesDialog>();
                CHECK(prefs && prefs->isVisible() && prefs->currentPage() == "filters");
                l->openPreferences("aliases");
                int count = 0;
                for (QWidget* w : QApplication::topLevelWidgets()) count += qobject_cast<PreferencesDialog*>(w) && w->isVisible();
                CHECK(count == 1 && prefs->currentPage() == "aliases");
                l->runCommand("nav.goto", {{"path", R}});   // the window still works meanwhile
                CHECK(l->source()->path() == R);
                prefs->reject();
                CHECK(waitFor([&] { return !findSingle<PreferencesDialog>(); }));
                // rounded push buttons: General > Appearance, a preview first, the radius on Apply
                {
                    CHECK(DisplayConfig::load().buttonRadius == ButtonStyle::kDefaultRadius);
                    CHECK(qobject_cast<RoundButtonStyle*>(QApplication::style()) && ButtonStyle::radius() == ButtonStyle::kDefaultRadius);
                    l->openPreferences("appearance");
                    auto* pd = findSingle<PreferencesDialog>();
                    CHECK(pd && pd->currentPage() == "appearance");
                    auto* spin = pd->findChild<QSpinBox*>("buttonRadius");
                    auto* sample = pd->findChild<QPushButton*>("buttonSample1");
                    CHECK(spin && sample && spin->value() == ButtonStyle::kDefaultRadius);
                    auto shot = [](QPushButton* b) { b->resize(90, 28); return b->grab().toImage(); };
                    spin->setValue(0);
                    const QImage square = shot(sample);
                    spin->setValue(12);
                    const QImage round = shot(sample);
                    CHECK(square != round && ButtonStyle::radius() == ButtonStyle::kDefaultRadius);   // only the sample so far
                    CHECK(pd->apply());
                    CHECK(DisplayConfig::load().buttonRadius == 12 && ButtonStyle::radius() == 12);
                    spin->setValue(ButtonStyle::kDefaultRadius);
                    CHECK(pd->apply() && ButtonStyle::radius() == ButtonStyle::kDefaultRadius);
                    // light or dark: saved, handed to Qt, the rounded buttons stay (the style may be made again)
                    auto* scheme = pd->findChild<QComboBox*>("colorScheme");
                    CHECK(scheme && scheme->currentData().toString() == "system" && ButtonStyle::colorScheme() == "system");
                    CHECK(scheme->isEnabled() == ButtonStyle::colorSchemeSupported());
                    scheme->setCurrentIndex(scheme->findData("dark"));
                    CHECK(pd->apply());
                    CHECK(DisplayConfig::load().colorScheme == "dark" && ButtonStyle::colorScheme() == "dark");
                    CHECK(qobject_cast<RoundButtonStyle*>(QApplication::style()) && ButtonStyle::radius() == ButtonStyle::kDefaultRadius);
                    // settings.saveDisplay applies the program-wide parts too, like Preferences
                    DisplayConfig light = DisplayConfig::load();
                    light.colorScheme = "light";
                    l->runCommand("settings.saveDisplay", {{"display", light.toJson().toVariantMap()}});
                    CHECK(ButtonStyle::colorScheme() == "light");
                    ButtonStyle::setColorScheme("nonsense");   // anything else: as the system
                    CHECK(ButtonStyle::colorScheme() == "system");
                    scheme->setCurrentIndex(scheme->findData("system"));
                    CHECK(pd->apply() && DisplayConfig::load().colorScheme == "system");
                    pd->reject();
                    CHECK(waitFor([&] { return !findSingle<PreferencesDialog>(); }));
                }
                // Customize Toolbars: an open button editor closes; Alt+click then selects the entry in it
                BarMenu::editButton(l, "navigation", refreshPath);
                CHECK(waitFor([&] { return findSingle<ButtonEditDialog>() != nullptr; }));
                CHECK(!QApplication::activeModalWidget());
                l->openToolbarEditor();
                ToolbarEditor* ed = findSingle<ToolbarEditor>();
                CHECK(ed && waitFor([&] { return !findSingle<ButtonEditDialog>(); }));
                BarMenu::editButton(l, "menus", "0/0");
                CHECK(waitFor([&] {
                    auto* it = ed->findChild<QTreeWidget*>("itemTree")->currentItem();
                    return it && it->parent() && !findSingle<ButtonEditDialog>();
                }));
                ed->reject();
                CHECK(waitFor([&] { return !findSingle<ToolbarEditor>(); }));
            }
            refresh = nullptr;
            buttons = l->findChild<QToolBar*>("navigation");
            for (QAction* a : buttons->actions()) if (a->property("commandId") == "nav.refresh") refresh = a;
            CHECK(refresh);
        }

        // drive buttons: plain right-click = the drive's menu, Alt = the edit menu. A drive of the test's own (the
        // test folder): every machine has one then (GitHub's macOS runner has none but the root)
        MountWatcher::instance().setVolumesForTest({{QDir::cleanPath(R), "TESTDRIVE", VolumeInfo::Local, {}}});
        QToolBar* drives = l->findChild<QToolBar*>("drives");
        QAction* drive = nullptr;
        CHECK(waitFor([&] {
            for (QAction* a : drives->actions()) if (a->property("isDrive").toBool() && a->isVisible()) { drive = a; return true; }
            return false;
        }));
        if (drive) {
            CHECK(drive->text() == "TESTDRIVE");
            CHECK(drive->property("cfgBar") == "drives" && BarMenu::itemType("drives", drive->property("cfgPath").toString()) == "drives");
            QWidget* db = drives->widgetForAction(drive);
            CHECK(waitFor([&] {   // a new button: laid out in its bar (the menu goes by where the click is)
                return db && db->isVisible() && l->childAt(l->mapFromGlobal(db->mapToGlobal(QPoint(3, 3)))) == db;
            }));
            rightClick(db, QPoint(3, 3), false);
            CHECK(last && lastNames.contains("drive.open") && lastNames.contains("copyPath"));
            const QString root = drive->property("driveRoot").toString();
            if (last) last->findChild<QAction*>("drive.openInNewTab")->trigger();
            CHECK(QDir::cleanPath(l->source()->path()) == QDir::cleanPath(root));
            rightClick(db, QPoint(3, 3), true);
            CHECK(lastName == "barEditMenu" && lastFirst.contains("Drive"));
        }
        MountWatcher::instance().setVolumesForTest({}, false);   // the machine's drives again

        // Alt+drag of buttons: moved within a bar and onto another bar; Ctrl: a copy without the key
        {
            auto ids = [](const QString& barId) {
                QStringList out;
                for (const QJsonValue& b : ToolbarBuilder::loadConfig()["toolbars"].toArray())
                    if (b.toObject()["id"] == barId)
                        for (const QJsonValue& v : b.toObject()["items"].toArray()) {
                            const QJsonObject o = v.toObject();
                            out << o.value("command").toString() + '|' + o.value("type").toString() + '|' + o.value("label").toString();
                        }
                return out;
            };
            const QStringList b0 = ids("buttons"), f0 = ids("fileops");
            CHECK(b0.size() >= 3 && !f0.isEmpty());
            CHECK(BarMenu::moveItem("buttons", "0", "buttons", int(b0.size())));   // the first to the end
            QStringList expect = b0;
            expect.append(expect.takeFirst());
            CHECK(ids("buttons") == expect);
            CHECK(BarMenu::moveItem("buttons", "1", "buttons", 1) && ids("buttons") == expect);   // dropped where it is
            CHECK(BarMenu::moveItem("buttons", "1", "buttons", 2) && ids("buttons") == expect);
            CHECK(BarMenu::moveItem("buttons", "2", "buttons", 0));   // backwards
            expect.prepend(expect.takeAt(2));
            CHECK(ids("buttons") == expect);
            CHECK(BarMenu::moveItem("buttons", "0", "fileops", 0));   // to another bar, at its start
            CHECK(ids("fileops").value(0) == expect.first() && ids("fileops").size() == f0.size() + 1);
            CHECK(ids("buttons") == expect.mid(1));
            // a copy: in both bars, the copy without the key (a key belongs to one button)
            QJsonObject keyed = BarMenu::item("fileops", "0");
            keyed["shortcut"] = "Ctrl+Alt+K";
            CHECK(BarMenu::replaceItem("fileops", "0", keyed));
            CHECK(BarMenu::moveItem("fileops", "0", "buttons", 99, true));   // past the end: last
            CHECK(BarMenu::item("fileops", "0")["shortcut"] == "Ctrl+Alt+K");
            const QJsonObject copied = BarMenu::item("buttons", QString::number(ids("buttons").size() - 1));
            CHECK(copied["command"] == keyed["command"] && !copied.contains("shortcut"));
            // what cannot be moved: a missing entry or bar, an entry inside a menu
            CHECK(!BarMenu::moveItem("buttons", "99", "fileops", 0) && !BarMenu::moveItem("nobar", "0", "fileops", 0)
                  && !BarMenu::moveItem("menus", "0/1", "buttons", 0));
            settle(100);   // the bars are rebuilt

            // where a drop goes: before a button over its first half, after it over the second
            QToolBar* bb = l->findChild<QToolBar*>("buttons");
            QList<QPair<int, QRect>> tagged;
            for (QAction* a : bb->actions()) {
                QWidget* w = bb->widgetForAction(a);
                const QString path = a->property("cfgPath").toString();
                if (w && w->isVisible() && !path.isEmpty() && !path.contains('/')) tagged.append({path.toInt(), w->geometry()});
            }
            CHECK(tagged.size() >= 2);
            if (tagged.size() >= 2) {
                const QRect r0 = tagged[0].second;
                QRect line;
                CHECK(BarMenu::dropIndex(bb, QPoint(r0.left() + 1, r0.center().y()), &line) == tagged[0].first && line.x() <= r0.left());
                CHECK(BarMenu::dropIndex(bb, QPoint(r0.right() - 1, r0.center().y()), &line) == tagged[1].first
                      && line.x() >= r0.right() - 2 && line.x() <= tagged[1].second.left());
                const QRect rl = tagged.last().second;
                CHECK(BarMenu::dropIndex(bb, QPoint(rl.right() - 1, rl.center().y())) == tagged.last().first + 1);
            }

            // the whole drop through the window: the dragged button's data, dropped onto the first button of
            // the File Operations bar: moved there (a line shows where while it is over the bar)
            QToolBar* fb = l->findChild<QToolBar*>("fileops");
            CHECK(fb && fb->isVisible());
            if (fb && fb->isVisible() && !tagged.isEmpty()) {
                QWidget* first = nullptr;
                for (QAction* a : fb->actions())
                    if (a->property("cfgPath") == "0" && fb->widgetForAction(a)) first = fb->widgetForAction(a);
                CHECK(first);
                const QString moving = ids("buttons").value(tagged[0].first);
                QMimeData mime;
                mime.setData(BarMenu::kItemMime, QJsonDocument(QJsonObject{{"bar", "buttons"}, {"path", QString::number(tagged[0].first)}})
                                                     .toJson(QJsonDocument::Compact));
                const QPoint at = first ? first->mapTo(l, QPoint(2, 2)) : QPoint();
                // (sent to the window's QWindow, as a real drag arrives: it hands them to the widget under the mouse)
                QWindow* win = l->windowHandle();
                CHECK(win);
                QDragEnterEvent enter(dragPos(at), Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(win, &enter);
                CHECK(enter.isAccepted() && enter.dropAction() == Qt::MoveAction);
                QDragMoveEvent move(dragPos(at), Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(win, &move);
                QWidget* dropLine = fb->findChild<QWidget*>("toolbarDropLine");
                CHECK(move.isAccepted() && dropLine && dropLine->isVisible());
                // a small window of its own (painted during a real drag too), on the bar, light blue
                CHECK(dropLine && dropLine->isWindow() && QRect(fb->mapToGlobal(QPoint(0, 0)), fb->size())
                                                              .intersects(dropLine->geometry()));
                CHECK(dropLine && dropLine->palette().color(QPalette::Window) == QColor(0x5a, 0xb4, 0xff));
                // over the file display: no place for a button
                const QPoint overFiles = l->source()->view()->viewport()->mapTo(l, QPoint(20, 20));
                QDragMoveEvent away(dragPos(overFiles), Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(win, &away);
                CHECK(!away.isAccepted() && !dropLine->isVisible());
                QDragMoveEvent back(dragPos(at), Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);   // back over the bar
                QApplication::sendEvent(win, &back);
                CHECK(back.isAccepted() && dropLine->isVisible());
                QDropEvent drop(QPointF(at), Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(win, &drop);
                CHECK(drop.isAccepted());
                CHECK(ids("fileops").value(0) == moving && !ids("buttons").contains(moving));
                settle(100);
            }
        }

        // hide a bar from the edit menu: remembered in the config
        QMenu* hm = BarMenu::editMenu(l, "buttons", "0", l);   // (the buttons were moved around above)
        hm->findChild<QAction*>("barHide")->trigger();
        delete hm;
        CHECK(l->findChild<QToolBar*>("buttons")->isHidden());
        bool shown = true;
        for (const QJsonValue& b : ToolbarBuilder::loadConfig()["toolbars"].toArray())
            if (b.toObject()["id"] == "buttons") shown = b.toObject()["visible"].toBool(true);
        CHECK(!shown);

        ContextMenu::setTestHook({});
        l->close();
        settle(50);
        QFile::remove(ToolbarBuilder::userConfigPath());
    }


    // ------------------------------------------------------------ 11. rectangle (rubber band) selection
    {
        for (int i = 0; i < 40; ++i) touch(R + QString("/band/f%1.txt").arg(i, 2, 10, QChar('0')));
        FilePane pane(R + "/band");
        pane.resize(600, 300);
        pane.show();
        FileView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 40; }));
        settle(50);
        auto vp = v->viewport();
        auto send = [&](QEvent::Type t, QPoint pos, Qt::MouseButtons buttons, Qt::KeyboardModifiers mods = {}) {
            QMouseEvent ev(t, pos, vp->mapToGlobal(pos), t == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                           buttons, mods);
            QApplication::sendEvent(vp, &ev);
        };
        auto selected = [&] {
            QStringList n;
            for (const QString& p : pane.selectedPaths()) n << QFileInfo(p).fileName();
            n.sort();
            return n;
        };
        auto row = [&](const char* name) { return rowByName(v, v->rootIndex(), name); };

        // name-only selection: the free part of a row is free space, so the rectangle can start there
        DisplayConfig cfg = DisplayConfig::defaults();
        cfg.selectByName = true;
        pane.applyDisplay(cfg);
        const QRect n1 = v->nameRect(row("f01.txt")), n3 = v->nameRect(row("f03.txt"));
        const QPoint start(n1.right() + 40, n1.center().y());
        CHECK(start.x() < vp->width() && !v->indexAt(start).isValid());
        send(QEvent::MouseButtonPress, start, Qt::LeftButton);
        CHECK(v->isBandSelecting());
        // not reaching the names yet: nothing selected, but the rectangle is drawn
        send(QEvent::MouseMove, QPoint(n1.right() + 10, n3.center().y()), Qt::LeftButton);
        auto* band = vp->findChild<QRubberBand*>();
        CHECK(band && band->isVisible() && selected().isEmpty());
        // touching the names of rows 1..3
        send(QEvent::MouseMove, QPoint(n1.right() - 3, n3.center().y()), Qt::LeftButton);
        CHECK(selected() == (QStringList{"f01.txt", "f02.txt", "f03.txt"}));
        // shrinking takes rows off again
        send(QEvent::MouseMove, QPoint(n1.right() - 3, n1.center().y() + 1), Qt::LeftButton);
        CHECK(selected() == QStringList{"f01.txt"});
        send(QEvent::MouseButtonRelease, QPoint(n1.right() - 3, n1.center().y() + 1), Qt::NoButton);
        CHECK(!v->isBandSelecting() && band->isHidden() && selected() == QStringList{"f01.txt"});

        // Ctrl keeps the selection there was and adds to it
        const QRect n5 = v->nameRect(row("f05.txt")), n6 = v->nameRect(row("f06.txt"));
        send(QEvent::MouseButtonPress, QPoint(n5.right() + 30, n5.center().y()), Qt::LeftButton, Qt::ControlModifier);
        send(QEvent::MouseMove, QPoint(n5.left() + 2, n6.center().y()), Qt::LeftButton, Qt::ControlModifier);
        send(QEvent::MouseButtonRelease, QPoint(n5.left() + 2, n6.center().y()), Qt::NoButton, Qt::ControlModifier);
        CHECK(selected() == (QStringList{"f01.txt", "f05.txt", "f06.txt"}));

        // without Ctrl a new rectangle starts a new selection; dragging past the bottom edge scrolls on
        send(QEvent::MouseButtonPress, start, Qt::LeftButton);
        CHECK(selected().isEmpty());
        send(QEvent::MouseMove, QPoint(n1.left() + 2, vp->height() + 20), Qt::LeftButton);
        CHECK(waitFor([&] { return v->verticalScrollBar()->value() == v->verticalScrollBar()->maximum(); }, 6000));
        CHECK(waitFor([&] { return selected().size() == 39; }));   // f01 .. f39
        send(QEvent::MouseButtonRelease, QPoint(n1.left() + 2, vp->height() + 20), Qt::NoButton);
        CHECK(selected().first() == "f01.txt" && selected().last() == "f39.txt");

        // dragging from a name still drags the file, not a rectangle
        v->scrollToTop();
        const QRect n2 = v->nameRect(row("f02.txt"));
        send(QEvent::MouseButtonPress, n2.center(), Qt::LeftButton);
        CHECK(!v->isBandSelecting());
        send(QEvent::MouseButtonRelease, n2.center(), Qt::NoButton);
        CHECK(selected() == QStringList{"f02.txt"});

        // whole-row selection: the free space is below the last row
        cfg.selectByName = false;
        pane.applyDisplay(cfg);
        pane.resize(600, 1200);
        settle(50);
        const QRect last = v->visualRect(row("f39.txt"));
        CHECK(last.bottom() + 30 < vp->height());
        const QRect n37 = v->nameRect(row("f37.txt"));
        send(QEvent::MouseButtonPress, QPoint(n37.left() + 5, last.bottom() + 20), Qt::LeftButton);
        CHECK(v->isBandSelecting());
        send(QEvent::MouseMove, QPoint(n37.left() + 5, n37.center().y()), Qt::LeftButton);
        send(QEvent::MouseButtonRelease, QPoint(n37.left() + 5, n37.center().y()), Qt::NoButton);
        CHECK(selected() == (QStringList{"f37.txt", "f38.txt", "f39.txt"}));
        // a rectangle right of the names touches nothing
        send(QEvent::MouseButtonPress, QPoint(vp->width() - 10, last.bottom() + 20), Qt::LeftButton);
        send(QEvent::MouseMove, QPoint(vp->width() - 30, n37.center().y()), Qt::LeftButton);
        send(QEvent::MouseButtonRelease, QPoint(vp->width() - 30, n37.center().y()), Qt::NoButton);
        CHECK(selected().isEmpty());
    }


    // ------------------------------------------------------------ 12. hidden files in Preferences > Filters
    {
        QFile::remove(ToolbarBuilder::userConfigPath());
        // the button left the default button bar and leaves existing ones; the View menu keeps it
        auto hasCmd = [](const QJsonObject& cfg, const QString& bar, const QString& cmd) {
            bool found = false;
            std::function<void(const QJsonArray&)> walk = [&](const QJsonArray& items) {
                for (const QJsonValue& v : items) {
                    if (v.toObject()["command"].toString() == cmd) found = true;
                    walk(v.toObject()["items"].toArray());
                }
            };
            for (const QJsonValue& b : cfg["toolbars"].toArray())
                if (b.toObject()["id"].toString() == bar) walk(b.toObject()["items"].toArray());
            return found;
        };
        QJsonObject def = ToolbarBuilder::defaultConfig();
        CHECK(!hasCmd(def, "buttons", "view.showHidden") && hasCmd(def, "menus", "view.showHidden"));

        touch(R + "/hid/.secret");
        makeHidden(R + "/hid/.secret");
        touch(R + "/hid/plain");
        Window* l = Window::openNew(R + "/hid");
        FileView* v = l->source()->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 1; }));   // hidden by default
        auto& dlg = *new PreferencesDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        dlg.showPage("filter");   // the old page id still works
        CHECK(dlg.currentPage() == "filters");
        auto* box = dlg.findChild<QCheckBox*>("showHidden");
        CHECK(box && !box->isChecked());
        box->setChecked(true);
        CHECK(dlg.apply());
        CHECK(DisplayConfig::load().showHidden);
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 2; }));
        QAction* toggle = nullptr;
        for (QAction* a : l->findChildren<QAction*>()) if (a->property("commandId") == "view.showHidden") toggle = a;
        CHECK(toggle && toggle->isChecked());
        // the command still switches one window
        l->runCommand("view.showHidden", {{"checked", false}});
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 1; }));
        CHECK(!toggle->isChecked() && DisplayConfig::load().showHidden);
        // new windows start with the setting
        Window* l2 = Window::openNew(R + "/hid");
        FileView* v2 = l2->source()->view();
        CHECK(waitFor([&] { return v2->model()->rowCount(v2->rootIndex()) == 2; }));
        // saving Preferences without changing it leaves the per-window state alone
        CHECK(dlg.apply());
        CHECK(v->model()->rowCount(v->rootIndex()) == 1);
        l2->close();
        l->close();
        settle(50);
        QFile::remove(ToolbarBuilder::userConfigPath());
    }


    // ------------------------------------------------------------ 13. Esc in the path field
    {
        QDir().mkpath(R + "/pe/sub");
        FilePane pane(R + "/pe");
        pane.show();
        pane.activateWindow();
        CHECK(QTest::qWaitForWindowActive(&pane));
        auto* edit = pane.findChildren<QLineEdit*>().value(0);
        for (QLineEdit* e : pane.findChildren<QLineEdit*>())
            if (e->text() == QDir::toNativeSeparators(QDir::cleanPath(R + "/pe"))) edit = e;
        const QString orig = QDir::toNativeSeparators(QDir::cleanPath(R + "/pe"));
        CHECK(edit && edit->text() == orig);
        CHECK(!pane.editingPath() && edit->isHidden());   // folder buttons first
        pane.editPath();
        CHECK(pane.editingPath() && QApplication::focusWidget() == edit && edit->selectedText() == orig);
        QTest::keyClicks(edit, "/some/where/else");
        CHECK(edit->text() != orig);
        QTest::keyClick(edit, Qt::Key_Escape);
        CHECK(edit->text() == orig && pane.path() == QDir::cleanPath(R + "/pe"));
        CHECK(QApplication::focusWidget() == edit && edit->selectedText() == orig);
        QTest::keyClick(edit, Qt::Key_Escape);   // nothing to revert: back to the list and the buttons
        CHECK(QApplication::focusWidget() == pane.view() && !pane.editingPath());
        // after navigating, Esc reverts to the new folder
        pane.goTo(R + "/pe/sub");
        pane.editPath();
        edit->setText("x");
        QTest::keyClick(edit, Qt::Key_Escape);
        CHECK(edit->text() == QDir::toNativeSeparators(QDir::cleanPath(R + "/pe/sub")));
    }


    // ------------------------------------------------------------ 14. per-file icons load in the background
    {
        for (int i = 0; i < 30; ++i) touch(R + QString("/icons/app%1.exe").arg(i));
        touch(R + "/icons/readme.txt");
        FilePane pane(R + "/icons");
        pane.resize(500, 400);
        pane.show();
        FileView* v = pane.view();
        auto* proxy = qobject_cast<FileSortProxy*>(v->model());
        CHECK(proxy);
        FileModel* fm = proxy->fileModel();
        std::atomic<int> loads{0};
        QImage red(16, 16, QImage::Format_ARGB32);
        red.fill(Qt::red);
        fm->setAsyncIcons({"EXE"}, [&loads, red](const QString&) {   // a slow icon, like a big .exe on Windows
            QThread::msleep(150);
            ++loads;
            return QList<QImage>{red};
        });
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 31; }));
        // persistent: arriving icons can re-sort the proxy, which leaves a plain index dangling
        const QPersistentModelIndex app = rowByName(v, v->rootIndex(), "app3.exe");
        QElapsedTimer t;
        t.start();
        const QIcon first = app.data(Qt::DecorationRole).value<QIcon>();
        for (int i = 0; i < 30; ++i) v->model()->index(i, 0, v->rootIndex()).data(Qt::DecorationRole);   // like painting a page
        CHECK(t.elapsed() < 100);   // no waiting on the GUI thread
        CHECK(!first.isNull() && first.pixmap(16).toImage().pixel(8, 8) != red.pixel(8, 8));   // placeholder meanwhile
        CHECK(fm->pendingIcons() >= 1);
        QSignalSpy changed(v->model(), &QAbstractItemModel::dataChanged);
        CHECK(waitFor([&] { return fm->pendingIcons() == 0; }, 8000));
        CHECK(changed.count() >= 1);   // the view repaints the rows whose icon arrived
        const QIcon loaded = app.data(Qt::DecorationRole).value<QIcon>();
        CHECK(loaded.pixmap(16).toImage().pixel(8, 8) == red.pixel(8, 8));
        const int n = loads;
        CHECK(n == 30);   // each file once
        app.data(Qt::DecorationRole);
        settle(50);
        CHECK(loads == n && fm->pendingIcons() == 0);   // cached
        // other files keep their normal icon, no loader involved
        rowByName(v, v->rootIndex(), "readme.txt").data(Qt::DecorationRole);
        CHECK(fm->pendingIcons() == 0);
        fm->setAsyncIcons({}, {});
    }


    // ------------------------------------------------------------ 15. toolbar editor: label per button, command categories
    {
        QFile::remove(ToolbarBuilder::userConfigPath());
        Window* l = Window::openNew(R + "/sbar");
        auto& ed = *new ToolbarEditor(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        auto* list = ed.findChild<QTreeWidget*>("commandList");
        auto* cat = ed.findChild<QComboBox*>("commandCategory");
        auto* search = ed.findChild<QLineEdit*>("commandSearch");
        CHECK(list && cat && search && cat->itemText(0) == "All");
        auto shown = [&] {
            QStringList ids;
            for (int i = 0; i < list->topLevelItemCount(); ++i)
                if (!list->topLevelItem(i)->isHidden()) ids << list->topLevelItem(i)->data(0, Qt::UserRole).toString();
            return ids;
        };
        const int all = int(shown().size());
        CHECK(all == list->topLevelItemCount() && all > 20);
        // three columns: Function | Icon | Action name
        CHECK(list->columnCount() == 3 && list->headerItem()->text(0) == "Function" && list->headerItem()->text(1) == "Icon"
              && list->headerItem()->text(2) == "Action name");
        QTreeWidgetItem* copyRow = nullptr;
        for (int i = 0; i < list->topLevelItemCount(); ++i)
            if (list->topLevelItem(i)->text(2) == "file.copy") copyRow = list->topLevelItem(i);
        CHECK(copyRow && copyRow->text(0) == "Copy to Destination" && copyRow->text(1).isEmpty());
        bool iconColumn = false;   // icons sit in their own column
        for (int i = 0; i < list->topLevelItemCount(); ++i)
            iconColumn |= !list->topLevelItem(i)->icon(1).isNull() && list->topLevelItem(i)->icon(0).isNull();
        CHECK(iconColumn);
        cat->setCurrentIndex(cat->findText("Navigation"));
        QStringList nav = shown();
        CHECK(nav.contains("nav.up") && nav.contains("nav.back") && !nav.contains("file.copy"));
        for (const QString& id : nav) CHECK(id.startsWith("nav."));
        cat->setCurrentIndex(cat->findText("File/Folder Actions"));
        CHECK(shown().contains("file.copy") && shown().contains("item.open") && !shown().contains("nav.up"));
        search->setText("copy");
        CHECK(shown().contains("file.copy") && !shown().contains("item.open"));
        cat->setCurrentIndex(0);   // All + search
        for (const QString& id : shown())
            CHECK((id.contains("copy", Qt::CaseInsensitive)
                  || CommandRegistry::instance().find(id)->text.contains("copy", Qt::CaseInsensitive)));
        search->clear();
        CHECK(int(shown().size()) == all);
        CHECK(CommandRegistry::category("settings.preferences") == "General" && CommandRegistry::category("tab.new") == "Tabs and Windows");

        // the items are a table too: Icon | Function name | Shortcut
        {
            ToolbarEditor e3(l);
            CHECK(e3.selectItem("menus", "0/0"));
            auto* it3 = e3.findChild<QTreeWidget*>("itemTree");
            CHECK(it3->columnCount() == 3 && it3->headerItem()->text(0) == "Icon" && it3->headerItem()->text(1) == "Function name"
                  && it3->headerItem()->text(2) == "Shortcut");
            QTreeWidgetItem* cur = it3->currentItem();   // File > New Window (Ctrl+Shift+N)
            CHECK(cur && cur->text(1) == "New Window" && cur->text(2) == QKeySequence("Ctrl+Shift+N").toString(QKeySequence::NativeText)
                  && cur->toolTip(1) == "window.new" && cur->text(0).isEmpty());
            CHECK(it3->topLevelItem(0)->text(1).startsWith("File"));
            // alternating rows in a faint grey (5 % towards the text colour), in both lists
            for (QTreeWidget* t : {it3, e3.findChild<QTreeWidget*>("commandList")}) {
                CHECK(t && t->alternatingRowColors());
                const QColor b = t->palette().color(QPalette::Base), a = t->palette().color(QPalette::AlternateBase);
                CHECK(a != b && qAbs(a.lightness() - b.lightness()) <= 16);
            }
        }
        // label on for one button of an icon-only bar
        CHECK(ed.selectItem("buttons", "0"));
        auto* tree = ed.findChild<QTreeWidget*>("itemTree");
        auto* showLabel = ed.findChild<QCheckBox*>("showLabel");
        CHECK(showLabel && !showLabel->isHidden() && !showLabel->isChecked());   // follows the bar: icons only
        const QString cmd0 = tree->currentItem()->data(0, Qt::UserRole).toMap().value("command").toString();
        showLabel->setChecked(true);
        CHECK(tree->currentItem()->data(0, Qt::UserRole).toMap().value("showLabel").toBool());
        // inside a menu there is no such switch
        CHECK(ed.selectItem("menus", "0/0"));
        CHECK(showLabel->isHidden());
        CHECK(ed.save());
        settle(50);
        QToolBar* buttons = l->findChild<QToolBar*>("buttons");
        QAction* a0 = nullptr;
        for (QAction* a : buttons->actions()) if (a->property("cfgPath") == "0") a0 = a;
        CHECK(a0 && a0->property("commandId") == cmd0);
        auto* b0 = a0 ? qobject_cast<QToolButton*>(buttons->widgetForAction(a0)) : nullptr;
        CHECK(b0 && b0->toolButtonStyle() == Qt::ToolButtonTextBesideIcon);
        // the others still follow the bar
        QAction* a1 = nullptr;
        for (QAction* a : buttons->actions()) if (a->property("cfgPath") == "1") a1 = a;
        if (a1 && buttons->widgetForAction(a1))
            CHECK(qobject_cast<QToolButton*>(buttons->widgetForAction(a1))->toolButtonStyle() == Qt::ToolButtonIconOnly);
        // switching it back off removes the override
        auto& ed2 = *new ToolbarEditor(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        CHECK(ed2.selectItem("buttons", "0"));
        auto* sl2 = ed2.findChild<QCheckBox*>("showLabel");
        CHECK(sl2->isChecked());
        sl2->setChecked(false);
        CHECK(!ed2.findChild<QTreeWidget*>("itemTree")->currentItem()->data(0, Qt::UserRole).toMap().contains("showLabel"));
        CHECK(ed2.save());
        l->close();
        settle(50);
        QFile::remove(ToolbarBuilder::userConfigPath());
    }


    // ------------------------------------------------------------ 16. path bar: folder buttons with arrows
    {
        using S = PathBar::Segment;
        auto segs = [](const QString& p) { QStringList o; for (const S& s : PathBar::segments(p)) o << s.label + "=" + s.path; return o; };
        CHECK(segs("/") == QStringList{"/=/"});
        CHECK(segs("/home/sven/x") == (QStringList{"/=/", "home=/home", "sven=/home/sven", "x=/home/sven/x"}));
        CHECK(segs("C:/Users/sven") == (QStringList{"C:=C:/", "Users=C:/Users", "sven=C:/Users/sven"}));
        CHECK(segs("c:\\") == QStringList{"C:=C:/"});
        CHECK(PathBar::segments("//srv/share/dir").size() == 2 && PathBar::segments("//srv/share/dir")[0].path == "//srv/share"
              && PathBar::segments("//srv/share/dir")[1].path == "//srv/share/dir");

        QDir().mkpath(R + "/pb/inner/deep");
        QDir().mkpath(R + "/pb/inner/zeta");
        QDir().mkpath(R + "/pb/inner/alpha10");
        QDir().mkpath(R + "/pb/inner/alpha9");
        QDir().mkpath(R + "/pb/inner/.dot");
        makeHidden(R + "/pb/inner/.dot");
        touch(R + "/pb/inner/file.txt");
        const QString deep = QDir::cleanPath(R + "/pb/inner/deep");
        FilePane pane(deep);
        pane.resize(3000, 300);
        pane.show();
        CHECK(QTest::qWaitForWindowActive(&pane));
        PathBar* bar = pane.pathBar();
        CHECK(bar && bar->isVisible() && bar->path() == deep);
        auto crumbs = bar->findChildren<QToolButton*>("crumb");
        auto arrows = bar->findChildren<QToolButton*>("crumbArrow");
        CHECK(crumbs.size() == PathBar::segments(deep).size() && arrows.size() == crumbs.size());   // an arrow after each folder
        QToolButton* innerBtn = nullptr; QToolButton* innerArrow = nullptr;
        for (QToolButton* b : crumbs) if (b->text() == "inner") innerBtn = b;
        for (QToolButton* b : arrows) if (b->property("dirPath").toString() == QDir::cleanPath(R + "/pb/inner")) innerArrow = b;
        CHECK(innerBtn && innerArrow && crumbs.last()->text() == "deep" && crumbs.last()->font().bold());

        // the arrow lists that folder's subfolders (not files, not hidden ones), natural order, current one bold
        QMenu* shown = nullptr;
        QObject::connect(bar, &PathBar::menuShown, bar, [&](QMenu* m) { shown = m; });
        innerArrow->click();
        CHECK(waitFor([&] { return shown != nullptr; }));
        QStringList entries;
        QAction* deepAct = nullptr; QAction* zetaAct = nullptr;
        if (shown) for (QAction* a : shown->actions()) {
            entries << a->text();
            if (a->text() == "deep") deepAct = a;
            if (a->text() == "zeta") zetaAct = a;
        }
        CHECK(entries == (QStringList{"alpha9", "alpha10", "deep", "zeta"}));
        CHECK(deepAct && deepAct->font().bold() && zetaAct && !zetaAct->font().bold());
        // choosing an entry goes there
        if (zetaAct) zetaAct->trigger();
        CHECK(pane.path() == QDir::cleanPath(R + "/pb/inner/zeta") && bar->path() == pane.path());
        // with hidden files shown, hidden folders are listed too
        pane.setShowHidden(true);
        shown = nullptr;
        bar->openFolderMenu(QDir::cleanPath(R + "/pb/inner"), bar);
        CHECK(waitFor([&] { return shown != nullptr; }));
        bool dot = false;
        if (shown) { for (QAction* a : shown->actions()) dot |= a->text() == ".dot"; shown->close(); }
        CHECK(dot);
        pane.setShowHidden(false);
        // an empty folder says so
        shown = nullptr;
        bar->openFolderMenu(QDir::cleanPath(R + "/pb/inner/zeta"), bar);
        CHECK(waitFor([&] { return shown != nullptr; }));
        CHECK(shown && shown->actions().size() == 1 && !shown->actions().first()->isEnabled());
        if (shown) shown->close();

        // a folder button goes to that folder
        for (QToolButton* b : bar->findChildren<QToolButton*>("crumb")) if (b->text() == "pb") { b->click(); break; }
        CHECK(pane.path() == QDir::cleanPath(R + "/pb"));

        // a click on the free space opens the text field, Enter goes there and back to the buttons
        QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(bar->width() - 5, bar->height() / 2));
        auto* edit = pane.findChild<QLineEdit*>("pathEdit");
        CHECK(pane.editingPath() && edit->isVisible() && edit->selectedText() == QDir::toNativeSeparators(pane.path()));
        edit->setText(QDir::toNativeSeparators(R + "/pb/inner"));
        QTest::keyClick(edit, Qt::Key_Return);
        CHECK(pane.path() == QDir::cleanPath(R + "/pb/inner") && !pane.editingPath() && bar->isVisible());
        // Ctrl+L too; clicking into the list gives the buttons back
        pane.activateWindow();   // the folder menus above took the activation; not every platform gives it back
        CHECK(QTest::qWaitForWindowActive(&pane));
        pane.view()->setFocus();
        QTest::keyClick(pane.view(), Qt::Key_L, Qt::ControlModifier);
        CHECK(pane.editingPath() && QApplication::focusWidget() == edit);
        pane.view()->setFocus();
        CHECK(waitFor([&] { return !pane.editingPath(); }));

        // too long for the bar: the leftmost folders move into the "«" menu
        pane.goTo(deep);
        pane.resize(260, 300);
        settle(50);
        auto* over = bar->findChild<QToolButton*>("crumbOverflow");
        CHECK(over && over->isVisible());
        int hidden = 0;
        for (QToolButton* b : bar->findChildren<QToolButton*>("crumb")) hidden += b->isHidden();
        CHECK(hidden > 0 && !bar->findChildren<QToolButton*>("crumb").last()->isHidden());
        shown = nullptr;
        over->click();
        CHECK(shown && shown->actions().size() == hidden);
        if (shown) { shown->actions().first()->trigger(); }   // the nearest hidden folder
        CHECK(pane.path() != deep && deep.startsWith(pane.path()));
        pane.resize(3000, 300);
        settle(50);
        CHECK(over->isHidden());

        // the path does not set the pane's minimum width (it held the window wide, more or less per
        // folder); a last folder name too long for the bar is shortened, its full path in the tooltip
        const QString longName = QString(60, u'x') + "end";
        QDir().mkpath(R + "/pb/" + longName);
        const int minShort = pane.minimumSizeHint().width();
        pane.goTo(R + "/pb/" + longName);
        settle(50);
        CHECK(pane.minimumSizeHint().width() == minShort);
        pane.resize(240, 300);   // room for "x...end" inside the path frame
        settle(50);
        QToolButton* lastBtn = bar->findChildren<QToolButton*>("crumb").last();
        CHECK(lastBtn->text() != longName && lastBtn->text().endsWith("end") && lastBtn->toolTip().endsWith(longName));
        CHECK(lastBtn->geometry().right() < bar->width());
        pane.resize(3000, 300);
        settle(50);
        CHECK(bar->findChildren<QToolButton*>("crumb").last()->text() == longName);
    }


    // ------------------------------------------------------------ 17. batch rename
    {
        using namespace BatchRename;
        const QString B = R + "/br";
        QDir(B).removeRecursively();
        for (const char* n : {"Holiday photo.JPG", "notes.txt", "readme", "a.txt", "b.txt"}) touch(B + "/" + n);
        auto names = [&](const QList<Item>& items) { QStringList o; for (const Item& i : items) o << i.newName; return o; };
        auto st = [&](const QList<Item>& items) { QList<int> o; for (const Item& i : items) o << int(i.status); return o; };
        const QStringList three{B + "/Holiday photo.JPG", B + "/notes.txt", B + "/readme"};
        Options o;
        o.pattern = "[N]_[C].[E]"; o.counterDigits = 3; o.counterStart = 9;
        CHECK(names(plan(three, o)) == (QStringList{"Holiday photo_009.JPG", "notes_010.txt", "readme_011"}));   // no "." without extension
        o = {};
        o.caseMode = Case::Lower;
        CHECK(names(plan(three, o)) == (QStringList{"holiday photo.JPG", "notes.txt", "readme"}));   // extension kept
        o.keepExtension = false;
        CHECK(names(plan(three, o))[0] == "holiday photo.jpg");
        o = {};
        o.caseMode = Case::Title;
        CHECK(names(plan(three, o))[0] == "Holiday Photo.JPG");
        o = {};
        o.find = " "; o.replace = "-";
        CHECK(names(plan(three, o))[0] == "Holiday-photo.JPG");
        o = {};
        o.find = "^(\\w+) (\\w+)"; o.replace = "$2 $1"; o.regex = true;
        CHECK(names(plan(three, o))[0] == "photo Holiday.JPG");
        o = {};
        o.pattern = "[P]-[F]";
        CHECK(names(plan({B + "/a.txt"}, o)) == QStringList{"br-a.txt"});
        // conflicts: an existing name, the same name twice, invalid names; unchanged rows are fine
        o = {}; o.pattern = "b.txt";
        CHECK(st(plan({B + "/a.txt"}, o)) == QList<int>{Item::Exists});
        o.pattern = "same.txt";
        CHECK(st(plan({B + "/a.txt", B + "/notes.txt"}, o)) == (QList<int>{Item::Duplicate, Item::Duplicate}));
        o.pattern = "x/y";
        CHECK(st(plan({B + "/a.txt"}, o)) == QList<int>{Item::Invalid});
        o.pattern = "";
        CHECK(st(plan({B + "/a.txt"}, o)) == QList<int>{Item::Unchanged});
        // a swap works (both names are part of the batch)
        { QFile f(B + "/a.txt"); CHECK(f.open(QIODevice::WriteOnly)); f.write("A"); }
        { QFile f(B + "/b.txt"); CHECK(f.open(QIODevice::WriteOnly)); f.write("B"); }
        QList<Item> swap = plan({B + "/a.txt", B + "/b.txt"}, Options{});
        swap[0].newName = "b.txt"; swap[0].status = Item::Ok;
        swap[1].newName = "a.txt"; swap[1].status = Item::Ok;
        QString err;
        CHECK(apply(swap, &err));
        { QFile f(B + "/a.txt"); CHECK(f.open(QIODevice::ReadOnly)); CHECK(f.readAll() == "B"); }
        // the dialog: live preview, Rename button only when possible
        BatchRenameDialog dlg({B + "/notes.txt", B + "/readme"});
        auto* pattern = dlg.findChild<QLineEdit*>("renamePattern");
        auto* preview = dlg.findChild<QTreeWidget*>("renamePreview");
        auto* ok = dlg.findChild<QPushButton*>("renameOk");
        CHECK(pattern && preview && ok && preview->topLevelItemCount() == 2 && !ok->isEnabled());   // nothing changes yet
        pattern->setText("doc[C].[E]");
        CHECK(preview->topLevelItem(0)->text(1) == "doc1.txt" && preview->topLevelItem(1)->text(1) == "doc2" && ok->isEnabled());
        pattern->setText("a.txt");   // exists (and twice)
        CHECK(!ok->isEnabled() && !preview->topLevelItem(0)->text(2).isEmpty());
        pattern->setText("doc[C].[E]");
        dlg.findChild<QComboBox*>("renameCase")->setCurrentIndex(2);   // UPPER
        CHECK(preview->topLevelItem(0)->text(1) == "DOC1.txt");
        CHECK(dlg.renameNow());
        CHECK(QFileInfo::exists(B + "/DOC1.txt") && QFileInfo::exists(B + "/DOC2") && !QFileInfo::exists(B + "/notes.txt"));
    }

    // ------------------------------------------------------------ 18. file types: own action per mouse button
    {
        DisplayConfig c = DisplayConfig::defaults();
        DisplayConfig::FileType img;
        img.name = "Images";
        img.patterns = {"*.png", "*.jp*g"};
        img.mouse["middle"] = {"item.openInNewTab", {}};
        img.mouse["double"] = {"", {}};   // set, but nothing
        DisplayConfig::FileType txt;
        txt.name = "Text";
        txt.patterns = {"*.TXT", "readme*"};
        txt.mouse["double"] = {"item.run", {{"program", "notepad"}}};
        c.fileTypes = {img, txt};
        CHECK(img.matches("Photo.JPEG") && img.matches("x.png") && !img.matches("x.pngx") && txt.matches("readme") && txt.matches("a.txt"));
        CHECK(c.fileAction("a.png", "middle").command == "item.openInNewTab");
        CHECK(c.fileAction("a.png", "double").command.isEmpty());                // explicitly nothing
        CHECK(c.fileAction("a.png", "right").command == "item.contextMenu");     // not set: general file action
        CHECK(c.fileAction("a.TXT", "double").command == "item.run" && c.fileAction("a.TXT", "double").args.value("program") == "notepad");
        CHECK(c.fileAction("a.zip", "double").command == "item.open");
        CHECK(DisplayConfig::fromJson(c.toJson()) == c);   // stored and read back
        const QJsonObject j = c.toJson();
        CHECK(j["fileTypes"].toArray().size() == 2 && j["fileTypes"][0]["patterns"][1] == "*.jp*g");
        // patterns may be one string too
        const DisplayConfig s = DisplayConfig::fromJson(QJsonDocument::fromJson(
            R"({"fileTypes":[{"name":"A","patterns":"*.a; *.b","mouse":{"middle":"nav.up"}}]})").object());
        CHECK(s.fileTypes.size() == 1 && s.fileTypes[0].patterns == (QStringList{"*.a", "*.b"}) && s.fileAction("x.b", "middle").command == "nav.up");

        // in a window: a middle click on an image opens it per the type... (a folder action, so use a file type
        // that opens a new tab with the item's folder: item.openInNewTab works for folders only, so check
        // through the command that runs instead)
        QDir().mkpath(R + "/ft");
        touch(R + "/ft/pic.png");
        touch(R + "/ft/doc.zip");
        Window* l = Window::openNew(R + "/ft");
        FilePane* p = l->source();
        QStringList ran;
        CommandRegistry::instance().add({"test.record", "Record", "", false, [&ran](Window* lst, const QVariantMap&) {
            ran << QFileInfo(lst->source()->currentItemPath()).fileName();
        }});
        DisplayConfig c2 = DisplayConfig::defaults();
        DisplayConfig::FileType t;
        t.name = "PNG";
        t.patterns = {"*.png"};
        t.mouse["middle"] = {"test.record", {}};
        c2.fileTypes = {t};
        p->applyDisplay(c2);
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 2; }));
        QTest::mouseClick(v->viewport(), Qt::MiddleButton, {}, onName(v, rowByName(v, v->rootIndex(), "pic.png")));
        CHECK(ran == QStringList{"pic.png"});
        QTest::mouseClick(v->viewport(), Qt::MiddleButton, {}, onName(v, rowByName(v, v->rootIndex(), "doc.zip")));
        CHECK(ran == QStringList{"pic.png"});   // general file middle = nothing
        CHECK(p->display().fileTypes.size() == 1);

        // item.run: placeholders, {paths}
        CHECK(CommandRegistry::expandRunArguments({"-x", "{path}", "{stem}.{ext}", "{dir}"}, R + "/a/b/c.txt", {}, {})   // absolute everywhere ("/a/b" gets a drive on Windows)
              == (QStringList{"-x", QDir::toNativeSeparators(R + "/a/b/c.txt"), "c.txt", QDir::toNativeSeparators(R + "/a/b")}));
        CHECK(CommandRegistry::expandRunArguments({"{paths}", "{dest}"}, "/a/x", {"/a/x", "/a/y"}, "/d")
              == (QStringList{QDir::toNativeSeparators("/a/x"), QDir::toNativeSeparators("/a/y"), QDir::toNativeSeparators("/d")}));
#ifndef Q_OS_WIN
        // a real program, started for the focused file
        p->view()->setCurrentIndex(rowByName(v, v->rootIndex(), "pic.png"));
        l->runCommand("item.run", {{"program", "/bin/sh"}, {"arguments", QStringList{"-c", "echo \"$1\" > out.txt", "x", "{name}"}}});
        CHECK(waitFor([&] { QFile f(R + "/ft/out.txt"); return f.open(QIODevice::ReadOnly) && f.readAll().trimmed() == "pic.png"; }));
#endif
        // Preferences page
        auto& dlg = *new PreferencesDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        dlg.showPage("filetypes");
        CHECK(dlg.currentPage() == "filetypes");
        auto* typeList = dlg.findChild<QListWidget*>("fileTypeList");
        dlg.findChild<QPushButton*>("fileTypeNew")->click();
        CHECK(typeList->count() == 1);
        dlg.findChild<QLineEdit*>("fileTypeName")->setText("Archives");
        dlg.findChild<QLineEdit*>("fileTypePatterns")->setText("*.zip; *.7z");
        auto* mid = dlg.findChild<QComboBox*>("fileType.middle");
        mid->setCurrentIndex(mid->findData("item.run"));
        auto* midArgs = dlg.findChild<QLineEdit*>("fileType.middle.args");
        CHECK(midArgs->placeholderText().contains("notepad.exe {path}"));   // an example for the chosen command
        midArgs->setText("7z x {path}");   // as after the command on a button, no JSON
        const DisplayConfig cur = dlg.currentDisplay();
        CHECK(cur.fileTypes.size() == 1 && cur.fileTypes[0].name == "Archives" && cur.fileTypes[0].patterns == (QStringList{"*.zip", "*.7z"}));
        CHECK(cur.fileTypes[0].mouse.size() == 1 && cur.fileTypes[0].mouse.value("middle").args.value("program") == "7z");
        CHECK(cur.fileTypes[0].mouse.value("middle").args.value("arguments").toStringList() == (QStringList{"x", "{path}"}));
        CHECK(typeList->item(0)->text() == "Archives");
        CHECK(dlg.apply());
        CHECK(DisplayConfig::load().fileTypes == cur.fileTypes);
        dlg.findChild<QPushButton*>("fileTypeDelete")->click();
        CHECK(typeList->count() == 0 && dlg.currentDisplay().fileTypes.isEmpty());
        CHECK(dlg.apply());
        CommandRegistry::instance().remove("test.record");
        l->close();
        settle(50);
        QFile::remove(ToolbarBuilder::userConfigPath());
    }

    // ------------------------------------------------------------ 19. scripting (JavaScript)
    if (Scripting::available()) {
        QDir().mkpath(R + "/js/sub");
        touch(R + "/js/one.txt");
        touch(R + "/js/two.txt");
        Window* l = Window::openNew(R + "/js");
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 3; }));
        QString err;
        // the API
        CHECK(Scripting::runCode(l, R"(
            if (window.source.path !== args.expect) throw new Error("source " + window.source);
            if ("" + window.source !== args.expect) throw new Error("as text " + window.source);
            const n = window.select(["one.txt", "two.txt"]);
            if (n !== 2) throw new Error("select " + n);
            window.writeText("made.txt", "hello " + window.selected.length);
            window.mkdir("newdir/deeper");
            window.rename("two.txt", "zwei.txt");
            const i = window.info("made.txt");
            if (!i || i.isDir || i.name !== "made.txt") throw new Error("info");
            if (window.readText("made.txt") !== "hello 2") throw new Error("read");
            if (window.readText("missing") !== null) throw new Error("missing");
            if (!window.list(".").includes("sub")) throw new Error("list");
        )", {{"expect", QDir::toNativeSeparators(QDir::cleanPath(R + "/js"))}}, &err, "api.js", true));
        CHECK(err.isEmpty());
        if (!err.isEmpty()) std::printf("%s\n", qPrintable(err));
        CHECK(QFileInfo(R + "/js/newdir/deeper").isDir() && QFileInfo::exists(R + "/js/zwei.txt") && !QFileInfo::exists(R + "/js/two.txt"));
        // dual-pane: the destination's selection, apart from the source's
        {
            l->setDual(true);
            settle(50);
            FilePane* other = l->dest();
            CHECK(other && other != p);
            if (other) {
                other->goTo(R + "/js");
                CHECK(waitFor([&] { return other->path() == QDir::cleanPath(R + "/js") && other->view()->model()->rowCount(other->view()->rootIndex()) >= 4; }));
                // the file api.js wrote, in the source's list (on macOS the file watcher tells it later)
                CHECK(waitFor([&] { return rowByName(p->view(), p->view()->rootIndex(), "made.txt").isValid(); }));
                err.clear();
                CHECK(Scripting::runCode(l, R"(
                    if (!window.isDual) throw new Error("isDual");
                    const d = window.dest, s = window.source;
                    if (!d || d.path !== args.folder) throw new Error("dest " + d);
                    window.select(["made.txt"]);
                    if (d.select(["one.txt", args.zwei]) !== 2) throw new Error("dest select");
                    const theirs = d.selected, mine = window.selected;
                    if (theirs.length !== 2 || mine.length !== 1 || !mine[0].endsWith("made.txt")) throw new Error("sides " + theirs + " / " + mine);
                    if (s.selected.length !== 1 || s.focused !== window.focused) throw new Error("source side");
                    if (!d.focused.endsWith("one.txt")) throw new Error("dest focused " + d.focused);
                    if (!window.isDir(d)) throw new Error("a side as a path");   // stands for its folder
                )", {{"folder", QDir::toNativeSeparators(QDir::cleanPath(R + "/js"))}, {"zwei", R + "/js/zwei.txt"}},
                                         &err, "dual.js", true));
                CHECK(err.isEmpty());
                if (!err.isEmpty()) std::printf("%s\n", qPrintable(err));
                CHECK(l->source() == p && other->selectedPaths().size() == 2);
            }
            l->setDual(false);
            settle(50);
            CHECK(Scripting::runCode(l, "if (window.isDual) throw new Error('still dual');", {}, &err, "one.js", true));
            // one pane: the destination is another window, or none (null)
            CHECK(Scripting::runCode(l, "const d = window.dest; if (d !== null && typeof d.path !== 'string') throw new Error('dest');",
                                     {}, &err, "none.js", true));
        }
        // commands from scripts, navigation, batch rename
        CHECK(Scripting::runCode(l, R"(
            if (!window.goTo(args.target)) throw new Error("goTo");
            if (window.run("no.such.command")) throw new Error("run unknown");
        )", {{"target", QDir::cleanPath(R + "/js/sub")}}, &err, "nav.js", true));
        CHECK(p->path() == QDir::cleanPath(R + "/js/sub"));
        touch(R + "/js/sub/a.log");
        err.clear();
        CHECK(Scripting::runCode(l, R"(window.batchRename([args.f], {pattern: "[N]-renamed.[E]", case: "upper"});)",
                                 {{"f", R + "/js/sub/a.log"}}, &err, "rn.js", true));
        CHECK(QFileInfo::exists(R + "/js/sub/A-RENAMED.log"));
        // errors come back with file and line
        err.clear();
        CHECK(!Scripting::runCode(l, "let x = 1;\nnosuchthing();", {}, &err, "bad.js", true));
        CHECK(err.contains("bad.js") && err.contains("line 2") && err.contains("nosuchthing"));
        // script output goes to Tools > Log, Output: console.*, window.output(), the script's name first
        {
            Messages::clear();
            CHECK(Scripting::runCode(l, "console.log('plain', 42);\nconsole.warn('careful');\nconsole.error('broken');\n"
                                        "window.output('a report line');\nwindow.output('half done', 'warning');\n"
                                        "window.output('failed', 'error');\nconsole.info('info too');",
                                     {}, &err, "talk.js", true));
            QCoreApplication::processEvents();
            const QList<Messages::Line> ls = Messages::lines();
            auto has = [&](const QString& text, Messages::Level lv) {
                for (const Messages::Line& m : ls) if (m.text == text && m.level == lv) return true;
                std::printf("missing output line: %s\n", qPrintable(text));
                return false;
            };
            CHECK(ls.size() == 9);   // with "started" and "finished after ... s"
            CHECK(has("talk.js: plain 42", Messages::Level::Info));
            CHECK(has("talk.js, line 2: careful", Messages::Level::Warning));
            CHECK(has("talk.js, line 3: broken", Messages::Level::Error));
            CHECK(has("talk.js: a report line", Messages::Level::Info));
            CHECK(has("talk.js: half done", Messages::Level::Warning));
            CHECK(has("talk.js: failed", Messages::Level::Error));
            CHECK(has("talk.js: info too", Messages::Level::Info));
            CHECK(ls.first().text == "talk.js: started" && ls.at(1).text == "talk.js: plain 42");   // in the order written
            CHECK(ls.last().text.startsWith("talk.js: finished after ") && ls.last().text.endsWith(" s"));
            // the program's own warnings stay out (only the scripts' "js" category is caught)
            qWarning("not a script line");
            CHECK(Messages::lines().size() == 9);
            // a script run by a script: each line carries its own script's name
            { QFile f(R + "/inner.js"); CHECK(f.open(QIODevice::WriteOnly)); f.write("console.log('from inside');"); }
            CHECK(Scripting::runCode(l, QString("console.log('outer');\nwindow.run('script.run', {file: '%1'});").arg(R + "/inner.js"),
                                     {}, &err, "outer.js", true));
            CHECK(waitFor([] { return Messages::lines().size() == 15 && Scripting::runningCount() == 0; }));   // the inner one runs on its own
            QStringList texts;
            for (const Messages::Line& m : Messages::lines()) texts << m.text;
            CHECK(texts.indexOf("outer.js: started") >= 0 && texts.indexOf("outer.js: outer") > texts.indexOf("outer.js: started"));
            CHECK(texts.indexOf("inner.js: from inside") > texts.indexOf("outer.js: outer")
                  && texts.indexOf("inner.js: started") < texts.indexOf("inner.js: from inside"));
            // showOutput() opens the Log window on Output, clearOutput() empties it
            CHECK(Scripting::runCode(l, "window.showOutput();", {}, &err, "show.js", true));
            QCoreApplication::processEvents();
            FileLogWindow* lw = FileLogWindow::showWindow();
            CHECK(lw->tabs()->currentIndex() == FileLogWindow::Output && lw->output()->toPlainText().contains("inner.js: from inside"));
            CHECK(Scripting::runCode(l, "window.clearOutput(); window.output('fresh');", {}, &err, "clear.js", true));
            QCoreApplication::processEvents();
            CHECK(Messages::lines().size() == 2 && Messages::lines().first().text == "clear.js: fresh");   // + "finished after"
            CHECK(lw->output()->toPlainText().contains("clear.js: fresh"));
            lw->close();
            QCoreApplication::processEvents();
            Messages::clear();
        }
        // a script runs in a thread of its own: the GUI goes on meanwhile
        {
            int ticks = 0;
            QTimer tick;
            QObject::connect(&tick, &QTimer::timeout, [&] { ++ticks; });
            tick.start(10);
            CHECK(Scripting::runCode(l, "const t = Date.now(); while (Date.now() - t < 600) {}\nwindow.message('busy done');",
                                     {}, &err, "busy.js", true));
            CHECK(ticks >= 15);
            CHECK(l->findChild<QStatusBar*>("windowStatus")->currentMessage() == "busy done");   // asked the GUI thread
        }
        // no time limit: Stop Scripts (Settings) ends an endless loop, with a line in the log and no error
        {
            QElapsedTimer t; t.start();
            err.clear();
            Messages::clear();
            QTimer::singleShot(1500, l, [l] {
                CHECK(Scripting::runningCount() == 1);
                l->runCommand("script.stop", {});
            });
            CHECK(!Scripting::runCode(l, "while (true) {}", {}, &err, "loop.js", true));
            CHECK(t.elapsed() >= 1400 && t.elapsed() < 5000 && err.startsWith("loop.js: stopped after "));
            CHECK(l->findChild<QStatusBar*>("windowStatus")->currentMessage() == "1 script(s) stopped");
            bool logged = false, errorLine = false;
            for (const Messages::Line& m : Messages::lines()) {
                logged = logged || (m.text.startsWith("loop.js: stopped after ") && m.level == Messages::Level::Warning);
                errorLine = errorLine || m.level == Messages::Level::Error;
            }
            CHECK(logged && !errorLine);
            l->runCommand("script.stop", {});
            CHECK(l->findChild<QStatusBar*>("windowStatus")->currentMessage() == "No script is running");
            CHECK(CommandRegistry::instance().find("script.stop") && CommandRegistry::instance().find("script.stop")->text == "Stop Scripts");
        }
#ifndef Q_OS_WIN
        CHECK(Scripting::runCode(l, R"(
            const r = window.execWait("/bin/sh", ["-c", "echo hi; exit 3"]);
            if (r.exitCode !== 3 || r.stdout.trim() !== "hi") throw new Error(JSON.stringify(r));
        )", {}, &err, "exec.js", true));
#endif
        // script files become commands; the example is created on first start
        Scripting::setQuiet(true);
        QDir(Scripting::scriptsDir()).removeRecursively();
        Scripting::registerCommands();
        CHECK(QFileInfo::exists(Scripting::scriptsDir() + "/hello.js"));
        CHECK(CommandRegistry::instance().find("script.hello") && CommandRegistry::instance().find("script.hello")->text == "Hello Script");
        { QFile f(Scripting::scriptsDir() + "/make-note.js"); CHECK(f.open(QIODevice::WriteOnly));
          f.write("// @name Make a Note\n// @icon document-new\nwindow.writeText(args.file || 'note.txt', 'from ' + window.source.path);\n"); }
        CHECK(!CommandRegistry::instance().find("script.make-note"));
        l->runCommand("settings.reloadScripts", {});
        const Command* mk = CommandRegistry::instance().find("script.make-note");
        CHECK(mk && mk->text == "Make a Note" && mk->iconName == "document-new");
        CHECK(CommandRegistry::category("script.make-note") == "Scripts");
        p->goTo(R + "/js");
        l->runCommand("script.make-note", {{"file", "n2.txt"}});   // returns at once; the script runs on its own
        CHECK(waitFor([&] { return QFileInfo::exists(R + "/js/n2.txt") && Scripting::runningCount() == 0; }));
        l->runCommand("script.run", {{"file", "make-note"}});   // by name too
        CHECK(waitFor([&] { return QFileInfo::exists(R + "/js/note.txt") && Scripting::runningCount() == 0; }));
        QFile::remove(Scripting::scriptsDir() + "/make-note.js");
        l->runCommand("settings.reloadScripts", {});
        CHECK(!CommandRegistry::instance().find("script.make-note"));
        Scripting::setQuiet(false);
        l->close();
        settle(50);
    } else {
        std::printf("(scripting not built: Qt Qml missing)\n");
    }


    // ------------------------------------------------------------ 20. named window layouts
    {
        QDir(Layouts::folder()).removeRecursively();
        QFile::remove(ToolbarBuilder::userConfigPath());
        QDir().mkpath(R + "/lay/a");
        QDir().mkpath(R + "/lay/b");
        Window* l = Window::openNew(R + "/lay");
        l->resize(700, 500);
        settle(50);
        FilePane* p = l->source();
        DisplayConfig d = DisplayConfig::defaults();
        d.columns = {{"name", 250}, {"ext", 60}, {"size", 90}};
        d.sortColumn = "size";
        d.sortDescending = true;
        p->applyDisplay(d);
        l->findChild<QToolBar*>("buttons")->hide();
        l->setDual(true);
        l->newTab(R + "/lay/a");
        l->tabs()->setCurrentIndex(0);
        CHECK(Layouts::names() == QStringList{"Default"});   // none yet: Default holds the current settings
        CHECK(Layouts::hasSettings("Default") && Layouts::get("Default").isEmpty());
        CHECK(QFileInfo::exists(Layouts::folder() + "/Default/setup.json"));
        settle(50);   // dual panes, columns and hidden toolbars change the window's minimum size
        l->resize(qMax(700, l->minimumSizeHint().width()), 500);   // 700 wide where that allows it (not on Windows)
        settle(50);
        const int W = l->width();
        CHECK(W >= 700 && l->height() == 500);
        // per tab its view and focused item (by row), per window the find fields: kept for screenshots
        p->setViewMode("thumbnails");
        p->setThumbnailSize(160);   // its zoom
        p->setFontSize(13);
        p->selectRow(1);
        settle(50);
        CHECK(p->currentRow() == 1);
        l->findPanel()->setPattern("*.lay", "needle");
        CHECK(Layouts::save("Work", Layouts::capture(l, false)));
        CHECK(Layouts::save("With Folders", Layouts::capture(l, true)));
        CHECK(Layouts::names() == (QStringList{"Default", "With Folders", "Work"}));
        // one folder per layout: layout.json and copies of the settings files
        CHECK(QFileInfo::exists(Layouts::folder() + "/Work/layout.json"));
        CHECK(QFileInfo::exists(Layouts::folder() + "/Work/setup.json"));
        CHECK(QFileInfo::exists(Layouts::folder() + "/Work/toolbar_menus.json"));
        CHECK(!QFileInfo::exists(Layouts::folder() + "/Work/servers.json"));
        CHECK(!Layouts::save("a/b", Layouts::capture(l, false)) && !Layouts::save(".hidden", Layouts::capture(l, false)));
        CHECK(Layouts::current() == "With Folders");   // the one saved last is in use
        CHECK(QFileInfo::exists(ToolbarBuilder::currentLayoutFile()));
        const QJsonObject w = Layouts::get("Work");
        CHECK(w["size"][0].toInt() == W && w["size"][1].toInt() == 500 && w["toolbars"]["buttons"] == false && w["toolbars"]["menus"] == true);
        CHECK(w["columns"].toArray().size() == 3 && w["columns"][1]["id"] == "ext" && w["sort"]["column"] == "size" && w["dual"] == true);
        CHECK(!w.contains("tabs") && Layouts::get("With Folders")["tabs"].toArray().size() == 2);
        CHECK(w["find"]["names"] == "*.lay" && w["find"]["text"] == "needle" && !w["find"].toObject().contains("history"));
        const QJsonObject savedTab = Layouts::get("With Folders")["tabs"][0].toObject();
        CHECK(savedTab["view"]["mode"] == "thumbnails" && savedTab["view"]["thumbnailSize"] == 160 && savedTab["view"]["fontSize"] == 13);
        CHECK(savedTab["current"] == 1);

        // change everything, then load it again
        l->resize(W + 200, 650);
        l->findChild<QToolBar*>("buttons")->show();
        l->setDual(false);
        p = l->source();
        p->applyDisplay(DisplayConfig::defaults());
        CHECK(visibleColumns(p->view()).first() == "name" && visibleColumns(p->view()).value(1) == "size");
        CHECK(Layouts::load(l, "Work"));
        settle(50);
        CHECK(l->width() == W && l->height() == 500);
        CHECK(l->findChild<QToolBar*>("buttons")->isHidden() && !l->findChild<QToolBar*>("menus")->isHidden());
        CHECK(l->isDual());
        for (FolderTab* ft : l->allTabs())   // every pane of every tab gets the columns, both sides
            for (FilePane* fp : {ft->pane()}) {
                CHECK(visibleColumns(fp->view()) == (QStringList{"name", "ext", "size"}));
                CHECK(fp->view()->header()->sortIndicatorSection() == DisplayConfig::Size);
            }
        CHECK(l->tabs()->count() == 2);   // without folders the tabs stay
        // with folders: the saved tabs replace the open ones
        l->newTab(R + "/lay/b");
        CHECK(l->tabs()->count() == 3);
        l->findPanel()->setPattern("*.other", {});
        CHECK(Layouts::load(l, "With Folders"));
        settle(50);
        CHECK(l->tabs()->count() == 2);
        CHECK(l->findPanel()->fields()["names"] == "*.lay" && l->findPanel()->fields()["text"] == "needle");
        {
            FilePane* first = qobject_cast<FolderTab*>(l->tabs()->widget(0))->pane();
            for (int i = 0; i < 40 && first->currentRow() != 1; ++i) settle(50);   // the folder is read anew
            CHECK(first->viewMode() == "thumbnails" && first->currentRow() == 1);
            CHECK(first->iconView()->thumbnailSize() == 160 && first->fontSize() == 13);
            FilePane* second = qobject_cast<FolderTab*>(l->tabs()->widget(1))->pane();
            CHECK(second->viewMode() == "details" && second->fontSize() != 13);   // its own view and zoom
        }
        CHECK(QDir::cleanPath(qobject_cast<FolderTab*>(l->tabs()->widget(1))->pane()->path()) == QDir::cleanPath(R + "/lay/a"));
        CHECK(l->isDual() && l->tabs(1)->count() == 1);
        // where a list is scrolled to: the item at its top and the pixels into it come back exactly, also in a
        // tab that is not shown after loading (it gets its place when it is shown)
        {
            QDir().mkpath(R + "/lay/many");
            for (int i = 0; i < 300; ++i) touch(R + QString("/lay/many/f%1.txt").arg(i, 3, 10, QChar('0')));
            l->newTab(R + "/lay/many");
            FilePane* m = l->source();
            m->setViewMode("details");
            QTreeView* v = m->view();
            CHECK(waitFor([v] { return v->model()->rowCount(v->rootIndex()) == 300; }));
            settle(50);
            const bool perPixel = v->verticalScrollMode() == QAbstractItemView::ScrollPerPixel;
            v->selectionModel()->setCurrentIndex(v->model()->index(125, 0, v->rootIndex()),
                                                 QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            v->scrollTo(v->model()->index(120, 0, v->rootIndex()), QAbstractItemView::PositionAtTop);
            if (perPixel) v->verticalScrollBar()->setValue(v->verticalScrollBar()->value() + 5);
            int off = -1;
            CHECK(m->topRow(&off) == 120 && off == (perPixel ? 5 : 0));
            const int last = l->tabs()->count() - 1;
            l->tabs()->setCurrentIndex(0);   // saved while not shown: its place is still known
            int hiddenOff = -1;
            CHECK(m->topRow(&hiddenOff) == 120 && hiddenOff == off);
            CHECK(Layouts::save("Scrolled", Layouts::capture(l, true)));
            const QJsonObject saved = Layouts::get("Scrolled")["tabs"].toArray().last().toObject();
            CHECK(saved["top"] == 120 && saved["current"] == 125 && saved["topOffset"].toInt() == off);
            CHECK(Layouts::load(l, "Scrolled"));
            CHECK(l->tabs()->count() == last + 1 && l->tabs()->currentIndex() == 0);
            FilePane* back = qobject_cast<FolderTab*>(l->tabs()->widget(last))->pane();
            settle(300);
            int pendingOff = -1;
            CHECK(back->topRow(&pendingOff) == 120 && pendingOff == off);   // not shown yet: as asked for
            l->tabs()->setCurrentIndex(last);
            QTreeView* bv = back->view();
            CHECK(waitFor([bv, off] {
                const QModelIndex top = bv->model()->index(120, 0, bv->rootIndex());
                return top.isValid() && bv->visualRect(top).top() == -off;
            }));
            int shownOff = -1;
            CHECK(back->topRow(&shownOff) == 120 && shownOff == off && back->currentRow() == 125);
            CHECK(Layouts::load(l, "With Folders") && Layouts::remove("Scrolled"));
            settle(50);
        }
        // into a new window
        const int before = int(Window::all().size());
        CHECK(Layouts::load(l, "Work", true));
        CHECK(int(Window::all().size()) == before + 1);
        Window* l2 = Window::all().last();
        settle(50);
        CHECK(l2 != l && l2->width() == W && l2->findChild<QToolBar*>("buttons")->isHidden());
        l2->close();
        // commands with a name
        l->runCommand("window.saveLayout", {{"name", "Quick"}});
        CHECK(Layouts::names().contains("Quick"));
        l->resize(W + 100, 600);
        l->runCommand("window.loadLayout", {{"name", "Quick"}});
        CHECK(l->width() == W);
        CHECK(!Layouts::load(l, "Nope"));
        // rename / delete / dialog
        CHECK(Layouts::rename("Quick", "Fast") && Layouts::names().contains("Fast") && !Layouts::names().contains("Quick"));
        CHECK(!Layouts::rename("Fast", "Work"));   // taken
        auto& dlg = *new LayoutsDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        CHECK(dlg.list()->count() == 4 && dlg.list()->currentRow() == 0);
        CHECK(Layouts::current() == "Fast");   // saved last, kept in use through the rename
        CHECK(!Layouts::remove("Fast") && !Layouts::removeProblem("Fast").isEmpty());   // in use
        CHECK(!Layouts::remove("Default") && !Layouts::rename("Default", "X"));
        CHECK(Layouts::load(l, "Work") && Layouts::current() == "Work");
        CHECK(Layouts::remove("Fast") && !Layouts::names().contains("Fast"));
        auto& sd = *new SaveLayoutDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        auto* nameBox = sd.findChild<QComboBox*>("layoutName");
        CHECK(nameBox && nameBox->count() == 3 && sd.name().isEmpty());
        auto* saveBtn = sd.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Save);
        nameBox->setCurrentText("a:b");
        CHECK(!saveBtn->isEnabled());
        nameBox->setCurrentText("  Photos ");
        CHECK(sd.name() == "Photos" && !sd.withTabs() && saveBtn->isEnabled());
        // rename keeps the folder, also a change of case
        CHECK(Layouts::rename("Work", "work") && Layouts::names().contains("work") && QFileInfo::exists(Layouts::folder() + "/work/layout.json"));
        CHECK(Layouts::current() == "work");   // the one in use follows
        CHECK(Layouts::rename("work", "Work"));
        // layouts.json of the previous version: one folder per layout, the file kept as .bak
        QDir(Layouts::folder()).removeRecursively();
        {
            QFile f(Layouts::legacyFile());
            CHECK(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(QJsonObject{{"layouts", QJsonObject{{"Old", QJsonObject{{"dual", true}}}, {"A/B", QJsonObject{{"dual", false}}}}}}).toJson());
        }
        CHECK(Layouts::names() == (QStringList{"A_B", "Default", "Old"}));
        CHECK(Layouts::get("Old")["dual"] == true && !Layouts::hasSettings("Old"));
        CHECK(!QFileInfo::exists(Layouts::legacyFile()) && QFileInfo::exists(Layouts::legacyFile() + ".bak"));
        QFile::remove(Layouts::legacyFile() + ".bak");
        l->close();
        settle(50);
        QDir(Layouts::folder()).removeRecursively();
        QFile::remove(ToolbarBuilder::currentLayoutFile());
    }

    // ------------------------------------------------------------ 21. view modes and thumbnails
    {
        const QString V = R + "/views";
        QDir().mkpath(V + "/sub");
        for (int i = 0; i < 6; ++i) {
            QImage img(400, 200 + i * 10, QImage::Format_RGB32);
            img.fill(QColor::fromHsv(i * 50, 200, 200));
            CHECK(img.save(V + QStringLiteral("/pic%1.png").arg(i)));
        }
        QImage big(3000, 2000, QImage::Format_RGB32);
        big.fill(Qt::darkGreen);
        CHECK(big.save(V + "/big.jpg", "JPG"));
        { QFile f(V + "/notes.txt"); CHECK(f.open(QIODevice::WriteOnly)); f.write("x"); }
        CHECK(Thumbnailer::isImageFile("a.PNG") && Thumbnailer::isImageFile("b.jpg") && !Thumbnailer::isImageFile("c.txt"));
        const QImage t = Thumbnailer::makeDefault(V + "/big.jpg", 128);
        CHECK(t.width() == 128 && t.height() == 85);   // aspect ratio kept
        CHECK(Thumbnailer::makeDefault(V + "/notes.txt", 128).isNull());
        CHECK(Thumbnailer::makeDefault(V + "/pic0.png", 1000).size() == QSize(400, 200));   // never blown up

        Window* l = Window::openNew(V);
        l->resize(900, 600);
        settle(300);
        FilePane* p = l->source();
        CHECK(p->viewMode() == "details" && p->currentView() == p->view());
        l->runCommand("view.thumbnails", {});
        CHECK(p->viewMode() == "thumbnails" && p->currentView() == p->iconView() && p->iconView()->isVisible());
        CHECK(p->iconView()->mode() == FileIconView::Thumbnails && p->iconView()->iconSize() == QSize(128, 128));
        CHECK(p->iconView()->rootIndex() == p->view()->rootIndex());
        CHECK(p->iconView()->model()->rowCount(p->iconView()->rootIndex()) == 9);
        settle(200);
        {   // the checked menu entry and the status bar follow
            bool checked = false;
            for (QAction* a : l->findChildren<QAction*>())
                if (a->property("commandId").toString() == "view.thumbnails") checked |= a->isChecked();
            CHECK(checked);
            CHECK(l->statusInfo().viewMode == "Thumbnails");
        }
        // previews are made in the background, then painted
        p->iconView()->viewport()->grab();
        QElapsedTimer timer;
        timer.start();
        while (p->iconView()->thumbnailer()->isPending() && timer.elapsed() < 10000) settle(30);
        CHECK(!p->iconView()->thumbnailer()->isPending());
        int previews = 0;
        const QAbstractItemModel* m = p->iconView()->model();
        for (int i = 0; i < m->rowCount(p->iconView()->rootIndex()); ++i) {
            const QModelIndex idx = m->index(i, 0, p->iconView()->rootIndex());
            const auto info = p->iconView()->itemInfo(idx);
            if (info.second.isEmpty()) { CHECK(info.first.endsWith("/sub")); continue; }   // folders: no preview
            if (!p->iconView()->thumbnailer()->get(info.first, info.second, 128).isNull()) ++previews;
        }
        CHECK(previews == 7);   // 6 png + the jpg; the text file keeps its icon
        // the selection is shared: select in the thumbnails, the pane (and every command) sees it
        const QModelIndex firstPic = [&] {
            for (int i = 0; i < m->rowCount(p->iconView()->rootIndex()); ++i)
                if (m->index(i, 0, p->iconView()->rootIndex()).data().toString() == "pic3.png") return m->index(i, 0, p->iconView()->rootIndex());
            return QModelIndex();
        }();
        CHECK(firstPic.isValid());
        const QRect r = p->iconView()->visualRect(firstPic);
        QTest::mouseClick(p->iconView()->viewport(), Qt::LeftButton, {}, r.center());
        CHECK(p->selectedPaths() == QStringList{V + "/pic3.png"});
        CHECK(p->currentItemPath() == V + "/pic3.png");
        // Ctrl+wheel: bigger previews
        QWheelEvent wheel(QPointF(10, 10), p->iconView()->viewport()->mapToGlobal(QPointF(10, 10)), QPoint(), QPoint(0, 120),
                          Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(p->iconView()->viewport(), &wheel);
        CHECK(p->iconView()->thumbnailSize() == 144 && p->display().thumbnailSize == 144);
        // a double-click on a folder opens it in every mode
        l->runCommand("view.list", {});
        CHECK(p->iconView()->mode() == FileIconView::List && p->iconView()->flow() == QListView::TopToBottom);
        l->runCommand("view.smallIcons", {});
        CHECK(p->viewMode() == "icons" && p->iconView()->flow() == QListView::LeftToRight);
        settle(100);   // the icon layout is done in batches
        QModelIndex sub;
        for (int i = 0; i < m->rowCount(p->iconView()->rootIndex()); ++i)
            if (m->index(i, 0, p->iconView()->rootIndex()).data().toString() == "sub") sub = m->index(i, 0, p->iconView()->rootIndex());
        CHECK(sub.isValid());
        QTest::mouseClick(p->iconView()->viewport(), Qt::LeftButton, {}, p->iconView()->visualRect(sub).center());
        QTest::mouseDClick(p->iconView()->viewport(), Qt::LeftButton, {}, p->iconView()->visualRect(sub).center());
        settle(50);
        CHECK(QDir::cleanPath(p->path()) == QDir::cleanPath(V + "/sub"));
        CHECK(p->iconView()->rootIndex() == p->view()->rootIndex());
        p->goUp();
        settle(100);
        // keys still work in the icon views (Backspace = parent, the filter key opens the filter bar)
        p->iconView()->setFocus();
        QTest::keyClick(p->iconView(), Qt::Key_Asterisk, {}, -1);
        CHECK(p->filterBarVisible());
        p->closeFilterBar();
        // layouts keep the mode
        CHECK(Layouts::save("Pics", Layouts::capture(l, false)));
        CHECK(Layouts::get("Pics")["view"].toObject()["mode"] == "icons");
        l->runCommand("view.details", {});
        CHECK(p->viewMode() == "details" && p->currentView() == p->view());
        CHECK(Layouts::load(l, "Pics"));
        CHECK(p->viewMode() == "icons");
        l->runCommand("view.mode", {{"mode", "thumbnails"}, {"size", 96}});
        CHECK(p->viewMode() == "thumbnails" && p->iconView()->iconSize() == QSize(96, 96));
        // the default for new panes comes from the preferences
        DisplayConfig d = DisplayConfig::defaults();
        CHECK(d.viewMode == "details" && d.thumbnailSize == 128);
        d.viewMode = "thumbnails";
        d.thumbnailSize = 200;
        const DisplayConfig back = DisplayConfig::fromJson(d.toJson());
        CHECK(back.viewMode == "thumbnails" && back.thumbnailSize == 200 && back == d);
        CHECK(DisplayConfig::fromJson(QJsonObject{{"view", QJsonObject{{"mode", "bogus"}, {"thumbnailSize", 9999}}}}).viewMode == "details");
        CHECK(DisplayConfig::fromJson(QJsonObject{{"view", QJsonObject{{"thumbnailSize", 9999}}}}).thumbnailSize == 512);
        FilePane fresh(V);
        fresh.applyDisplay(back, /*applyRecursiveDefault=*/true);
        CHECK(fresh.viewMode() == "thumbnails" && fresh.iconView()->thumbnailSize() == 200);
        auto& prefs = *new PreferencesDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        prefs.showPage("views");
        CHECK(prefs.findChild<QComboBox*>("viewDefault") && prefs.findChild<QSpinBox*>("thumbnailSize"));
        QDir(Layouts::folder()).removeRecursively();
        l->close();
        settle(50);
    }

    // ------------------------------------------------------------ 22. menu bar: hover / arrow keys open the next menu
    {
        Window* l = Window::openNew(R);
        l->resize(900, 600);
        settle(100);
        QToolBar* bar = l->findChild<QToolBar*>("menus");
        CHECK(bar);
        auto button = [&](const QString& label) -> QToolButton* {
            for (QToolButton* b : bar->findChildren<QToolButton*>())
                if (b->text() == label && b->menu()) return b;
            return nullptr;
        };
        QToolButton* file = button("File");
        QToolButton* edit = button("Edit");
        QToolButton* tools = button("Network");   // the menu right of Edit (config v28)
        CHECK(file && edit && tools);
        QStringList opened;   // which menus were shown, in order
        for (QToolButton* b : bar->findChildren<QToolButton*>())
            if (b->menu()) QObject::connect(b->menu(), &QMenu::aboutToShow, b, [&opened, b] { opened << b->text(); });
        auto moveTo = [](QMenu* m, QWidget* over) {
            const QPoint g = over->mapToGlobal(over->rect().center());
            QMouseEvent mv(QEvent::MouseMove, m->mapFromGlobal(g), g, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(m, &mv);
        };
        // the steps run inside the menus' own event loops
        QTimer::singleShot(100, [&] {
            CHECK(file->menu()->isVisible());
            moveTo(file->menu(), file->menu());      // inside the open menu: nothing happens
            moveTo(file->menu(), edit);              // onto "Edit": that menu opens
            QTimer::singleShot(150, [&] {
                CHECK(edit->menu()->isVisible() && !file->menu()->isVisible());
                QTest::keyClick(edit->menu(), Qt::Key_Right);   // the next one with the keyboard
                QTimer::singleShot(150, [&] {
                    CHECK(tools->menu()->isVisible() && tools->menu()->activeAction() != nullptr);
                    QTest::keyClick(tools->menu(), Qt::Key_Left);
                    QTimer::singleShot(150, [&] {
                        CHECK(edit->menu()->isVisible());
                        // switched off in the preferences: hovering does nothing, the keys still work
                        MenuHover::setEnabled(false);
                        moveTo(edit->menu(), file);
                        QTimer::singleShot(150, [&] {
                            CHECK(edit->menu()->isVisible() && !file->menu()->isVisible());
                            edit->menu()->hide();
                        });
                    });
                });
            });
        });
        file->showMenu();
        settle(1000);
        CHECK(opened.mid(0, 4) == (QStringList{"File", "Edit", "Network", "Edit"}));
        CHECK(!file->menu()->isVisible() && !edit->menu()->isVisible() && !tools->menu()->isVisible());
        MenuHover::setEnabled(true);
        // the preference
        DisplayConfig d = DisplayConfig::defaults();
        CHECK(d.openMenusOnHover);
        d.openMenusOnHover = false;
        CHECK(!DisplayConfig::fromJson(d.toJson()).openMenusOnHover && !(DisplayConfig::fromJson(d.toJson()) == DisplayConfig::defaults()));
        auto& prefs = *new PreferencesDialog(l);   // owned by the window, deleted when it closes (a stack object would be freed twice)
        auto* box = prefs.findChild<QCheckBox*>("menuHover");
        CHECK(box && box->isChecked());
        box->setChecked(false);
        CHECK(prefs.apply() && !MenuHover::enabled() && !DisplayConfig::load().openMenusOnHover);
        box->setChecked(true);
        CHECK(prefs.apply() && MenuHover::enabled());
        l->close();
        settle(50);
        QFile::remove(ToolbarBuilder::userConfigPath());
    }

    // ------------------------------------------------------------ icons: a picture file per button, icon themes
    {
        auto solid = [](const QColor& c, int size = 16) { QImage i(size, size, QImage::Format_ARGB32); i.fill(c); return i; };
        auto readAll = [](const QString& f) { QFile x(f); return x.open(QIODevice::ReadOnly) ? QString::fromUtf8(x.readAll()) : QString(); };
        auto colorOf = [](const QIcon& icon) { return icon.isNull() ? QColor() : QColor(icon.pixmap(16, 16).toImage().pixel(8, 8)); };
        CHECK(Icons::isFile("C:/x/a.png") && Icons::isFile("icons/a.ico") && Icons::isFile("a.svg"));
        CHECK(!Icons::isFile("edit-copy") && !Icons::isFile("builtin:filter") && !Icons::isFile(""));
        const QString cfg = ToolbarBuilder::configDir();
        QDir().mkpath(cfg + "/icons");
        QDir().mkpath(R + "/pics");
        CHECK(solid(Qt::red).save(R + "/pics/red.png"));
        CHECK(solid(Qt::yellow).save(cfg + "/icons/yellow.png"));
        // an .ico with two sizes is read with both
        {
            QImageWriter w(R + "/pics/two.ico", "ico");
            CHECK(w.canWrite() && w.write(solid(Qt::magenta, 16)));
        }
        const QIcon ico = Icons::loadFile(R + "/pics/two.ico");
        CHECK(!ico.isNull() && colorOf(ico) == QColor(Qt::magenta));
        CHECK(Icons::storedName(cfg + "/icons/yellow.png") == "icons/yellow.png");   // inside the config folder: relative
        CHECK(Icons::storedName(R + "/pics/red.png") == R + "/pics/red.png");
        CHECK(Icons::resolveFile("icons/yellow.png") == QFileInfo(cfg + "/icons/yellow.png").absoluteFilePath());
        CHECK(Icons::resolveFile("icons/missing.png").isEmpty());
        CHECK(colorOf(Icons::get(R + "/pics/red.png")) == QColor(Qt::red));
        CHECK(Icons::get(R + "/pics/missing.png").isNull());

        // themes: <icon folder>/<theme>/<name>.png, then loose files in the icon folder, then the system
        const QString blue = Icons::createTheme("Blue");
        CHECK(blue == cfg + "/icons/Blue" && QFile::exists(blue + "/names.txt"));
        CHECK(readAll(blue + "/names.txt").contains("edit-copy") && readAll(blue + "/names.txt").contains("builtin-filter"));
        CHECK(Icons::themes().contains("Blue"));
        CHECK(solid(Qt::blue).save(blue + "/edit-copy.png"));
        CHECK(solid(Qt::blue).save(blue + "/builtin-filter.png"));
        CHECK(solid(Qt::green).save(cfg + "/icons/go-up.png"));
        Icons::setTheme("Blue");
        CHECK(colorOf(Icons::get("edit-copy")) == QColor(Qt::blue));
        CHECK(colorOf(Icons::get("builtin:filter")) == QColor(Qt::blue));
        CHECK(colorOf(Icons::get("go-up")) == QColor(Qt::green));     // not in the theme: the loose file
        CHECK(colorOf(Icons::get(R + "/pics/red.png")) == QColor(Qt::red));   // a file always wins
        Icons::setTheme(QString());
        CHECK(colorOf(Icons::get("edit-copy")) != QColor(Qt::blue));

        // on the toolbars: a button with its own file, one with a missing file, a menu with an icon
        QFile::remove(ToolbarBuilder::userConfigPath());
        QJsonObject cfgObj = ToolbarBuilder::defaultConfig();
        QJsonArray bars = cfgObj["toolbars"].toArray();
        int bi = -1;
        for (int i = 0; i < bars.size(); ++i) if (bars[i].toObject()["id"] == "buttons") bi = i;
        CHECK(bi >= 0);
        QJsonObject bar = bars[bi].toObject();
        QJsonArray items = bar["items"].toArray();
        items.insert(0, QJsonObject{{"command", "file.copy"}, {"icon", QDir::toNativeSeparators(R + "/pics/red.png")}});
        items.insert(1, QJsonObject{{"command", "edit.selectAll"}, {"icon", "icons/yellow.png"}});
        items.insert(2, QJsonObject{{"command", "file.delete"}, {"icon", R + "/pics/gone.png"}});
        items.insert(3, QJsonObject{{"type", "menu"}, {"label", "Mine"}, {"icon", R + "/pics/two.ico"},
                                    {"items", QJsonArray{QJsonObject{{"command", "nav.up"}}}}});
        bar["items"] = items;
        bars[bi] = bar;
        cfgObj["toolbars"] = bars;
        CHECK(ToolbarBuilder::saveUserConfig(cfgObj));
        Window* l = Window::openNew(R);
        QToolBar* tb = l->findChild<QToolBar*>("buttons");
        auto actionAt = [&](const QString& path) -> QAction* {
            for (QAction* a : tb->actions()) if (a->property("cfgPath") == path) return a;
            return nullptr;
        };
        CHECK(actionAt("0") && colorOf(actionAt("0")->icon()) == QColor(Qt::red));
        CHECK(actionAt("1") && colorOf(actionAt("1")->icon()) == QColor(Qt::yellow));
        CHECK(actionAt("2") && actionAt("2")->text() == "Move to Trash");   // missing file: the command's own icon
        CHECK(actionAt("2") && colorOf(actionAt("2")->icon()) != QColor(Qt::red));
        QToolButton* menuBtn = nullptr;
        for (QToolButton* b : tb->findChildren<QToolButton*>()) if (b->property("menuLabel") == "Mine") menuBtn = b;
        CHECK(menuBtn && colorOf(menuBtn->icon()) == QColor(Qt::magenta) && menuBtn->toolButtonStyle() == Qt::ToolButtonTextBesideIcon);

        // the editor shows the icon and warns about a missing file
        {
            ToolbarEditor ed(l);
            CHECK(ed.selectItem("buttons", "2"));
            auto* status = ed.findChild<QLabel*>("itemIconStatus");
            auto* edit = ed.findChild<QLineEdit*>("itemIcon");
            CHECK(status && status->text().contains("File not found"));
            CHECK(edit && edit->placeholderText().contains("edit-delete"));
            CHECK(ed.selectItem("buttons", "0"));
            CHECK(status->text().contains(QDir::toNativeSeparators(R + "/pics/red.png").toHtmlEscaped()));
            auto* preview = ed.findChild<QToolButton*>("itemIconPreview");
            CHECK(preview && QColor(preview->icon().pixmap(22, 22).toImage().pixel(11, 11)) == QColor(Qt::red));
            // the menu has an icon row too; Default takes the icon off again
            CHECK(ed.selectItem("buttons", "3"));
            CHECK(!ed.findChild<QWidget*>("itemIconBrowse")->isHidden() || ed.findChild<QWidget*>("itemIconBrowse")->isVisibleTo(&ed));
            CHECK(edit->text() == QDir::toNativeSeparators(R + "/pics/two.ico") || edit->text() == R + "/pics/two.ico");
            ed.findChild<QToolButton*>("itemIconClear")->click();
            CHECK(ed.save());
        }
        settle(50);
        tb = l->findChild<QToolBar*>("buttons");
        menuBtn = nullptr;
        for (QToolButton* b : tb->findChildren<QToolButton*>()) if (b->property("menuLabel") == "Mine") menuBtn = b;
        CHECK(menuBtn && menuBtn->icon().isNull() && menuBtn->toolButtonStyle() == Qt::ToolButtonTextOnly);

        // Preferences > General > Icons: the theme, kept in the config; every bar takes it at once
        {
            PreferencesDialog dlg;
            dlg.showPage("icons");
            auto* theme = dlg.findChild<QComboBox*>("iconTheme");
            CHECK(theme && theme->findData("Blue") >= 0 && theme->itemData(0).toString().isEmpty());
            theme->setCurrentIndex(theme->findData("Blue"));
            CHECK(!dlg.findChild<QLabel*>("iconThemePreview")->pixmap().isNull());
            dlg.apply();
        }
        CHECK(DisplayConfig::load().iconTheme == "Blue" && Icons::theme() == "Blue");
        settle(50);
        tb = l->findChild<QToolBar*>("buttons");
        QAction* copyBtn = nullptr;   // the default bar's own Copy button (no icon of its own)
        for (QAction* a : tb->actions()) if (a->property("commandId") == "file.copy" && a->property("cfgPath") != "0") copyBtn = a;
        if (copyBtn) CHECK(colorOf(copyBtn->icon()) == QColor(Qt::blue));
        QAction* own = nullptr;
        for (QAction* a : tb->actions()) if (a->property("cfgPath") == "0") own = a;
        CHECK(own && colorOf(own->icon()) == QColor(Qt::red));   // its own file still wins
        DisplayConfig back;
        back.iconTheme = "Blue";
        CHECK(DisplayConfig::fromJson(back.toJson()).iconTheme == "Blue");
        // back to the system icons
        {
            PreferencesDialog dlg;
            auto* theme = dlg.findChild<QComboBox*>("iconTheme");
            theme->setCurrentIndex(0);
            dlg.apply();
        }
        CHECK(Icons::theme().isEmpty());
        l->close();
        QFile::remove(ToolbarBuilder::userConfigPath());
        QDir(cfg + "/icons").removeRecursively();
    }

    // ------------------------------------------------------------ Get Folder Size
    {
        auto write = [](const QString& path, int bytes) {
            QDir().mkpath(QFileInfo(path).absolutePath());
            QFile f(path);
            if (f.open(QIODevice::WriteOnly)) f.write(QByteArray(bytes, 'x'));
        };
        const QString S = R + "/sizes";
        write(S + "/big/a.bin", 3000);
        write(S + "/big/deep/b.bin", 2000);
        write(S + "/big/deep/deeper/c.bin", 1000);
        write(S + "/big/.hidden", 10);
        QDir().mkpath(S + "/big/empty");
        write(S + "/small/x.bin", 100);
        write(S + "/file.bin", 50000);
#ifndef Q_OS_WIN
        QFile::link(S + "/big", S + "/small/loop");   // a link to a folder is not followed
#endif
        // the walk itself
        FolderSize::Result r = FolderSize::compute(S + "/big");
        CHECK(r.ok() && r.bytes == 6010 && r.files == 4 && r.dirs == 3);
        r = FolderSize::compute(S + "/small");
#ifndef Q_OS_WIN
        CHECK(r.ok() && r.bytes == 100 && r.files == 2 && r.dirs == 0);
#endif
        CHECK(!FolderSize::compute(S + "/file.bin").ok() && !FolderSize::compute(S + "/nothing").ok());
        CHECK(FolderSize::compute(S + "/big", [] { return true; }).cancelled);
        CHECK(FolderSize::summary(S + "/big", FolderSize::compute(S + "/big")).contains("4 file(s) and 3 folder(s)"));

        // the command: the selected folders, shown in the Size column, sorted by it, in the status bar
        Window* l = Window::openNew(S);
        l->resize(900, 600);
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 3; }));
        settle();
        const QPersistentModelIndex big = rowByName(v, v->rootIndex(), "big");
        const QPersistentModelIndex small = rowByName(v, v->rootIndex(), "small");
        auto sizeOf = [&](const QModelIndex& i, int col = DisplayConfig::Size) {
            return v->model()->index(i.row(), col, i.parent()).data().toString();
        };
        CHECK(sizeOf(big).isEmpty());   // nothing until asked
        v->selectionModel()->select(big, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        v->selectionModel()->select(small, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        v->selectionModel()->select(rowByName(v, v->rootIndex(), "file.bin"), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        QSignalSpy done(FolderSize::notifier(), &FolderSize::Notifier::finished);
        l->runCommand("file.getFolderSize", {});
        CHECK(waitFor([&] { return done.count() == 2; }));   // the file is left out
        settle(50);
        CHECK(FolderSize::cached(S + "/big") && FolderSize::cached(S + "/small") && !FolderSize::cached(S));
        CHECK(sizeOf(big) == FolderSize::sizeText(6010) && !sizeOf(small).isEmpty());
        CHECK(sizeOf(big, DisplayConfig::SizeBytes) == QLocale().toString(6010));
        CHECK(l->findChild<QStatusBar*>("windowStatus")->currentMessage().contains("2 folder(s)"));
        CHECK(p->stats().selBytes == 6010 + (FolderSize::cached(S + "/small") ? folderSizeOf(S + "/small") : 0) + 50000);
        // the "Size" column's format (Preferences > Columns): files and folder sizes alike, KB / MB and not
        // QFileSystemModel's KiB; "Size (bytes)" and "Size (KB)" keep theirs
        {
            const QPersistentModelIndex file = rowByName(v, v->rootIndex(), "file.bin");
            const QLocale loc;
            CHECK(sizeColumnFormat() == "auto");
            CHECK(sizeOf(file) == FolderSize::sizeText(50000) && !sizeOf(file).contains("KiB"));
            setSizeColumnFormat("bytes");
            CHECK(sizeOf(file) == loc.toString(50000) && sizeOf(big) == loc.toString(6010));
            CHECK(sizeOf(file, DisplayConfig::SizeKB) == loc.toString(49) + " KB");
            setSizeColumnFormat("kb");
            CHECK(sizeOf(file) == loc.toString(49) + " KB" && sizeOf(big) == loc.toString(6) + " KB");
            CHECK(sizeOf(file, DisplayConfig::SizeBytes) == loc.toString(50000));
            setSizeColumnFormat("bogus");
            CHECK(sizeColumnFormat() == "auto");
            // the setting: saved, read back, and the Preferences choice applies it
            DisplayConfig sf;
            CHECK(sf.sizeFormat == "auto");
            sf.sizeFormat = "bytes";
            CHECK(DisplayConfig::fromJson(sf.toJson()).sizeFormat == "bytes");
            CHECK(DisplayConfig::fromJson(QJsonObject{{"sizeFormat", "MiB"}}).sizeFormat == "auto");
            const DisplayConfig before = DisplayConfig::load();
            {
                PreferencesDialog dlg;
                dlg.showPage("columns");
                auto* combo = dlg.findChild<QComboBox*>("sizeFormat");
                CHECK(combo && combo->currentData().toString() == "auto");
                combo->setCurrentIndex(combo->findData("bytes"));
                dlg.apply();
            }
            CHECK(DisplayConfig::load().sizeFormat == "bytes" && sizeColumnFormat() == "bytes");
            CHECK(sizeOf(file) == loc.toString(50000));
            DisplayConfig::save(before);
            before.applyGlobal();
            CHECK(sizeColumnFormat() == "auto");
        }
        // sorting by size puts the bigger folder below the smaller one (folders still first)
        v->sortByColumn(DisplayConfig::Size, Qt::AscendingOrder);
        settle(50);
        CHECK(rowByName(v, v->rootIndex(), "small").row() < rowByName(v, v->rootIndex(), "big").row());
        v->sortByColumn(DisplayConfig::Size, Qt::DescendingOrder);
        settle(50);
        CHECK(rowByName(v, v->rootIndex(), "big").row() < rowByName(v, v->rootIndex(), "small").row());

        // no folder selected (a file is): every folder in the list, each with its size
        FolderSize::forgetContaining(S + "/big/x");
        FolderSize::forgetContaining(S + "/small/x");
        CHECK(!FolderSize::cached(S + "/big") && !FolderSize::cached(S + "/small"));
        CHECK(p->shownFolders().size() == 2);
        v->selectionModel()->select(rowByName(v, v->rootIndex(), "file.bin"), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        done.clear();
        l->runCommand("file.getFolderSize", {});
        CHECK(waitFor([&] { return done.count() == 2; }));
        settle(50);
        CHECK(FolderSize::cached(S + "/big") && FolderSize::cached(S + "/small") && !FolderSize::cached(S));
        CHECK(sizeOf(big) == FolderSize::sizeText(6010));
        CHECK(l->findChild<QStatusBar*>("windowStatus")->currentMessage().contains("2 folder(s)"));
        // a list with no folders in it: the folder shown, reported in the status bar
        v->selectionModel()->clearSelection();
        p->goTo(S + "/big/deep/deeper");   // only a file in it
        CHECK(waitFor([&] { return p->path() == QDir::cleanPath(S + "/big/deep/deeper") && v->model()->rowCount(v->rootIndex()) > 0; }));
        CHECK(p->shownFolders().isEmpty());
        FolderSize::forgetContaining(S + "/big/deep/deeper/x");
        done.clear();
        l->runCommand("file.getFolderSize", {});
        CHECK(waitFor([&] { return done.count() == 1; }));
        CHECK(FolderSize::cached(S + "/big/deep/deeper") && l->findChild<QStatusBar*>("windowStatus")->currentMessage().startsWith("deeper: "));
        p->goTo(S);
        CHECK(waitFor([&] { return p->path() == QDir::cleanPath(S) && v->model()->rowCount(v->rootIndex()) == 3; }));
        settle();
        // {"path": ...}
        done.clear();
        l->runCommand("file.getFolderSize", {{"path", S + "/big/deep"}});
        CHECK(waitFor([&] { return done.count() == 1; }));
        FolderSize::Result deep;
        CHECK(FolderSize::cached(S + "/big/deep", &deep) && deep.bytes == 3000 && deep.dirs == 1);
#ifdef Q_OS_WIN
        // a path typed the Windows way (C:\...\...) works the same
        FolderSize::forgetContaining(S + "/big/deep/x");
        CHECK(!FolderSize::cached(S + "/big/deep"));
        l->runCommand("file.getFolderSize", {{"path", QDir::toNativeSeparators(S + "/big/deep")}});
        CHECK(waitFor([&] { return FolderSize::cached(S + "/big/deep"); }));
#endif

        // Space in the file list: Get Folder Size for the selected folders; in a text field a blank
        FolderSize::forgetContaining(S + "/small/x");
        CHECK(!FolderSize::cached(S + "/small"));
        v->selectionModel()->select(small, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        v->setCurrentIndex(small);
        l->activateWindow();
        v->setFocus();
        settle(50);
        QTest::keyClick(v, Qt::Key_Space);
        CHECK(waitFor([&] { return FolderSize::cached(S + "/small"); }));
        if (auto* edit = l->findChild<QLineEdit*>("pathEdit")) {
            edit->setFocus();
            edit->setText("ab");
            edit->setCursorPosition(1);
            QTest::keyClick(edit, Qt::Key_Space);
            CHECK(edit->text() == "a b");
            edit->setText(QDir::toNativeSeparators(S));
        }
        // a file operation inside drops the sizes that contain it; refresh drops everything below
        write(S + "/big/more.bin", 5);
        FolderSize::forgetContaining(S + "/big/more.bin");
        CHECK(!FolderSize::cached(S + "/big") && !FolderSize::cached(S) && FolderSize::cached(S + "/small"));
        CHECK(waitFor([&] { return sizeOf(rowByName(v, v->rootIndex(), "big")).isEmpty(); }));
        p->refresh();
        CHECK(!FolderSize::cached(S + "/small") && !FolderSize::cached(S + "/big/deep"));
        // a copy job finishing does the same
        FolderSize::store(S + "/small", FolderSize::compute(S + "/small"));
        CHECK(FolderSize::cached(S + "/small"));
        JobQueue::instance().enqueue(new Job(Job::Copy, {S + "/file.bin"}, S + "/small"));
        CHECK(waitFor([&] { return !FolderSize::cached(S + "/small"); }));
        // in the Tools menu
        CHECK(QJsonDocument(ToolbarBuilder::defaultConfig()).toJson(QJsonDocument::Compact).contains("\"file.getFolderSize\""));
        CHECK(CommandRegistry::instance().find("file.getFolderSize")
              && CommandRegistry::instance().find("file.getFolderSize")->text == "Get Folder Size");
        l->close();
        FolderSize::clear();
    }

    // ------------------------------------------------------------ toolbar menu buttons: entry style, SFTP bookmarks
    {
        // the defaults have an SFTP menu button and Folder > SFTP Bookmarks
        const QByteArray def = QJsonDocument(ToolbarBuilder::loadConfig().value("toolbars").toArray()).toJson();
        CHECK(def.count("serverBookmarks") >= 2);

        RemoteUi::saveBookmarks({RemoteUi::Bookmark{"NAS", "sftp://me@nas/data"}});
        QJsonObject cfgObj = ToolbarBuilder::loadConfig();
        QJsonArray bars = cfgObj["toolbars"].toArray();
        for (int b = 0; b < bars.size(); ++b) {
            QJsonObject bar = bars[b].toObject();
            if (bar["id"].toString() != "buttons") continue;
            QJsonArray items = bar["items"].toArray();
            items.insert(0, QJsonObject{{"type", "menu"}, {"label", "Picks"}, {"entryStyle", "icon"},
                {"items", QJsonArray{QJsonObject{{"command", "file.copy"}, {"icon", R + "/pics/red.png"}}}}});
            items.insert(1, QJsonObject{{"type", "menu"}, {"label", "Plain"}, {"entryStyle", "text"},
                {"items", QJsonArray{QJsonObject{{"command", "file.move"}, {"icon", R + "/pics/red.png"}},
                                     QJsonObject{{"type", "serverBookmarks"}}}}});
            bar["items"] = items;
            bars[b] = bar;
        }
        cfgObj["toolbars"] = bars;
        CHECK(ToolbarBuilder::saveUserConfig(cfgObj));
        Window* l = Window::openNew(R);
        QToolBar* tb = l->findChild<QToolBar*>("buttons");
        QMenu *picks = nullptr, *plain = nullptr;
        for (QToolButton* b : tb->findChildren<QToolButton*>()) {
            if (b->property("menuLabel") == "Picks") picks = b->menu();
            if (b->property("menuLabel") == "Plain") plain = b->menu();
        }
        CHECK(picks && plain);
        // menu buttons show a small arrow (switchable per button); the menu bar's entries do not
        for (QToolButton* b : tb->findChildren<QToolButton*>())
            if (b->property("menuLabel") == "Picks") CHECK(b->text() == QString("Picks \u25be") && b->property("menuArrow").toBool());
        for (QToolButton* b : l->findChild<QToolBar*>("menus")->findChildren<QToolButton*>())
            if (b->property("menuLabel") == "File") CHECK(b->text() == "File" && !b->property("menuArrow").toBool());
        if (picks && plain) {
            QAction* copy = picks->actions().value(0);
            CHECK(copy && copy->text().isEmpty() && !copy->icon().isNull() && copy->toolTip() == "Copy to Destination");
            QAction* move = plain->actions().value(0);
            CHECK(move && move->text() == "Move to Destination" && !move->isIconVisibleInMenu());
            emit plain->aboutToShow();   // the bookmarks are read when the menu opens
            QStringList names;
            for (QAction* a : plain->actions()) if (a->isVisible()) names << a->text();
            CHECK(names == QStringList({"Move to Destination", "NAS"}));
            RemoteUi::saveBookmarks({RemoteUi::Bookmark{"NAS", "sftp://me@nas/data"}, RemoteUi::Bookmark{"Web", "sftp://web/"}});
            emit plain->aboutToShow();
            names.clear();
            for (QAction* a : plain->actions()) if (a->isVisible()) names << a->text();
            CHECK(names == QStringList({"Move to Destination", "NAS", "Web"}));
        }
        // the editor: "Actions show" for menus, "+ SFTP Bookmarks"
        {
            ToolbarEditor ed(l);
            CHECK(ed.selectItem("buttons", "1"));
            CHECK(ed.findChild<QTreeWidget*>("itemTree")->alternatingRowColors());
            auto* style = ed.findChild<QComboBox*>("entryStyle");
            CHECK(style && style->currentData().toString() == "text");
            style->setCurrentIndex(style->findData("icon"));
            auto* arrow = ed.findChild<QCheckBox*>("menuArrow");
            CHECK(arrow && arrow->isChecked());
            arrow->setChecked(false);
            CHECK(ed.save());
        }
        CHECK(QJsonDocument(ToolbarBuilder::loadConfig()["toolbars"].toArray()).toJson(QJsonDocument::Compact)
                  .contains("\"entryStyle\":\"icon\",\"items\":[{\"command\":\"file.move\""));
        CHECK(QJsonDocument(ToolbarBuilder::loadConfig()["toolbars"].toArray()).toJson(QJsonDocument::Compact).contains("\"arrow\":false"));
        // the command: a menu with the bookmarks and the editor
        QMenu* shown = nullptr;
        QStringList entries;
        RemoteUi::setMenuTestHook([&](QMenu* m) {
            shown = m;
            for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->text();
        });
        l->runCommand("nav.serverBookmarks", {});
        CHECK(shown && entries.size() == 3 && entries.at(0) == "NAS" && entries.at(2).contains("Edit"));
        RemoteUi::setMenuTestHook({});
        RemoteUi::saveBookmarks({});
        l->close();
        QFile::remove(ToolbarBuilder::userConfigPath());
    }

    // ------------------------------------------------------------ internal commands
    {
        const QStringList internal{"$BC", "CLI", "Clipboard", "Close", "ContextMenu", "Copy", "CreateFolder", "Delete", "Favorites",
                               "FileType", "Find", "GetSizes", "Go", "Help", "Image", "Join", "Play", "Prefs", "Print",
                               "Properties", "Recent", "Rename", "Select", "Set", "SetAttr", "Show", "Split", "Toolbar", "Undo"};
        for (const QString& id : internal) {
            CHECK(CommandRegistry::instance().find(id));
            if (!CommandRegistry::instance().find(id)) std::printf("  missing %s\n", qPrintable(id));
        }
        CHECK(CommandRegistry::category("Copy") == "Internal Commands");
        // the one-line form
        QString id;
        QVariantMap args;
        const QString myFiles = QStringLiteral(R"(D:\My Files)");   // kept out of CHECK: #cond would hold a bare backslash (C4129)
        CHECK(CommandRegistry::parseLine(QStringLiteral("copy MOVE TO=\"%1\" FILE=a|b").arg(myFiles), &id, &args));
        CHECK(id == "Copy" && args.value("move").toBool() && args.value("to") == myFiles && args.value("file") == "a|b");
        CHECK(!CommandRegistry::parseLine("NoSuchThing X", &id, &args));
        CHECK(InternalCommands::parseSize("100MB") == 100 * 1024 * 1024 && InternalCommands::parseSize("1,5 kb") == 1536
              && InternalCommands::parseSize("4096") == 4096 && InternalCommands::parseSize("lots") == 0);

        const QString O = R + "/internal";
        QDir().mkpath(O + "/sub");
        QDir().mkpath(O + "/target");
        touch(O + "/a.txt", 10);
        touch(O + "/b.txt", 20);
        touch(O + "/c.jpg", 30);
        Window* l = Window::openNew(O);
        l->resize(900, 600);
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 5; }));
        settle();
        // Select
        l->runCommand("Select PATTERN=*.txt", {});
        CHECK(p->selectedPaths().size() == 2);
        l->runCommand("Select", {{"pattern", "*.jpg"}});
        CHECK(p->selectedPaths().size() == 3);
        l->runCommand("Select PATTERN=a* DESELECT", {});
        CHECK(p->selectedPaths().size() == 2);
        l->runCommand("Select NONE", {});
        CHECK(p->selectedPaths().isEmpty());
        l->runCommand("Select ALL DIRSONLY", {});
        CHECK(p->selectedPaths().size() == 2);
        l->runCommand("Select INVERT", {});
        CHECK(p->selectedPaths().size() == 3);
        // multi-line functions: every line in order; ids and one-line commands mixed; blank and // lines skipped
        {
            QList<CommandRegistry::FunctionLine> lines;
            QString err;
            CHECK(CommandRegistry::parseFunction("Select NONE\r\n\n// a comment\n  select PATTERN=*.txt  \nSelect PATTERN=c* \n", &lines, &err));
            CHECK(lines.size() == 3 && lines[0].id == "Select" && lines[1].lineNo == 4 && lines[2].args.value("pattern") == "c*");
            CHECK(!CommandRegistry::parseFunction("Select NONE\nNoSuchThing X", &lines, &err) && err.contains("2") && err.contains("NoSuchThing"));
            CHECK(!CommandRegistry::parseFunction("// only a comment\n\n", &lines, &err));
            // comments: // to the end of a line, /* */ also over lines; line numbers stay as typed
            CHECK(CommandRegistry::parseFunction("/* first\n   Select NONE\n*/ Select ALL // all of them\n"
                                                 "Select PATTERN=*.txt /* in between */ DESELECT\nGo UP", &lines, &err));
            CHECK(lines.size() == 3 && lines[0].lineNo == 3 && lines[0].args.value("all").toBool() && lines[0].args.size() == 1
                  && lines[1].args.value("pattern") == "*.txt" && lines[1].args.value("deselect").toBool() && lines[1].args.size() == 2
                  && lines[2].lineNo == 5);
            // not comments: inside quotes, or with no blank before them
            CHECK(CommandRegistry::parseFunction("Go PATH=sftp://me@nas/data\nSelect PATTERN=a/*.txt\nGo PATH=\"D:\\x // y\"", &lines, &err));
            CHECK(lines[0].args.value("path") == "sftp://me@nas/data" && lines[1].args.value("pattern") == "a/*.txt"
                  && lines[2].args.value("path") == "D:\\x // y");
            CHECK(!CommandRegistry::parseFunction("Select NONE\n/* never closed\nGo UP", &lines, &err) && err.contains("2"));
            CHECK(!CommandRegistry::isFunction("Go PATH=sftp://me@nas/data") && CommandRegistry::isFunction("Go UP // parent")
                  && CommandRegistry::isFunction("/* x */ Go UP"));
            CHECK(CommandRegistry::leadCommand("Select NONE\nGo UP") == CommandRegistry::instance().find("Select"));
            CHECK(CommandRegistry::leadCommand("Go UP") == CommandRegistry::instance().find("Go"));
            CHECK(!CommandRegistry::leadCommand("Select NONE\nNoSuchThing"));

            l->runCommand("Select NONE\n// both kinds\nSelect PATTERN=*.txt\nSelect PATTERN=c*", {});
            CHECK(p->selectedPaths().size() == 3);
            l->runCommand("Select NONE\nNoSuchThing", {});   // nothing runs when a line is unknown
            CHECK(p->selectedPaths().size() == 3);
            l->runCommand("Select NONE /* clear first */\nSelect PATTERN=c* // only the picture", {});
            CHECK(p->selectedPaths() == QStringList{O + "/c.jpg"});
            l->runCommand("Select PATTERN=*.txt // a one-line command with a comment", {});
            CHECK(p->selectedPaths().size() == 3);
            // as a button: named and drawn after the first line, all lines on a click
            QAction* a = CommandRegistry::instance().createAction("Select NONE\nSelect PATTERN=a*", {}, l);
            CHECK(a->isEnabled() && a->text() == CommandRegistry::instance().find("Select")->text);
            a->trigger();
            CHECK(p->selectedPaths() == QStringList{O + "/a.txt"});
            QAction* bad = CommandRegistry::instance().createAction("Select NONE\nNoSuchThing", {}, l);
            CHECK(!bad->isEnabled() && bad->toolTip().contains("NoSuchThing"));
            // back to the three files, as the tests below expect
            l->runCommand("Select NONE\nSelect ALL DIRSONLY\nSelect INVERT", {});
            CHECK(p->selectedPaths().size() == 3);
        }
        // Clipboard COPYNAMES
        l->runCommand("Clipboard COPYNAMES=name", {});
        CHECK(QApplication::clipboard()->text().split('\n').size() == 3 && QApplication::clipboard()->text().contains("a.txt"));
        // CreateFolder NAME= and its Undo
        Undo::clear();
        l->runCommand("CreateFolder NAME=fresh", {});
        CHECK(QFileInfo(O + "/fresh").isDir() && Undo::canUndo());
        l->runCommand("Undo QUIET", {});
        CHECK(!QFileInfo::exists(O + "/fresh"));
        // New Folder with a path: the folders inside each other; Undo takes all the new ones back
#ifdef Q_OS_WIN
        const QString S = QStringLiteral("\\");   // \ separates on Windows (and /)
#else
        const QString S = QStringLiteral("/");     // elsewhere a \ is part of a name
#endif
        l->runCommand("file.newFolder", {{"name", "deep" + S + "x/ y "}});
        CHECK(QFileInfo(O + "/deep/x/y").isDir());
        CHECK(waitFor([&] { return p->selectedPaths() == QStringList{O + "/deep"}; }));   // the one in this folder
        l->runCommand("Undo QUIET", {});
        CHECK(!QFileInfo::exists(O + "/deep"));
        QDir().mkpath(O + "/part");   // there already: only the new levels go with Undo
        l->runCommand("file.newFolder", {{"name", "part" + S + "in" + S + "most"}});
        CHECK(QFileInfo(O + "/part/in/most").isDir());
        l->runCommand("Undo QUIET", {});
        CHECK(QFileInfo(O + "/part").isDir() && !QFileInfo::exists(O + "/part/in"));
        l->runCommand("file.newFolder", {{"name", "part"}});   // nothing new: a message, no Undo step
        CHECK(Undo::describe().isEmpty() || !Undo::describe().contains("part"));
        l->runCommand("file.newFolder", {{"name", "a" + S + ".." + S + "b"}});   // no climbing out
        CHECK(!QFileInfo::exists(O + "/b") && !QFileInfo::exists(O + "/a"));
        QDir(O + "/part").removeRecursively();
        settle(100);
        // Rename TO= and Undo
        settle(100);
        p->selectPath(O + "/b.txt");
        CHECK(waitFor([&] { return p->selectedPaths() == QStringList{O + "/b.txt"}; }));
        l->runCommand("Rename TO=renamed.txt", {});
        CHECK(QFileInfo::exists(O + "/renamed.txt") && !QFileInfo::exists(O + "/b.txt"));
        CHECK(Undo::describe().contains("renamed.txt"));
        l->runCommand("Undo QUIET", {});
        CHECK(QFileInfo::exists(O + "/b.txt") && !QFileInfo::exists(O + "/renamed.txt"));
        // Copy TO= (a job), then Undo puts the copy into the trash; Copy MOVE and Undo moves back
        settle(100);
        p->selectPath(O + "/a.txt");
        CHECK(waitFor([&] { return p->selectedPaths() == QStringList{O + "/a.txt"}; }));
        l->runCommand("Copy TO=" + O + "/target", {});
        CHECK(waitFor([&] { return QFileInfo::exists(O + "/target/a.txt") && Undo::canUndo(); }, 8000));
        CHECK(Undo::describe().contains("copy"));
        l->runCommand("Copy MOVE TO=" + O + "/target", {{"files", QStringList{O + "/c.jpg"}}});
        CHECK(waitFor([&] { return QFileInfo::exists(O + "/target/c.jpg") && !QFileInfo::exists(O + "/c.jpg"); }, 8000));
        CHECK(waitFor([&] { return Undo::describe().contains("move"); }));
        l->runCommand("Undo QUIET", {});
        CHECK(QFileInfo::exists(O + "/c.jpg") && !QFileInfo::exists(O + "/target/c.jpg"));
        // Copy HERE: a second copy with a new name; Undo leaves the original alone
        l->runCommand("Copy HERE", {{"files", QStringList{O + "/a.txt"}}});
        CHECK(waitFor([&] { return QDir(O).entryList({"a*.txt"}, QDir::Files).size() == 2; }, 8000));
        // Go
        l->runCommand("Go PATH=" + O + "/sub", {});
        CHECK(p->path() == O + "/sub");
        l->runCommand("Go UP", {});
        CHECK(p->path() == O);
        l->runCommand("Go BACK", {});
        CHECK(p->path() == O + "/sub");
        CHECK(RecentFolders::all().value(0) == O + "/sub");
        l->runCommand("Go PATH=" + O, {});
        // Set
        l->runCommand("Set VIEW=thumbnails", {});
        CHECK(p->viewMode() == "thumbnails");
        l->runCommand("Set VIEW=details RECURSIVE=on", {});
        CHECK(p->viewMode() == "details" && p->isRecursive());
        l->runCommand("Set RECURSIVE=toggle", {});
        CHECK(!p->isRecursive());
        // Toolbar NAME= TOGGLE
        QToolBar* buttonsBar = l->findChild<QToolBar*>("buttons");
        const bool was = buttonsBar->isVisible();
        l->runCommand("Toolbar NAME=buttons TOGGLE", {});
        CHECK(buttonsBar->isVisible() != was);
        l->runCommand("Toolbar NAME=buttons OPEN", {});
        CHECK(buttonsBar->isVisible());
        // menus: Recent, Favorites
        QStringList entries;
        InternalCommands::setMenuHook([&](QMenu* m) { entries.clear(); for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->text(); });
        l->runCommand("Recent", {});
        CHECK(entries.contains(Vfs::shownPath(O + "/sub")));
        PathAliases::set({{"work", O}});
        l->runCommand("Favorites", {});
        CHECK(entries.size() == 3 && entries.first().startsWith("work"));
        InternalCommands::setMenuHook({});
        // Split and Join round trip
        {
            QFile f(O + "/big.bin");
            CHECK(f.open(QIODevice::WriteOnly));
            QByteArray data;
            for (int i = 0; i < 2600; ++i) data.append(char(i % 251));
            f.write(data);
            f.close();
            QStringList parts;
            QString err;
            CHECK(InternalCommands::splitFile(O + "/big.bin", 1000, O + "/sub", &parts, &err) && parts.size() == 3);
            CHECK(parts.value(0).endsWith("big.bin.001") && QFileInfo(parts.value(2)).size() == 600);
            CHECK(InternalCommands::joinFiles(parts, O + "/joined.bin", &err));
            QFile j(O + "/joined.bin");
            CHECK(j.open(QIODevice::ReadOnly) && j.readAll() == data);
            CHECK(!InternalCommands::joinFiles(parts, O + "/joined.bin", &err));   // never overwrites
        }
        // Find (the search itself)
        {
            QFile t(O + "/sub/note.md");
            CHECK(t.open(QIODevice::WriteOnly));
            t.write("hello Needle here");
            t.close();
            {
                QFile u(O + "/sub/utf16.txt");   // UTF-16 with BOM, the second line matches
                CHECK(u.open(QIODevice::WriteOnly));
                u.write(QByteArray("\xff\xfe", 2));
                const QString s = QStringLiteral("first line\r\nGr\u00fc\u00dfe ID-4711 end\r\n");
                u.write(reinterpret_cast<const char*>(s.utf16()), s.size() * 2);
            }
            QStringList hits;
            QList<FindPanel::Hit> full;
            FindPanel::Options fo;
            auto run = [&] {
                hits.clear();
                full.clear();
                FindPanel::search(fo, [&](const FindPanel::Hit& h) { hits << h.path; full << h; }, [] { return false; });
                hits.sort();
            };
            fo.folder = O;
            fo.names = "*.md";
            run();
            CHECK(hits == QStringList{O + "/sub/note.md"});
            fo.names = {};
            fo.text = "needle";
            run();
            CHECK(hits == QStringList{O + "/sub/note.md"} && full[0].line == 1 && full[0].lineText == "hello Needle here");
            fo.caseSensitive = true;
            run();
            CHECK(hits.isEmpty());
            // wildcards in the content, and regular expressions for names and content
            fo.caseSensitive = false;
            fo.textMode = FindPanel::TextWildcards;
            fo.text = "hello * here";
            run();
            CHECK(hits == QStringList{O + "/sub/note.md"});
            fo.text = "gr??e id-*";   // in the UTF-16 file, line 2
            run();
            CHECK(hits == QStringList{O + "/sub/utf16.txt"} && full[0].line == 2);
            fo.textMode = FindPanel::TextRegex;
            fo.text = R"(ID-\d{4}\b)";
            fo.names = R"(^utf\d+\.txt$)";
            fo.nameMode = FindPanel::NameRegex;
            run();
            CHECK(hits == QStringList{O + "/sub/utf16.txt"});
            fo.names = "^note";
            fo.text = "needle|nothing";
            run();
            CHECK(hits == QStringList{O + "/sub/note.md"});
            fo.text = "(unclosed";
            CHECK(!FindPanel::check(fo).isEmpty());
            run();
            CHECK(hits.isEmpty());
            fo.text.clear();
            fo.names = "^sub$";   // folders are found by name too
            run();
            CHECK(hits == QStringList{O + "/sub"});
            // refine: only the given items are tested (not the folder)
            fo.nameMode = FindPanel::NameWildcards;
            fo.names = "*.txt";
            fo.within = {O + "/sub/note.md", O + "/sub/utf16.txt", O + "/gone.txt"};
            run();
            CHECK(hits == QStringList{O + "/sub/utf16.txt"});
            fo.within.clear();

            // the panel: Ctrl+F opens it below the file display, on the window's folder; Esc closes it
            CHECK(!l->findDock()->isVisible());
            const int tabsBefore = int(l->allTabs().size());
            const QList<FolderTab*> origTabs = l->allTabs();
            FolderTab* origTab = l->currentTab();
            l->activateWindow();
            l->source()->view()->setFocus();
            settle(50);
            QTest::keyClick(l->source()->view(), Qt::Key_F, Qt::ControlModifier);
            CHECK(waitFor([&] { return l->findDock()->isVisible(); }));
            CHECK(l->dockWidgetArea(l->findDock()) == Qt::BottomDockWidgetArea);
            CHECK(!QApplication::activeModalWidget());
            {   // as wide as the file displays: the preview beside it reaches down to the status bar
                auto* preview = l->findChild<QDockWidget*>("preview");
                const bool had = preview && preview->isVisible();
                if (!had) l->runCommand("view.preview", {});
                CHECK(waitFor([&] { return preview && preview->isVisible(); }));
                settle(100);
                const QRect fr = l->findDock()->geometry(), pr = preview->geometry();
                CHECK(fr.right() < pr.left() && pr.bottom() >= fr.bottom());
                if (!had) l->runCommand("view.preview", {});
            }
            {   // the Jobs dock opens one job high, below the find panel, and the file displays keep their room
                auto* jobs = l->findChild<QDockWidget*>("jobs");
                CHECK(jobs);
                jobs->hide();   // earlier copies may have opened it
                l->showJobs();
                CHECK(waitFor([&] { return jobs->isVisible(); }));
                settle(100);
                CHECK(jobs->height() <= jobs->sizeHint().height() + 4 && jobs->height() < l->height() / 4);
                jobs->hide();
            }
            FindPanel* f = l->findPanel();
            CHECK(QDir::cleanPath(f->folder()) == QDir::cleanPath(l->source()->path()));
            CHECK(f->findChild<QLineEdit*>("findNames")->hasFocus());
            {   // a window state saved with Qt's corners (before they were set) holds them: they are set again
                l->setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
                l->setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
                CHECK(l->restoreWindowState(l->saveState(), l->barPlacement()));
                CHECK(l->corner(Qt::BottomLeftCorner) == Qt::LeftDockWidgetArea && l->corner(Qt::BottomRightCorner) == Qt::RightDockWidgetArea);
            }
            // Ctrl+F again takes the window's folder each time, unless Keep is on
            f->setFolder(R);
            l->showFind();
            CHECK(QDir::cleanPath(f->folder()) == QDir::cleanPath(O));
            f->setFolder(R);
            f->setKeepFolder(true);
            l->showFind();
            CHECK(QDir::cleanPath(f->folder()) == QDir::cleanPath(R));
            f->setKeepFolder(false);
            f->setFolder(O);
            // while the panel is open its folder follows the window's folder, unless Keep is on
            l->source()->goTo(R);
            CHECK(waitFor([&] { return QDir::cleanPath(f->folder()) == QDir::cleanPath(R); }));
            f->setKeepFolder(true);
            l->source()->goTo(O);
            CHECK(waitFor([&] { return QDir::cleanPath(l->source()->path()) == QDir::cleanPath(O); }));
            settle(50);
            CHECK(QDir::cleanPath(f->folder()) == QDir::cleanPath(R));   // kept
            f->setKeepFolder(false);                                       // off: it follows at once
            CHECK(QDir::cleanPath(f->folder()) == QDir::cleanPath(O));
            f->setFolder(R);                                               // typed in: stays while the window stays
            l->syncFindFolder();                                           // (what a refresh of the list does)
            CHECK(QDir::cleanPath(f->folder()) == QDir::cleanPath(R));
            f->setFolder(O);

            // a search: the hits go into a new find-results tab (a normal file display)
            f->findChild<QComboBox*>("findTextMode")->setCurrentIndex(2);   // regular expression
            f->setPattern("*.md;*.txt", "ID-\\d+|needle");
            QTest::keyClick(f->findChild<QLineEdit*>("findText"), Qt::Key_Return);
            CHECK(waitFor([&] { return !f->isSearching(); }));
            FilePane* rp = l->source();
            CHECK(rp->isResults() && rp->path() == f->resultsUrl() && int(l->allTabs().size()) == tabsBefore + 1);
            {   // To preview (on by default): the text went to the preview's find bar, a regular expression
                auto* pf = l->preview()->findChild<QLineEdit*>("previewFind");
                CHECK(f->findChild<QCheckBox*>("findToPreview")->isChecked());
                CHECK(pf && pf->text() == "ID-\\d+|needle" && l->preview()->findIsRegex());
                CHECK(FindPanel::wildcardPattern("a*b?.c") == "a.*b.\\.c");
                l->preview()->closeFind();
                l->preview()->findChild<QCheckBox*>("previewFindRegex")->setChecked(false);
            }
            QStringList got = f->results();
            got.sort();
            CHECK(got == (QStringList{O + "/sub/note.md", O + "/sub/utf16.txt"}));
            CHECK(waitFor([&] { return rp->view()->model()->rowCount(rp->view()->rootIndex()) == 2; }));
            CHECK(l->currentTab()->title().startsWith("Find: "));
            CHECK(!rp->view()->header()->isSectionHidden(DisplayConfig::Location));   // where each hit is
            bool locationSaved = false;
            for (const auto& c : rp->display().columns) locationSaved = locationSaved || c.id == "location";
            CHECK(!locationSaved);                                                     // not kept in the display
            rp->selectPath(O + "/sub/note.md");
            CHECK(rp->currentItemPath() == O + "/sub/note.md");
            CHECK(rp->pasteTarget() == O + "/sub");                                    // the item's folder
            rp->clearSelection();
            rp->view()->setCurrentIndex({});
            CHECK(rp->pasteTarget().isEmpty());                                        // no folder of its own
            CHECK(!rp->isArchive() && rp->isRemote());
            // the content hit's line is the name's tip
            {
                QString tip;
                for (int r = 0; r < 2; ++r) {
                    const QModelIndex i = rp->view()->model()->index(r, 0, rp->view()->rootIndex());
                    if (i.data().toString() == "utf16.txt") tip = i.data(Qt::ToolTipRole).toString();
                }
                CHECK(tip.contains("2: ") && tip.contains("ID-4711"));
            }
            // renamed in the results tab: it stays there, under its new name (and back)
            l->runCommand("file.rename", {{"path", O + "/sub/utf16.txt"}, {"name", "utf16b.txt"}});
            CHECK(QFileInfo::exists(O + "/sub/utf16b.txt") && FindResults::paths(rp->path()).contains(O + "/sub/utf16b.txt"));
            CHECK(rp->currentItemPath() == O + "/sub/utf16b.txt");
            l->runCommand("file.rename", {{"path", O + "/sub/utf16b.txt"}, {"name", "utf16.txt"}});
            CHECK(FindResults::paths(rp->path()).contains(O + "/sub/utf16.txt"));
            // Clipboard COPYNAMES in the results: each name with its own folder; =nopaths: the names alone
            {
                l->runCommand("Select ALL", {});
                const int n = rp->view()->model()->rowCount(rp->view()->rootIndex());
                l->runCommand("Clipboard COPYNAMES", {});
                QStringList lines = QApplication::clipboard()->text().split('\n');
                CHECK(n == 2 && lines.size() == n && lines.contains(QDir::toNativeSeparators(O + "/sub/utf16.txt")));
                l->runCommand("Clipboard copynames=NoPaths", {});
                lines = QApplication::clipboard()->text().split('\n');
                CHECK(lines.size() == n && lines.contains("utf16.txt") && !lines.join('\n').contains(QDir::toNativeSeparators(O)));
            }
            rp->clearSelection();
            rp->view()->setCurrentIndex({});

            // Refine: the results shown are searched again, in the same tab; Back returns to them
            const QString first = f->resultsUrl();
            f->findChild<QComboBox*>("findTextMode")->setCurrentIndex(0);
            f->setPattern("*.md", {});
            emit f->findChild<QPushButton*>("findRefine")->clicked();
            CHECK(waitFor([&] { return !f->isSearching(); }));
            CHECK(f->resultsUrl() != first && l->source() == rp && rp->path() == f->resultsUrl());
            CHECK(f->results() == QStringList{O + "/sub/note.md"} && int(l->allTabs().size()) == tabsBefore + 1);
            CHECK(FindResults::root(f->resultsUrl()) == O);
            rp->goBack();
            CHECK(rp->path() == first && waitFor([&] { return rp->view()->model()->rowCount(rp->view()->rootIndex()) == 2; }));
            // a new search while a results tab is shown uses that tab again
            f->setPattern("note", {});
            f->start();
            CHECK(waitFor([&] { return !f->isSearching(); }) && f->results() == QStringList{O + "/sub/note.md"});
            CHECK(int(l->allTabs().size()) == tabsBefore + 1 && l->source() == rp);
            // invalid expressions are reported, nothing is searched
            f->findChild<QLineEdit*>("findNames")->setText("^bad(");
            f->findChild<QComboBox*>("findNameMode")->setCurrentIndex(1);
            const QString before = f->resultsUrl();
            f->start();
            CHECK(!f->isSearching() && f->resultsUrl() == before && f->findChild<QLabel*>("findStatus")->text().contains("regular expression"));
            f->findChild<QComboBox*>("findNameMode")->setCurrentIndex(0);
            // find results have their own columns: Location (second at first) can be moved and resized, a new
            // search keeps that, a folder in the same tab has its own columns again (without Location)
            {
                QHeaderView* h = rp->view()->header();
                auto hasLocation = [](const QList<DisplayConfig::ColumnSpec>& cols) {
                    return std::any_of(cols.cbegin(), cols.cend(), [](const DisplayConfig::ColumnSpec& s) { return s.id == "location"; });
                };
                CHECK(!h->isSectionHidden(DisplayConfig::Location) && h->visualIndex(DisplayConfig::Location) == 1);
                CHECK(rp->display().resultsColumns.isEmpty() && !hasLocation(rp->display().columns));   // as shipped: not kept
                h->moveSection(1, 2);   // after Size
                h->resizeSection(DisplayConfig::Location, 200);
                f->setPattern("note", {});
                f->start();
                CHECK(waitFor([&] { return !f->isSearching(); }) && l->source() == rp && rp->path() == f->resultsUrl());
                const QList<DisplayConfig::ColumnSpec> rc = rp->display().resultsColumns;
                CHECK(rc.size() > 3 && rc.at(1).id == "size" && rc.at(2).id == "location" && rc.at(2).width == 200);
                CHECK(!hasLocation(rp->display().columns));
                CHECK(DisplayConfig::fromJson(rp->display().toJson()).resultsColumns == rc);   // kept by "Save as Default"
                const QString results = rp->path();
                rp->goTo(O);
                CHECK(waitFor([&] { return h->isSectionHidden(DisplayConfig::Location); }) && rp->display().resultsColumns == rc);
                rp->goBack();
                CHECK(waitFor([&] { return rp->path() == results && !h->isSectionHidden(DisplayConfig::Location); }));
                CHECK(rp->display().resultsColumns == rc && h->visualIndex(DisplayConfig::Location) == 2);
                // the last column is not stretched: moving one to the end keeps every width, also its own
                const int attr = DisplayConfig::columnIndex("attr");
                const int attrWidth = h->sectionSize(attr);
                CHECK(!h->stretchLastSection() && rc.last().id == "attr" && attrWidth == rc.last().width);   // its own width, not the rest
                h->moveSection(h->visualIndex(DisplayConfig::Location), h->visualIndex(attr));
                CHECK(rp->display().resultsColumns.last().id == "location");
                CHECK(h->sectionSize(attr) == attrWidth && h->sectionSize(DisplayConfig::Location) == 200);
                // saving the columns of one pane as default keeps the thumbnail zoom of the others
                FilePane* other = nullptr;
                for (FolderTab* ft : l->allTabs()) if (ft->pane() != rp) other = ft->pane();
                CHECK(other != nullptr);
                const int zoomBefore = other->display().thumbnailSize;
                other->setThumbnailSize(zoomBefore + 64);
                DisplayConfig dc = DisplayConfig::load();
                dc.resultsColumns = rp->display().resultsColumns;
                l->runCommand(QString(Cmd::SettingsSaveDisplay), {{"display", dc.toJson().toVariantMap()}});
                CHECK(other->display().thumbnailSize == zoomBefore + 64);
                CHECK(DisplayConfig::load().resultsColumns == rp->display().resultsColumns);
                // a thumbnail size changed in the saved settings is given to every pane
                dc.thumbnailSize = zoomBefore + 32;
                l->runCommand(QString(Cmd::SettingsSaveDisplay), {{"display", dc.toJson().toVariantMap()}});
                CHECK(other->display().thumbnailSize == zoomBefore + 32 && rp->display().thumbnailSize == zoomBefore + 32);
            }
            // a column dragged to the right edge of a narrow pane: the list scrolls along, the column lands last
            {
                Window* nw = Window::openNew(O);
                nw->resize(520, 500);
                nw->show();
                FilePane* np = nw->source();
                np->setViewMode("details");
                FileView* nv = np->view();
                CHECK(waitFor([&] { return nv->model()->rowCount(nv->rootIndex()) > 0; }));
                settle();
                QHeaderView* h = nv->header();
                QWidget* hv = h->viewport();
                QScrollBar* bar = nv->horizontalScrollBar();
                CHECK(bar->maximum() > 0 && bar->value() == 0 && !h->hasAutoScroll());
                const int moved = h->logicalIndex(1);
                const int y = h->height() / 2;
                const int x0 = h->sectionViewportPosition(moved) + h->sectionSize(moved) / 2;
                QTest::mousePress(hv, Qt::LeftButton, {}, QPoint(x0, y));
                for (int x = x0; x <= hv->width() - 2; x += 10) QTest::mouseMove(hv, QPoint(x, y));
                QTest::mouseMove(hv, QPoint(hv->width() - 2, y));
                CHECK(waitFor([&] { return bar->value() == bar->maximum(); }, 3000));
                QTest::mouseRelease(hv, Qt::LeftButton, {}, QPoint(hv->width() - 2, y));
                int lastVisible = h->count() - 1;
                while (lastVisible > 0 && h->isSectionHidden(h->logicalIndex(lastVisible))) --lastVisible;
                CHECK(h->visualIndex(moved) == lastVisible);
                nw->close();
            }
            // the context menu of a hit: Open Location goes to its folder with the hit selected; Back returns
            {
                const QString resultsPath = rp->path();
                CHECK(waitFor([&] { return rp->view()->model()->rowCount(rp->view()->rootIndex()) == 1; }));
                rp->selectPath(O + "/sub/note.md");
                bool offered = false;
                ContextMenu::setTestHook([&](QMenu* m) {
                    for (QAction* a : m->actions())
                        if (a->objectName() == "openLocation") { offered = true; a->trigger(); }
                });
                ContextMenu::showForSelection(l, false);
                ContextMenu::setTestHook({});
                CHECK(offered);
                CHECK(waitFor([&] { return !rp->isResults() && QDir::cleanPath(rp->path()) == QDir::cleanPath(O + "/sub")
                                           && rp->currentItemPath() == O + "/sub/note.md"; }));
                CHECK(rp->selectedPaths() == QStringList{O + "/sub/note.md"});
                rp->goBack();
                CHECK(waitFor([&] { return rp->path() == resultsPath; }));
            }
            // Up goes to the folder searched; Esc closes the panel
            rp->goUp();
            CHECK(waitFor([&] { return QDir::cleanPath(rp->path()) == QDir::cleanPath(O); }) && !rp->isResults());
            CHECK(rp->view()->header()->isSectionHidden(DisplayConfig::Location));    // away again
            QTest::keyClick(f->findChild<QLineEdit*>("findNames"), Qt::Key_Escape);
            CHECK(waitFor([&] { return !l->findDock()->isVisible(); }));
            // the internal command and the command with arguments start a search at once (a new tab: none shows results now)
            l->runCommand("file.find", {{"name", "*.md"}, {"path", O}});
            CHECK(l->findDock()->isVisible() && waitFor([&] { return !f->isSearching() && f->results().size() == 1; }));
            CHECK(l->source()->isResults() && int(l->allTabs().size()) == tabsBefore + 2);
            l->findDock()->hide();
            for (FolderTab* t : l->allTabs()) {   // the tabs made here go again
                if (origTabs.contains(t)) continue;
                TabArea* a = l->tabs(l->sideOf(t));
                a->setCurrentIndex(a->indexOf(t));
                l->closeCurrentTab();
            }
            l->tabs(l->sideOf(origTab))->setCurrentIndex(l->tabs(l->sideOf(origTab))->indexOf(origTab));
            CHECK(int(l->allTabs().size()) == tabsBefore && l->currentTab() == origTab);
            l->source()->goTo(O);   // back where the next checks expect it
            CHECK(waitFor([&] { return QDir::cleanPath(l->source()->path()) == QDir::cleanPath(O); }));
            settle(100);
        }
#ifndef Q_OS_WIN
        // SetAttr: octal and letters
        QString err;
        CHECK(Attr::apply(O + "/a.txt", "0640", &err) && Attr::describe(O + "/a.txt").startsWith("rw-r-----"));
        CHECK(Attr::apply(O + "/a.txt", "+x", &err) && Attr::describe(O + "/a.txt").startsWith("rwxr-x--x"));
        CHECK(Attr::apply(O + "/a.txt", "+r", &err) && Attr::describe(O + "/a.txt").startsWith("r-xr-x--x"));
        CHECK(Attr::apply(O + "/a.txt", "-r-0011", &err) && Attr::describe(O + "/a.txt").startsWith("rwxr-----"));
        CHECK(!Attr::apply(O + "/a.txt", "+q", &err));
        Attr::apply(O + "/a.txt", "0644", &err);
#endif
        // Image: rotate a picture in place
        {
            QImage img(40, 20, QImage::Format_RGB32);
            img.fill(Qt::green);
            img.save(O + "/pic.png");
            settle(100);
            p->selectPath(O + "/pic.png");
            CHECK(waitFor([&] { return p->selectedPaths() == QStringList{O + "/pic.png"}; }));
            l->runCommand("Image ROTATE=right", {});
            CHECK(waitFor([&] { return QImage(O + "/pic.png").width() == 20; }));
            l->runCommand("Image CONVERT=jpg", {});
            CHECK(waitFor([&] { return QFileInfo::exists(O + "/pic.jpg"); }));
            CHECK(ImageViewer::isImage(O + "/pic.jpg") && !ImageViewer::isImage(O + "/a.txt"));
        }
        // icons built into the program (resources/icons, resources.qrc prefix /icons): usable as ":/icons/<file>"
        for (const char* n : {":/icons/dual-pane-window-toggle.svg", ":/icons/preview-pane.svg", ":/icons/recursive-file-view-toggle.svg"})
            CHECK(QFile::exists(QLatin1String(n)) && !Icons::get(QLatin1String(n)).pixmap(22, 22).isNull());
        // Recursive View's icon is that SVG (no longer drawn by the code)
        CHECK(CommandRegistry::instance().find("view.recursive")->iconName == "builtin:recursive");
        CHECK(Icons::get("builtin:recursive").pixmap(24, 24).toImage() == QIcon(":/icons/recursive-file-view-toggle.svg").pixmap(24, 24).toImage());
        // Help lists every command
        {
            HelpDialog h;
            auto* t = h.findChild<QTableWidget*>("helpCommands");
            CHECK(t && t->rowCount() == CommandRegistry::instance().all().size());
        }
        // a toolbar button written as one line
        QAction* act = CommandRegistry::instance().createAction("Select PATTERN=*.bin", {}, l);
        CHECK(act->isEnabled() && act->property("commandId") == "Select");
        l->runCommand("Select NONE", {});
        act->trigger();
        CHECK(p->selectedPaths().size() == 2 && p->selectedPaths().contains(O + "/big.bin"));
        l->close();
    }

    // ------------------------------------------------------------ find results kept for after a restart
    // A finished set is kept in a file (the paths, not the files); the newest ones (Preferences > Windows > Find)
    // come back after a restart, new sets are numbered after them, and a layout leaves out the ones that are gone.
    {
        const QString F = R + "/kept";
        QDir().mkpath(F);
        touch(F + "/hit.txt", 5);
        touch(F + "/gone.txt");
        const int keptBefore = FindResults::kept();
        auto fileOf = [](const QString& url) { return FindResults::folder() + "/find-" + url.mid(5) + ".json"; };
        auto keptFiles = [] { return QDir(FindResults::folder()).entryList({"find-*.json"}, QDir::Files).size(); };
        FindResults::setKept(2);
        CHECK(keptFiles() <= 2);
        QStringList urls;
        for (const QString& t : {QString("one"), QString("two"), QString("three")}) {
            const QString u = FindResults::create(t, F);
            FindResults::append(u, {FindResults::entryFor(F + "/hit.txt", "1: " + t), FindResults::entryFor(F + "/gone.txt")});
            CHECK(!QFileInfo::exists(fileOf(u)));   // not while the search runs
            FindResults::setFinished(u, true);
            urls << u;
        }
        CHECK(!QFileInfo::exists(fileOf(urls[0])) && QFileInfo::exists(fileOf(urls[1])) && QFileInfo::exists(fileOf(urls[2])));
        CHECK(FindResults::exists(urls[0]));   // still in memory until Directory Maestro quits
        QFile::remove(F + "/gone.txt");
        FindResults::unloadAll();   // as after a restart
        CHECK(!FindResults::exists(urls[0]) && FindResults::exists(urls[1]) && FindResults::exists(urls[2]));
        CHECK(FindResults::title(urls[2]) == "three" && FindResults::root(urls[2]) == F && FindResults::isFinished(urls[2]));
        const QList<Remote::Entry> e = FindResults::entries(urls[2]);   // read now; a file gone by then is left out
        CHECK(e.size() == 1 && e[0].path == F + "/hit.txt" && e[0].note == "1: three" && e[0].size == 5);
        const QString next = FindResults::create("four", F);
        CHECK(next.mid(5).toInt() == urls[2].mid(5).toInt() + 1);
        // a layout (or the last session) with a kept set and one that is gone: the gone one is left out (it
        // was the home folder before), and the current tab is the saved one
        Window* w = Window::openNew(F);
        Layouts::apply(w, QJsonObject{{"tabs", QJsonArray{QJsonObject{{"path", urls[0]}}, QJsonObject{{"path", urls[2]}},
                                                         QJsonObject{{"path", QDir::toNativeSeparators(F)}}}},
                                      {"currentTab", 1}});
        settle(50);
        CHECK(w->tabs(0)->count() == 2 && w->source()->path() == urls[2]);
        CHECK(waitFor([w] { return w->source()->view()->model()->rowCount(w->source()->view()->rootIndex()) == 1; }));
        // only gone sets: one tab with the home folder, so the side is never empty
        Layouts::apply(w, QJsonObject{{"tabs", QJsonArray{QJsonObject{{"path", urls[0]}}}}});
        settle(50);
        CHECK(w->tabs(0)->count() == 1 && QDir::cleanPath(w->source()->path()) == QDir::cleanPath(QDir::homePath()));
        w->close();
        // none kept: the files go at once
        FindResults::setKept(0);
        CHECK(keptFiles() == 0);
        FindResults::setKept(keptBefore);
    }

    // A list of server, archive or find-result rows read again is changed in place (RemoteModel::applyRows): the
    // selection, the focused item and the scroll position stay; readAgain only when something changed. The
    // same path the timer of Preferences > File Displays > Servers takes (no server here: find results).
    {
        const QString F = R + "/again";
        QDir().mkpath(F);
        touch(F + "/a.txt", 1);
        touch(F + "/b.txt", 2);
        touch(F + "/c.txt", 3);
        const QString u = FindResults::create("again", F);
        FindResults::append(u, {FindResults::entryFor(F + "/a.txt"), FindResults::entryFor(F + "/b.txt"),
                                FindResults::entryFor(F + "/c.txt")});
        FindResults::setFinished(u, true);
        FilePane pane(F);
        pane.resize(600, 300);
        pane.show();
        QSignalSpy loaded(&pane, &FilePane::remoteLoaded);
        QSignalSpy again(&pane, &FilePane::readAgain);
        pane.goTo(u);
        CHECK(loaded.wait(10000) && again.size() == 1);   // a folder opened: always news
        const QAbstractItemModel* m = pane.view()->model();
        auto rowOf = [&](const QString& name) {
            for (int r = 0; r < m->rowCount(pane.view()->rootIndex()); ++r)
                if (m->index(r, 0, pane.view()->rootIndex()).data().toString() == name) return m->index(r, 0, pane.view()->rootIndex());
            return QModelIndex();
        };
        CHECK(rowOf("a.txt").isValid() && rowOf("b.txt").isValid() && rowOf("c.txt").isValid());
        pane.selectPath(F + "/a.txt");
        pane.view()->selectionModel()->setCurrentIndex(rowOf("c.txt"), QItemSelectionModel::Select | QItemSelectionModel::Rows);
        CHECK(pane.selectedPaths().size() == 2 && pane.currentItemPath() == F + "/c.txt");
        pane.refresh();                                    // nothing changed
        CHECK(loaded.wait(10000) && again.size() == 1);
        CHECK(pane.selectedPaths().size() == 2 && pane.currentItemPath() == F + "/c.txt");
        touch(F + "/a.txt", 100);                          // changed
        QFile::remove(F + "/b.txt");                       // gone
        touch(F + "/d.txt", 4);                            // new (a search still adding)
        FindResults::append(u, {FindResults::entryFor(F + "/d.txt")});
        pane.refresh();
        CHECK(loaded.wait(10000) && again.size() == 2);
        CHECK(!rowOf("b.txt").isValid() && rowOf("d.txt").isValid());
        CHECK(waitFor([&] { return pane.stats().totBytes == 100 + 3 + 4; }));   // a.txt's new size
        QStringList sel = pane.selectedPaths();
        sel.sort();
        CHECK(sel == QStringList({F + "/a.txt", F + "/c.txt"}) && pane.currentItemPath() == F + "/c.txt");
        // the setting: read and written, and the panes take it
        DisplayConfig dc = DisplayConfig::load();
        CHECK(dc.serverRefreshSeconds == 0 && DisplayConfig::defaults().serverRefreshSeconds == 0);
        {
            PreferencesDialog dlg;
            dlg.showPage("servers");
            auto* every = dlg.findChild<QSpinBox*>("serverRefresh");
            CHECK(every && every->value() == 0);
            every->setValue(15);
            dlg.apply();
        }
        dc = DisplayConfig::load();
        CHECK(dc.serverRefreshSeconds == 15 && DisplayConfig::fromJson(dc.toJson()) == dc);
        pane.applyDefaults(dc);
        CHECK(pane.display().serverRefreshSeconds == 15);
        dc.serverRefreshSeconds = 0;
        CHECK(DisplayConfig::save(dc));
        pane.applyDefaults(dc);
        CHECK(pane.display().serverRefreshSeconds == 0);
    }

    // ------------------------------------------------------------ path field: gray proposals, Tab, aliases
    {
        const QString P = R + "/pe";
        QDir().mkpath(P + "/Projects/maestro");
        QDir().mkpath(P + "/Photos");
        QDir().mkpath(P + "/.secret");
        touch(P + "/pricelist.txt");
        touch(P + "/Projects/notes.md");
        const QString nat = QDir::toNativeSeparators(P) + QDir::separator();
        // aliases: resolved alone and with more behind them; real paths win
        PathAliases::set({{"work", P + "/Projects"}, {"pe", P}, {"hm", "~"}, {"tmp", QDir::tempPath()}});
        CHECK(PathAliases::resolve("work") == P + "/Projects");
        CHECK(PathAliases::resolve("WORK/maestro") == P + "/Projects/maestro");
        CHECK(PathAliases::resolve("/work\\maestro") == P + "/Projects/maestro");
        CHECK(PathAliases::resolve("hm") == QDir::homePath());
        CHECK(PathAliases::resolve("nothing").isEmpty() && PathAliases::resolve(P).isEmpty());
        CHECK(PathAliases::resolve("/tmp").isEmpty() || !QFileInfo::exists("/tmp"));   // the real /tmp wins
        CHECK(PathAliases::resolve("sftp://host/x").isEmpty() && PathAliases::resolve("~/x").isEmpty());
        // Windows (Explorer) folder names: looked up when used, as alias targets and typed directly
        const QString downloads = Platform::knownFolder("Downloads");
        CHECK(!downloads.isEmpty() && downloads == QDir::fromNativeSeparators(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)));
        CHECK(Platform::knownFolder(" local   APPDATA") == Platform::knownFolder("localappdata") && !Platform::knownFolder("LocalAppData").isEmpty());
        CHECK(Platform::knownFolder("Temp") == QDir::tempPath() && Platform::knownFolder("NoSuchFolder").isEmpty());
        CHECK(PathAliases::expandTarget("shell:Downloads") == downloads && PathAliases::expandTarget("shell:downloads/x/y") == downloads + "/x/y");
        CHECK(PathAliases::expandTarget("shell:NoSuchFolder") == "shell:NoSuchFolder");
        CHECK(PathAliases::resolve("SHELL:Downloads\\sub") == downloads + "/sub" && PathAliases::resolve("shell:Nope").isEmpty());
        PathAliases::set({{"dl", "shell:Downloads"}});
        CHECK(PathAliases::resolve("dl") == downloads && PathAliases::resolve("dl/a") == downloads + "/a");
        {
            const QList<PathAliases::Alias> defs = PathAliases::defaults();
            CHECK(defs.value(0) == (PathAliases::Alias{"home", "~"}));
            CHECK(defs.contains(PathAliases::Alias{"downloads", "shell:Downloads"}) && defs.contains(PathAliases::Alias{"photos", "shell:Pictures"}));
            for (const PathAliases::Alias& a : defs) CHECK(QFileInfo(PathAliases::expandTarget(a.path)).isAbsolute());
#ifdef Q_OS_WIN
            CHECK(defs.contains(PathAliases::Alias{"startup", "shell:Startup"}));
#endif
        }
        // environment variables: typed into a path field, in alias targets and in commands (expandTarget)
        qputenv("MAESTRO_TEST_DIR", QDir::toNativeSeparators(P).toLocal8Bit());
#ifdef Q_OS_WIN
        const QString var = "%MAESTRO_TEST_DIR%", unset = "%MAESTRO_NOT_SET%";
        CHECK(PathAliases::expandVariables("\\\\server\\c$\\x") == "\\\\server\\c$\\x");   // $ is no variable here
#else
        const QString var = "$MAESTRO_TEST_DIR", unset = "$MAESTRO_NOT_SET";
        CHECK(PathAliases::expandVariables("${MAESTRO_TEST_DIR}/a") == P + "/a");
#endif
        CHECK(PathAliases::expandVariables(var + "/Projects") == QDir::toNativeSeparators(P) + "/Projects");
        CHECK(PathAliases::expandVariables(unset + "/x") == unset + "/x");   // not set: stays as written
        CHECK(PathAliases::resolve(var + "\\Projects") == P + "/Projects" && PathAliases::resolve(" " + var + " ") == P);
        CHECK(PathAliases::resolve(unset).isEmpty() && PathAliases::expandTarget(var + "/x") == QDir::toNativeSeparators(P) + "/x");
        PathAliases::set({{"envwork", var + "/Projects"}});
        CHECK(PathAliases::resolve("envwork/maestro") == P + "/Projects/maestro");
        {
            FilePane pane(R);
            pane.goTo(var + "/Projects");
            CHECK(pane.path() == P + "/Projects");
        }
        qunsetenv("MAESTRO_TEST_DIR");
        PathAliases::set({{"work", P + "/Projects"}, {"pe", P}, {"hm", "~"}, {"tmp", QDir::tempPath()}});
        CHECK(PathEdit::listFolder(P).size() == 5);

        FilePane pane(P);
        pane.resize(700, 400);
        pane.show();
        settle(50);
        pane.editPath();
        auto* edit = pane.findChild<PathEdit*>("pathEdit");
        CHECK(edit && pane.editingPath());
        // typing: the best match in gray (folders first, the typed spelling first), Tab takes it
        edit->selectAll();
        QTest::keyClicks(edit, nat + "p");
        CHECK(waitFor([&] { return !edit->ghostText().isEmpty(); }));
        CHECK(edit->text() == nat + "p");   // the gray part is not text
        CHECK(edit->matchCount() == 3);     // Photos, Projects, pricelist.txt (no hidden ones)
        CHECK(edit->ghostText() == "ricelist.txt" || edit->ghostText() == "hotos");
        QTest::keyClick(edit, Qt::Key_R);
        CHECK(edit->matchCount() == 2 && edit->ghostText() == "ojects");   // folders before files
        QTest::keyClick(edit, Qt::Key_Down);   // the next match
        CHECK(edit->ghostText() == "icelist.txt" && edit->proposal() == nat + "pricelist.txt");
        QTest::keyClick(edit, Qt::Key_Up);
        QTest::keyClick(edit, Qt::Key_Tab);
        CHECK(edit->text() == nat + "Projects" + QDir::separator());
        CHECK(QApplication::focusWidget() == edit);   // Tab did not move the focus
        // inside the folder: its content once read
        QTest::keyClick(edit, Qt::Key_M);
        CHECK(waitFor([&] { return edit->ghostText() == "aestro"; }));
        QTest::keyClick(edit, Qt::Key_Right);   // Right at the end takes it too
        CHECK(edit->text() == nat + "Projects" + QDir::separator() + "maestro" + QDir::separator());
        // hidden names only when a dot is typed
        edit->selectAll();
        QTest::keyClicks(edit, nat + ".");
        CHECK(waitFor([&] { return edit->ghostText() == "secret"; }));
        // nothing matches: no proposal, Tab behaves as usual
        edit->selectAll();
        QTest::keyClicks(edit, nat + "zzz");
        settle(50);
        CHECK(edit->ghostText().isEmpty() && !edit->acceptProposal());
        // aliases are proposed with where they lead; Tab puts in the path
        edit->selectAll();
        QTest::keyClicks(edit, "wo");
        CHECK(edit->ghostText() == "rk" && edit->hintText().contains(QDir::toNativeSeparators(P + "/Projects")));
        QTest::keyClick(edit, Qt::Key_Tab);
        CHECK(edit->text() == QDir::toNativeSeparators(P + "/Projects") + QDir::separator());
        // and alias paths with more behind them: completed inside the alias's folder, Enter goes there
        edit->selectAll();
        QTest::keyClicks(edit, "work/no");
        CHECK(waitFor([&] { return edit->ghostText() == "tes.md"; }));
        edit->selectAll();
        QTest::keyClicks(edit, "work/maestro");
        QTest::keyClick(edit, Qt::Key_Return);
        CHECK(pane.path() == QDir::cleanPath(P + "/Projects/maestro"));
        pane.editPath();
        edit->selectAll();
        QTest::keyClicks(edit, "pe");
        QTest::keyClick(edit, Qt::Key_Return);
        CHECK(pane.path() == QDir::cleanPath(P));
        // a text set by the program shows no proposal
        edit->setText(nat + "p");
        CHECK(edit->ghostText().isEmpty());

        // kept in the config; Preferences > General > Path Aliases edits them
        DisplayConfig dc;
        CHECK(!dc.pathAliases.isEmpty() && dc.pathAliases.first().name == "home");
        dc.pathAliases = {{"w", "~/work"}, {"old", "~/old", false}};   // the second switched off
        CHECK(DisplayConfig::fromJson(dc.toJson()).pathAliases == dc.pathAliases);
        CHECK(dc.toJson().value("aliases").toArray().at(1).toObject().value("disabled").toBool()
              && !dc.toJson().value("aliases").toArray().at(0).toObject().contains("disabled"));
        dc.pathAliases.clear();
        CHECK(DisplayConfig::fromJson(dc.toJson()).pathAliases.isEmpty());   // all removed stays removed
        CHECK(DisplayConfig::fromJson(QJsonObject()).pathAliases == DisplayConfig::defaultPathAliases());
        {
            PreferencesDialog dlg;
            dlg.showPage("aliases");
            auto* table = dlg.findChild<QTableWidget*>("aliasTable");
            CHECK(table && table->rowCount() == DisplayConfig::load().pathAliases.size());
            dlg.findChild<QPushButton*>("aliasAdd")->click();
            const int r = table->rowCount() - 1;
            table->item(r, 0)->setText("/proj");
            table->item(r, 1)->setText(QDir::toNativeSeparators(P + "/Projects"));
            dlg.apply();
        }
        CHECK(DisplayConfig::load().pathAliases.last() == (DisplayConfig::PathAlias{"proj", P + "/Projects"}));
        CHECK(PathAliases::resolve("proj/maestro") == P + "/Projects/maestro");
        {   // unchecked: kept in the list, unknown to the path field. The check boxes are there in expert
            // mode only: ticked here, the alias switched off, and expert mode off again before Apply
            PreferencesDialog dlg;
            dlg.showPage("aliases");
            auto* table = dlg.findChild<QTableWidget*>("aliasTable");
            auto* expert = dlg.findChild<QCheckBox*>("expertMode");
            CHECK(table && expert && !expert->isChecked());
            QTableWidgetItem* it = table ? table->item(table->rowCount() - 1, 0) : nullptr;
            CHECK(it && !it->data(Qt::CheckStateRole).isValid());   // no check box
            if (expert) expert->setChecked(true);
            CHECK(it && (it->flags() & Qt::ItemIsUserCheckable) && it->checkState() == Qt::Checked);
            if (it) it->setCheckState(Qt::Unchecked);
            if (expert) expert->setChecked(false);
            CHECK(it && !it->data(Qt::CheckStateRole).isValid() && it->toolTip().contains("Off"));   // grey, no box
            dlg.apply();
        }
        CHECK(!DisplayConfig::load().expertMode);
        CHECK(DisplayConfig::load().pathAliases.last() == (DisplayConfig::PathAlias{"proj", P + "/Projects", false}));
        CHECK(PathAliases::resolve("proj/maestro") != P + "/Projects/maestro");
        {
            PreferencesDialog dlg;
            dlg.findChild<QPushButton*>("aliasDefaults")->click();
            dlg.apply();
        }
        CHECK(DisplayConfig::load().pathAliases == DisplayConfig::defaultPathAliases());
        pane.close();
    }

    // ------------------------------------------------------------ tab context menu, lock, own names, folder icons
    {
        const QString T = R + "/tabs";
        QDir().mkpath(T + "/one");
        QDir().mkpath(T + "/two");
        QDir().mkpath(T + "/plain");
        Window* l = Window::openNew(T + "/one");
        CHECK(waitFor([&] { return l->isVisible(); }));
        TabArea* ta = l->tabs();
        CHECK(ta->count() == 1 && ta->barShown());   // hiding a lone tab is off by default
        ta->setHideSingle(true);
        CHECK(!ta->barShown());
        l->runCommand("tab.new", {});
        CHECK(ta->count() == 2 && ta->barShown());
        l->runCommand("tab.close", {});
        CHECK(ta->count() == 1 && !ta->barShown());
        ta->setHideSingle(false);
        CHECK(ta->barShown());

        // right-click on a tab: the context menu (default binding since config version 16)
        CHECK(DisplayConfig::defaults().mouseAction("tab", "right").command == "tab.contextMenu");
        QStringList entries;
        InternalCommands::setMenuHook([&](QMenu* m) {
            entries.clear();
            for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->objectName() + (a->isEnabled() ? "" : "-");
        });
        l->runCommand("tab.contextMenu", {});
        CHECK(entries == QStringList({"tab.rename", "tab.resetName-", "tab.duplicate", "tab.lock", "tab.new", "tab.close",
                                      "tab.closeOthers-", "tab.closeRight-"}));

        // rename: own label, kept until reset; the folder name again means "no label"
        FolderTab* t = l->currentTab();
        l->runCommand("tab.rename", {{"name", "  Work  "}});
        CHECK(t->label() == "Work" && ta->tabText(0) == "Work");
        t->source()->goTo(T + "/two");
        CHECK(waitFor([&] { return t->source()->path() == T + "/two"; }));
        CHECK(ta->tabText(0) == "Work");   // the label stays while the folder changes
        l->runCommand("tab.contextMenu", {});
        CHECK(entries.contains("tab.resetName"));
        l->runCommand("tab.resetName", {});
        CHECK(t->label().isEmpty() && ta->tabText(0) == "two");
        l->runCommand("tab.rename", {{"name", "two"}});
        CHECK(t->label().isEmpty());

        // duplicate: same folder, same label, right after it, not locked
        l->runCommand("tab.rename", {{"name", "Dup"}});
        l->runCommand("tab.lock", {});
        CHECK(t->isLocked());
        l->runCommand("tab.duplicate", {});
        CHECK(ta->count() == 2 && ta->currentIndex() == 1);
        FolderTab* d = l->currentTab();
        CHECK(d != t && d->label() == "Dup" && !d->isLocked());
        CHECK(d->pane()->path() == T + "/two");

        // a locked tab cannot be closed, and going elsewhere from it opens a new tab after it
        ta->setCurrentIndex(0);
        l->runCommand("tab.close", {});
        CHECK(ta->count() == 2 && ta->widget(0) == t);
        CHECK(!ta->tabBar()->tabIcon(0).isNull());   // the padlock
        t->source()->goTo(T + "/one");
        CHECK(waitFor([&] { return ta->count() == 3; }));
        CHECK(t->source()->path() == T + "/two");    // stayed
        CHECK(ta->currentIndex() == 1 && l->currentTab()->source()->path() == T + "/one");

        // close others / to the right leave locked tabs alone
        ta->setCurrentIndex(1);
        l->runCommand("tab.closeRight", {});
        CHECK(waitFor([&] { return ta->count() == 2; }));
        ta->setCurrentIndex(1);
        l->runCommand("tab.closeOthers", {});
        settle();
        CHECK(ta->count() == 2 && ta->widget(0) == t);   // the locked one stays
        l->runCommand("tab.lock", {{"on", false}});      // current is tab 1: not locked anyway
        ta->setCurrentIndex(0);
        l->runCommand("tab.lock", {});
        CHECK(!t->isLocked());
        t->source()->goTo(T + "/one");
        CHECK(waitFor([&] { return t->source()->path() == T + "/one"; }));
        CHECK(ta->count() == 2);

        // label and lock are kept in layouts
        t->setLabel("Saved");
        t->setLocked(true);
        const QJsonObject lay = Layouts::capture(l, true);
        const QJsonObject first = lay.value("tabs").toArray().first().toObject();
        CHECK(first.value("label") == "Saved" && first.value("locked").toBool());
        t->setLocked(false);
        InternalCommands::setMenuHook({});

        // folder icons: .directory Icon= (a theme name or a picture), desktop.ini IconResource=
        CHECK(!FolderTab::lookUpIcon(T + "/plain").custom);
        {
            QFile f(T + "/one/.directory");
            CHECK(f.open(QIODevice::WriteOnly));
            f.write("[Desktop Entry]\nIcon=folder-blue\n");
        }
        FolderTab::FolderIcon fi = FolderTab::lookUpIcon(T + "/one");
        CHECK(fi.custom && fi.themeName == "folder-blue");
        {
            QImage img(16, 16, QImage::Format_ARGB32);
            img.fill(Qt::red);
            img.save(T + "/two/pic.png");
            QFile f(T + "/two/desktop.ini");
            CHECK(f.open(QIODevice::WriteOnly));
            const QString ini = "[.ShellClassInfo]\r\nIconResource=pic.png,0\r\n";
            f.write("\xFF\xFE");   // UTF-16 LE, as Explorer writes it
            f.write(reinterpret_cast<const char*>(ini.utf16()), ini.size() * 2);
        }
        fi = FolderTab::lookUpIcon(T + "/two");
        CHECK(fi.custom);
#ifndef Q_OS_WIN
        CHECK(!fi.image.isNull() && fi.image.pixelColor(4, 4) == QColor(Qt::red));
#endif
        // the tab shows it (mode "custom"); "off" shows nothing
        t->source()->goTo(T + "/two");
        CHECK(waitFor([&] { return !t->icon().isNull(); }));
        {
            DisplayConfig dc = DisplayConfig::load();
            dc.tabIcons = "off";
            DisplayConfig::save(dc);
            Window::applyDisplayToAll(dc);
        }
        CHECK(waitFor([&] { return t->icon().isNull(); }));
        CHECK(ta->tabBar()->tabIcon(0).isNull());

        // Preferences > File Displays > Tabs
        {
            PreferencesDialog dlg;
            dlg.showPage("tabs");
            auto* hide = dlg.findChild<QCheckBox*>("tabsHideSingle");
            auto* icons = dlg.findChild<QComboBox*>("tabIcons");
            auto* key = dlg.findChild<QKeySequenceEdit*>("newTabShortcut");
            CHECK(hide && icons && key);
            CHECK(icons->currentData() == "off");
            CHECK(key->keySequence() == QKeySequence("Ctrl+T"));
            hide->setChecked(true);
            icons->setCurrentIndex(icons->findData("all"));
            key->setKeySequence(QKeySequence("Ctrl+Alt+N"));
            dlg.apply();
        }
        const DisplayConfig dc = DisplayConfig::load();
        CHECK(dc.tabsHideSingle && dc.tabIcons == "all");
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
        CHECK(ToolbarBuilder::commandShortcut(ToolbarBuilder::loadConfig(), "tab.new") == "Ctrl+Alt+N");
        bool found = false;
        for (QAction* a : l->findChildren<QAction*>())
            if (a->shortcut() == QKeySequence("Ctrl+Alt+N")) found = true;
        CHECK(found);
        CHECK(ta->barShown());   // two tabs
        {
            PreferencesDialog dlg;
            dlg.findChild<QCheckBox*>("tabsHideSingle")->setChecked(false);
            dlg.findChild<QComboBox*>("tabIcons")->setCurrentIndex(1);
            dlg.findChild<QKeySequenceEdit*>("newTabShortcut")->setKeySequence(QKeySequence("Ctrl+T"));
            dlg.apply();
        }
        CHECK(ToolbarBuilder::commandShortcut(ToolbarBuilder::loadConfig(), "tab.new") == "Ctrl+T");
        CHECK(DisplayConfig::load().tabIcons == "custom");
        // setCommandShortcut takes the key away from any other item
        {
            QJsonObject cfg = ToolbarBuilder::defaultConfig();
            ToolbarBuilder::setCommandShortcut(cfg, "tab.new", "Ctrl+N");
            CHECK(ToolbarBuilder::commandShortcut(cfg, "tab.new") == "Ctrl+N");
            CHECK(ToolbarBuilder::commandShortcut(cfg, "file.newFolder") == "F7");   // its key without a button stays
            ToolbarBuilder::setCommandShortcut(cfg, "tab.new", "");
            CHECK(ToolbarBuilder::commandShortcut(cfg, "tab.new").isEmpty());
        }
        for (int i = 0; i < ta->count(); ++i)
            if (auto* ft = qobject_cast<FolderTab*>(ta->widget(i))) ft->setLocked(false);
        l->close();
    }

    // ------------------------------------------------------------ .ico files without Qt's qico plugin
    {
        // a hand-made icon file: a 2x2 32-bit bitmap with alpha, a 2x2 8-bit one with a mask, a 16 px PNG
        auto le16 = [](QByteArray& b, int v) { b.append(char(v & 0xff)); b.append(char((v >> 8) & 0xff)); };
        auto le32 = [&](QByteArray& b, qint64 v) { le16(b, int(v & 0xffff)); le16(b, int((v >> 16) & 0xffff)); };
        auto dib = [&](int bpp) {
            QByteArray d;
            le32(d, 40); le32(d, 2); le32(d, 4); le16(d, 1); le16(d, bpp);
            le32(d, 0); le32(d, 0); le32(d, 0); le32(d, 0); le32(d, bpp == 8 ? 2 : 0); le32(d, 0);
            if (bpp == 32) {   // bottom row first: blue, half-transparent green / top row: red, opaque white
                const uchar px[] = {255, 0, 0, 255,  0, 255, 0, 128,   0, 0, 255, 255,  255, 255, 255, 255};
                d.append(reinterpret_cast<const char*>(px), 16);
            } else {           // palette: 0 = black, 1 = yellow; rows of 4 bytes
                const uchar pal[] = {0, 0, 0, 0,  0, 255, 255, 0};
                d.append(reinterpret_cast<const char*>(pal), 8);
                const uchar px[] = {1, 0, 0, 0,   0, 1, 0, 0};
                d.append(reinterpret_cast<const char*>(px), 8);
            }
            // AND mask, 1 bit per pixel, rows of 4 bytes: bottom-right pixel transparent
            const uchar mask[] = {0x40, 0, 0, 0,  0x00, 0, 0, 0};
            d.append(reinterpret_cast<const char*>(mask), 8);
            return d;
        };
        QByteArray png;
        {
            QImage img(16, 16, QImage::Format_ARGB32);
            img.fill(Qt::magenta);
            QBuffer buf(&png);
            buf.open(QIODevice::WriteOnly);
            img.save(&buf, "PNG");
        }
        const QList<QByteArray> parts{dib(32), dib(8), png};
        QByteArray ico;
        le16(ico, 0); le16(ico, 1); le16(ico, int(parts.size()));
        qint64 off = 6 + 16 * parts.size();
        for (const QByteArray& part : parts) {
            const int w = part.startsWith("\x89PNG") ? 16 : 2;
            ico.append(char(w)); ico.append(char(w)); ico.append(char(0)); ico.append(char(0));
            le16(ico, 1); le16(ico, 32); le32(ico, part.size()); le32(ico, off);
            off += part.size();
        }
        for (const QByteArray& part : parts) ico += part;

        CHECK(IcoReader::isIco(ico) && !IcoReader::isIco("\x89PNG\r\n"));
        const QList<QImage> imgs = IcoReader::fromData(ico);
        CHECK(imgs.size() == 3);
        if (imgs.size() == 3) {
            CHECK(imgs[0].width() == 16 && imgs[0].pixelColor(3, 3) == QColor(Qt::magenta));   // largest first
            const QImage& a = imgs[1];   // 32-bit: its own alpha, the mask is ignored
            CHECK(a.size() == QSize(2, 2));
            CHECK(a.pixelColor(0, 0) == QColor(255, 0, 0));
            CHECK(a.pixelColor(1, 0) == QColor(255, 255, 255));
            CHECK(a.pixelColor(0, 1) == QColor(0, 0, 255));
            CHECK(a.pixelColor(1, 1).alpha() == 128 && a.pixelColor(1, 1).green() == 255);
            const QImage& b = imgs[2];   // 8-bit with palette and mask
            CHECK(b.pixelColor(0, 1) == QColor(255, 255, 0) && b.pixelColor(1, 1).alpha() == 0);
            CHECK(b.pixelColor(0, 0) == QColor(0, 0, 0) && b.pixelColor(1, 0) == QColor(255, 255, 0));
        }
        CHECK(IcoReader::fromData("not an icon").isEmpty());
        CHECK(IcoReader::fromData(ico.left(30)).isEmpty());   // cut off: nothing, no crash
        const QString icoPath = R + "/button.ico";
        {
            QFile f(icoPath);
            CHECK(f.open(QIODevice::WriteOnly));
            f.write(ico);
        }
        CHECK(IcoReader::readImage(icoPath, 2).width() == 2 && IcoReader::readImage(icoPath, 12).width() == 16);
        // as a button icon, and offered in Customize Toolbars > Icon File even without the plugin
        CHECK(Icons::fileFilters().contains("*.ico"));
        CHECK(Icons::isFile("button.ico"));
        const QIcon bi = Icons::loadFile(icoPath);
        CHECK(!bi.isNull() && bi.availableSizes().size() >= 2);
        CHECK(Thumbnailer::isImageFile(icoPath));
    }

    // ------------------------------------------------------------ preview pane: pictures, text, source code
    {
        // the built-in colouring
        CHECK(SyntaxHighlighter::languageFor("main.cpp") == "cpp" && SyntaxHighlighter::languageFor("CMakeLists.txt") == "cmake");
        CHECK(SyntaxHighlighter::languageFor("x.PY") == "python" && SyntaxHighlighter::languageFor("notes.txt").isEmpty());
        CHECK(SyntaxHighlighter::languageFor("run.ps1") == "powershell" && SyntaxHighlighter::languageFor("a.json") == "json");
        const QString code = "int main() { return 0; } // done \"x\"";
        CHECK(SyntaxHighlighter::roleAt("cpp", code, 0) == "type");          // int
        CHECK(SyntaxHighlighter::roleAt("cpp", code, 4) == "function");      // main
        CHECK(SyntaxHighlighter::roleAt("cpp", code, 13) == "keyword");      // return
        CHECK(SyntaxHighlighter::roleAt("cpp", code, 20) == "number");       // 0
        CHECK(SyntaxHighlighter::roleAt("cpp", code, 34) == "comment");      // a string inside a comment
        const QString str = "auto s = \"no // comment\"; x";
        CHECK(SyntaxHighlighter::roleAt("cpp", str, 14) == "string");        // a // inside a string
        CHECK(SyntaxHighlighter::roleAt("cpp", str, 27).isEmpty());
        const QString block = "a /* one\ntwo */ if";
        CHECK(SyntaxHighlighter::roleAt("cpp", block, 10) == "comment");     // second line, still the comment
        CHECK(SyntaxHighlighter::roleAt("cpp", block, 16) == "keyword");
        CHECK(SyntaxHighlighter::roleAt("python", "def f(): # hi", 0) == "keyword");
        CHECK(SyntaxHighlighter::roleAt("python", "def f(): # hi", 11) == "comment");
        CHECK(SyntaxHighlighter::roleAt("json", "{\"key\": \"value\"}", 2) == "type");
        CHECK(SyntaxHighlighter::roleAt("json", "{\"key\": \"value\"}", 10) == "string");
        CHECK(SyntaxHighlighter::roleAt("sql", "select * FROM t", 9) == "keyword");   // any case
        CHECK(SyntaxHighlighter::roleAt("xml", "<a href=\"x\">", 1) == "keyword");
        CHECK(SyntaxHighlighter::roleAt("xml", "<a href=\"x\">", 3) == "type");
        CHECK(SyntaxHighlighter::roleAt("", code, 0).isEmpty());

        const QString V = R + "/preview";
        QDir().mkpath(V + "/folder/sub");
        touch(V + "/folder/f.txt", 5);
        {
            QFile f(V + "/hello.cpp");
            CHECK(f.open(QIODevice::WriteOnly));
            f.write("#include <cstdio>\nint main() { return 0; }\n");
            QFile t(V + "/plain.txt");
            CHECK(t.open(QIODevice::WriteOnly));
            t.write("Gr\xc3\xbc\xc3\x9f" "e\nzwei\n");
            QFile l(V + "/latin.txt");
            CHECK(l.open(QIODevice::WriteOnly));
            l.write("Gr\xfc\xdf" "e\n");
            QFile u(V + "/wide.txt");
            CHECK(u.open(QIODevice::WriteOnly));
            const QString w = "wide text";
            u.write("\xFF\xFE");
            u.write(reinterpret_cast<const char*>(w.utf16()), w.size() * 2);
            QFile b(V + "/data.bin");
            CHECK(b.open(QIODevice::WriteOnly));
            b.write(QByteArray("AB\0\x01\x02" "CDEFGHIJKLMNOPQRSTUVWXYZ", 29));
            QImage img(300, 200, QImage::Format_RGB32);
            img.fill(Qt::green);
            img.save(V + "/pic.png");
            QImage wide(3000, 1000, QImage::Format_RGB32);   // larger than the first copy (2048)
            wide.fill(Qt::blue);
            wide.save(V + "/wide.png");
            QFile big(V + "/big.txt");
            CHECK(big.open(QIODevice::WriteOnly));
            for (int i = 0; i < 2000; ++i) big.write("0123456789012345678901234567890123456789\n");
        }
        PreviewPane::Content c = PreviewPane::load(V + "/hello.cpp");
        CHECK(c.kind == "text" && c.language == "cpp" && c.text.startsWith("#include") && !c.truncated);
        CHECK(c.info.contains("2"));   // 2 lines
        c = PreviewPane::load(V + "/plain.txt");
        CHECK(c.kind == "text" && c.language.isEmpty() && c.text.startsWith(QString::fromUtf8("Grüße")));
        c = PreviewPane::load(V + "/latin.txt");
        CHECK(c.kind == "text" && c.text.size() == 6);   // not UTF-8: read as 8-bit, 4 letters + 'e' + newline
        c = PreviewPane::load(V + "/wide.txt");
        CHECK(c.kind == "text" && c.text == "wide text" && c.info.contains("UTF-16"));
        c = PreviewPane::load(V + "/data.bin");
        CHECK(c.kind == "binary" && c.text.startsWith("00000000  41 42 00 01 02") && c.text.contains("AB..."));
        c = PreviewPane::load(V + "/pic.png");
        CHECK(c.kind == "image" && c.image.size() == QSize(300, 200) && c.info.startsWith("300 x 200"));
        // the mode buttons' modes: pictures also as picture; any file as text or hex, when asked for
        CHECK(c.modes == QStringList({"image", "text", "hex"}) && c.fullSize == QSize(300, 200));
        CHECK(PreviewPane::load(V + "/pic.png", 512 * 1024, "hex").kind == "binary");
        c = PreviewPane::load(V + "/hello.cpp", 512 * 1024, "hex");
        CHECK(c.kind == "binary" && c.text.startsWith("00000000  23 69") && c.modes == QStringList({"text", "hex"}));
        c = PreviewPane::load(V + "/data.bin", 512 * 1024, "text");   // a binary file as text: NULs as dots, not editable
        CHECK(c.kind == "text" && c.text.startsWith(QStringLiteral("AB") + QChar(0x00B7)) && c.encoding.isEmpty());
        c = PreviewPane::load(V + "/wide.png");   // a large picture: a smaller copy first, the full one for zooming
        CHECK(c.kind == "image" && c.image.width() == 2048 && c.fullSize == QSize(3000, 1000) && c.info.startsWith("3000 x 1000"));
        {
            QSize full;
            CHECK(PreviewPane::readPicture(V + "/wide.png", 8192, &full).width() == 3000 && full == QSize(3000, 1000));
        }
        c = PreviewPane::load(R + "/button.ico");
        CHECK(c.kind == "image" && c.image.width() == 16);
        c = PreviewPane::load(V + "/big.txt", 1000);
        CHECK(c.kind == "text" && c.truncated && c.text.size() == 1000);
        c = PreviewPane::load(V + "/folder");
        CHECK(c.kind == "folder" && c.text.contains("1"));
        CHECK(PreviewPane::load(V + "/missing").kind == "error");

        // in a window: View > Preview Pane follows the focused item of the source pane
        Window* l = Window::openNew(V);
        CHECK(waitFor([&] { return l->isVisible(); }));
        CHECK(l->previewDock()->isHidden());
        l->runCommand("view.preview", {});
        CHECK(!l->previewDock()->isHidden());
        PreviewPane* pv = l->preview();
        CHECK(waitFor([&] { return pv->path() == V && pv->shownKind() == "folder"; }));
        FilePane* p = l->source();
        CHECK(waitFor([&] { return p->stats().totFiles > 5; }));
        p->selectPath(V + "/hello.cpp");
        CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && pv->shownKind() == "text"; }));
        CHECK(pv->shownLanguage() == "cpp" && pv->shownText().contains("int main"));
        {   // the dock's title: the name of the item on screen, cut with "..." when it does not fit
            auto* title = l->previewDock()->findChild<QLabel*>("previewDockTitle");
            CHECK(title);
            const QSize was = l->size();
            l->resize(1400, was.height());
            l->resizeDocks({l->previewDock()}, {600}, Qt::Horizontal);   // room for the whole name beside its buttons
            CHECK(waitFor([&] { return title->text() == "hello.cpp"; }));
            CHECK(title->toolTip().isEmpty());
            title->resize(title->fontMetrics().horizontalAdvance("hel") + 4, title->height());
            CHECK(title->text() != "hello.cpp" && title->text().endsWith(QChar(0x2026)) && title->toolTip() == "hello.cpp");
            l->previewDock()->titleBarWidget()->layout()->activate();   // its own width again
            CHECK(waitFor([&] { return title->text() == "hello.cpp"; }));
            l->resize(was);
        }
        {   // the folder read again (F5): the file shown is read again too, it may have changed
            const QString f = V + "/fresh.txt";
            auto write = [&](const char* text) { QFile o(f); CHECK(o.open(QIODevice::WriteOnly)); o.write(text); };
            write("first version");
            p->refresh();
            p->selectPath(f);
            CHECK(waitFor([&] { return pv->path() == f && pv->shownText().contains("first version"); }));
            write("second version");
            settle();
            CHECK(pv->shownText().contains("first version"));
            p->refresh();
            CHECK(waitFor([&] { return pv->shownText().contains("second version"); }));
            CHECK(p->currentItemPath() == f);
            QFile::remove(f);
            p->selectPath(V + "/hello.cpp");
            CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && pv->shownText().contains("int main"); }));
        }
        {   // long texts: their start or their end (the End button; *.log at the end by itself); how much is read
            CHECK(DisplayConfig::splitPatterns("*.log; *.out,a?.txt") == QStringList({"*.log", "*.out", "a?.txt"}));
            CHECK(DisplayConfig::matchesPatterns({"*.LOG"}, "app.log") && !DisplayConfig::matchesPatterns({"*.log"}, "app.txt"));
            CHECK(DisplayConfig::defaults().previewTextKB == 512 && DisplayConfig::defaults().previewEndPatterns == QStringList{"*.log"});
            auto lines = [](int from, int to) {
                QByteArray b;
                for (int i = from; i <= to; ++i) b += "line " + QByteArray::number(i) + " of a long text\n";
                return b;
            };
            const QString log = V + "/long.log", txt = V + "/long.txt";
            for (const QString& f : {log, txt}) { QFile o(f); CHECK(o.open(QIODevice::WriteOnly)); o.write(lines(1, 2000)); }
            // load: the last 16 KB from the first whole line, or the first 16 KB
            PreviewPane::Content e = PreviewPane::load(txt, 16 * 1024, {}, true);
            CHECK(e.kind == "text" && e.fromEnd && e.truncated && e.text.startsWith("line ") && e.text.endsWith("line 2000 of a long text\n"));
            CHECK(e.text.size() <= 16 * 1024 && !e.text.contains("line 1 of"));
            PreviewPane::Content s = PreviewPane::load(txt, 16 * 1024);
            CHECK(!s.fromEnd && s.truncated && s.text.startsWith("line 1 of") && !s.text.contains("line 2000"));
            CHECK(!PreviewPane::load(txt, 1024 * 1024, {}, true).fromEnd);   // short enough: whole, from the start
            {   // UTF-16: whole characters, from the first whole line
                const QString u = V + "/long16.txt";
                QFile o(u);
                CHECK(o.open(QIODevice::WriteOnly));
                o.write("\xFF\xFE");
                o.write(reinterpret_cast<const char*>(QString::fromLatin1(lines(1, 500)).utf16()), lines(1, 500).size() * 2);
                o.close();
                const PreviewPane::Content w = PreviewPane::load(u, 8 * 1024 + 1, {}, true);
                CHECK(w.fromEnd && w.encoding == "UTF-16LE" && w.text.startsWith("line ") && w.text.endsWith("line 500 of a long text\n"));
                QFile::remove(u);
            }
            // in the window, with 16 KB: a .log starts at its end, a .txt at its start; End switches
            DisplayConfig small = DisplayConfig::load();
            const DisplayConfig before = small;
            small.previewTextKB = 16;
            CHECK(DisplayConfig::fromJson(small.toJson()).previewTextKB == 16);
            CHECK(DisplayConfig::save(small));
            Window::applyDisplayToAll(small);
            p->refresh();
            auto* endButton = l->previewDock()->findChild<QToolButton*>("previewFromEnd");   // in the dock's title
            CHECK(endButton);
            p->selectPath(log);
            CHECK(waitFor([&] { return pv->path() == log && pv->shownText().contains("line 2000 of"); }));
            CHECK(pv->showsEnd() && endButton->isVisible() && endButton->isChecked());
            auto* text = pv->findChild<QPlainTextEdit*>("previewText");
            CHECK(text->verticalScrollBar()->value() == text->verticalScrollBar()->maximum());   // at the last line
            {   // the log grows; read again: the new lines, still at the end
                QFile o(log);
                CHECK(o.open(QIODevice::Append));
                o.write(lines(2001, 2010));
            }
            p->refresh();
            CHECK(waitFor([&] { return pv->shownText().contains("line 2010 of"); }));
            CHECK(text->verticalScrollBar()->value() == text->verticalScrollBar()->maximum());
            endButton->click();                                   // its start
            CHECK(waitFor([&] { return pv->shownText().startsWith("line 1 of"); }) && !pv->showsEnd() && !endButton->isChecked());
            p->selectPath(txt);
            CHECK(waitFor([&] { return pv->path() == txt && pv->shownText().startsWith("line 1 of"); }));
            CHECK(!pv->showsEnd() && endButton->isVisible() && !endButton->isChecked());
            endButton->click();                                   // a .txt at its end, asked for
            CHECK(waitFor([&] { return pv->shownText().contains("line 2000 of"); }) && pv->showsEnd());
            p->selectPath(log);                                   // another file: as its name says again
            CHECK(waitFor([&] { return pv->path() == log && pv->shownText().contains("line 2010 of"); }) && pv->showsEnd());
            p->selectPath(V + "/hello.cpp");                      // a short text: no End
            CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && pv->shownText().contains("int main"); }));
            CHECK(!endButton->isVisible());
            {
                PreferencesDialog dlg;
                dlg.showPage("preview");
                auto* kb = dlg.findChild<QSpinBox*>("previewTextKB");
                auto* end = dlg.findChild<QLineEdit*>("previewEndPatterns");
                CHECK(kb && end && kb->value() == 16 && end->text() == "*.log");
                kb->setValue(1024);
                end->setText("*.log, *.out");
                dlg.apply();
            }
            {   // shown comma separated
                PreferencesDialog dlg;
                CHECK(dlg.findChild<QLineEdit*>("previewEndPatterns")->text() == "*.log, *.out");
            }
            const DisplayConfig now = DisplayConfig::load();
            CHECK(now.previewTextKB == 1024 && now.previewEndPatterns == QStringList({"*.log", "*.out"}));
            CHECK(DisplayConfig::fromJson(now.toJson()) == now);
            CHECK(DisplayConfig::save(before));
            Window::applyDisplayToAll(before);
            QFile::remove(log);
            QFile::remove(txt);
            p->refresh();
        }

        // wrapping and line numbers: off by default, from Preferences > Windows > Preview (DisplayConfig), also
        // switched in the preview's own menu (saved as that setting, every preview follows)
        {
            auto* text = pv->findChild<QPlainTextEdit*>("previewText");
            auto* numbers = pv->findChild<QWidget*>("previewLineNumbers");
            const DisplayConfig before = DisplayConfig::load();
            CHECK(!DisplayConfig::defaults().previewWrap && !DisplayConfig::defaults().previewLineNumbers);
            CHECK(text && numbers && !numbers->isVisible() && !pv->lineNumbers());
            DisplayConfig on = before;
            on.previewWrap = on.previewLineNumbers = true;
            CHECK(DisplayConfig::save(on));   // as Preferences' Apply does
            Window::applyDisplayToAll(on);
            settle();
            CHECK(pv->wordWrap() && pv->lineNumbers() && text->lineWrapMode() == QPlainTextEdit::WidgetWidth);
            CHECK(numbers->isVisible() && numbers->width() > 0 && text->viewport()->x() >= numbers->width());
            CHECK(DisplayConfig::fromJson(on.toJson()).previewLineNumbers && DisplayConfig::fromJson(on.toJson()).previewWrap);
            PreviewPane::storeOption(false, false);   // the menu: line numbers off, saved
            settle();
            CHECK(!numbers->isVisible() && pv->wordWrap() && !DisplayConfig::load().previewLineNumbers);
            {
                PreferencesDialog dlg(l);
                auto* wrapBox = dlg.findChild<QCheckBox*>("previewWrap");
                auto* numBox = dlg.findChild<QCheckBox*>("previewLineNumbers");
                CHECK(wrapBox && numBox && !numBox->isChecked());
                if (numBox) numBox->setChecked(true);
                CHECK(dlg.currentDisplay().previewLineNumbers);
                auto* tabBox = dlg.findChild<QSpinBox*>("previewTabWidth");   // the tab width: 1 to 16 characters
                CHECK(tabBox && tabBox->value() == 4 && tabBox->minimum() == 1 && tabBox->maximum() == 16);
                if (tabBox) tabBox->setValue(8);
                CHECK(dlg.currentDisplay().previewTabWidth == 8);
                auto* serverBox = dlg.findChild<QSpinBox*>("previewServerMB");   // files on servers: up to 10 MB
                CHECK(serverBox && serverBox->value() == 10 && serverBox->minimum() == 0);
                if (serverBox) serverBox->setValue(0);
                CHECK(dlg.currentDisplay().previewServerMB == 0);
            }
            // a tab is as wide as that many characters of the preview's font, also after zooming
            {
                const qreal space = QFontMetricsF(text->font()).horizontalAdvance(u' ');
                CHECK(qAbs(text->tabStopDistance() - 4 * space) < 0.5);
                DisplayConfig eight = before;
                eight.previewTabWidth = 8;
                pv->applyDisplay(eight);
                CHECK(qAbs(text->tabStopDistance() - 8 * space) < 0.5);
                text->zoomIn(4);
                CHECK(qAbs(text->tabStopDistance() - 8 * QFontMetricsF(text->font()).horizontalAdvance(u' ')) < 0.5);
                text->zoomOut(4);
                CHECK(DisplayConfig::fromJson(eight.toJson()).previewTabWidth == 8);
                QJsonObject wide = eight.toJson();
                wide["preview"] = QJsonObject{{"tabWidth", 99}};
                CHECK(DisplayConfig::fromJson(wide).previewTabWidth == 16);
                eight.previewServerMB = 3;
                CHECK(DisplayConfig::fromJson(eight.toJson()).previewServerMB == 3);
                DisplayConfig four = eight;
                four.previewServerMB = 4;
                CHECK(!(four == eight));   // a change Preferences applies
                pv->applyDisplay(before);
            }
            CHECK(DisplayConfig::save(before));
            Window::applyDisplayToAll(before);
            settle();
            CHECK(!pv->wordWrap() && !pv->lineNumbers() && !numbers->isVisible());
        }

        // the preview keeps its own keys (PreviewPane::ownKeys) while its text has the focus: Ctrl+A and
        // Ctrl+C select and copy the text, not the list's files (Select All, Copy Files); in the list they do
        {
            auto* text = pv->findChild<QPlainTextEdit*>("previewText");
            CHECK(text != nullptr);
            if (text) {
                l->activateWindow();
                text->setFocus();
                settle();
                const QStringList selBefore = p->selectedPaths();
                const QStringList filesBefore = FileClipboard::current().paths;
                QApplication::clipboard()->setText("before");
                QTest::keyClick(text, Qt::Key_A, Qt::ControlModifier);
                QTest::keyClick(text, Qt::Key_C, Qt::ControlModifier);
                CHECK(text->textCursor().selectedText().contains("int main"));
                CHECK(QApplication::clipboard()->text().contains("int main"));
                CHECK(p->selectedPaths() == selBefore && FileClipboard::current().paths == filesBefore);
                p->view()->setFocus();
                settle();
                QTest::keyClick(p->view(), Qt::Key_C, Qt::ControlModifier);
                CHECK(FileClipboard::current().paths == QStringList{V + "/hello.cpp"});
                QApplication::clipboard()->clear();
            }
        }

        // the mode buttons in the preview's title bar and the zoom of pictures
        {
            QDockWidget* dock = l->previewDock();
            auto* bImage = dock->findChild<QToolButton*>("previewModeImage");
            auto* bText = dock->findChild<QToolButton*>("previewModeText");
            auto* bHex = dock->findChild<QToolButton*>("previewModeHex");
            auto* zoom = dock->findChild<QToolButton*>("previewZoom");
            auto* image = pv->findChild<QWidget*>("previewImage");
            CHECK(bImage && bText && bHex && zoom && image);
            if (bImage && bText && bHex && zoom && image) {
                // pictures of the icon theme, 16 x 16; a button whose picture the theme lacks shows its word
                const QString was = Icons::theme();
                for (const QString& theme : {QStringLiteral("Maestro"), QString()}) {
                    Icons::setTheme(theme);
                    pv->applyDisplay(DisplayConfig::load());
                    for (QToolButton* b : {bImage, bText, bHex}) {
                        CHECK(b->iconSize() == QSize(16, 16) && !b->toolTip().isEmpty());
                        if (!theme.isEmpty()) CHECK(!b->icon().isNull() && b->toolButtonStyle() == Qt::ToolButtonIconOnly);
                        else CHECK(b->icon().isNull() ? b->toolButtonStyle() == Qt::ToolButtonTextOnly
                                                      : b->toolButtonStyle() == Qt::ToolButtonIconOnly);
                    }
                }
                Icons::setTheme(was);
                pv->applyDisplay(DisplayConfig::load());
                {   // a new window (the first one after a start): the theme is applied before its preview is made
                    Icons::setTheme("");
                    Window* fresh = Window::openNew(V);
                    CHECK(Icons::theme() == DisplayConfig::load().iconTheme && !Icons::theme().isEmpty());
                    auto* freshText = fresh->previewDock()->findChild<QToolButton*>("previewModeText");
                    CHECK(freshText && !freshText->icon().isNull() && freshText->toolButtonStyle() == Qt::ToolButtonIconOnly);
                    fresh->close();
                    settle();
                }
                // a text file: Text and Hex, no Image, no zoom
                CHECK(pv->mode() == "text" && bText->isVisible() && bText->isChecked() && bHex->isVisible()
                      && !bImage->isVisible() && !zoom->isVisible());
                bHex->click();
                CHECK(waitFor([&] { return pv->mode() == "hex"; }));
                CHECK(bHex->isChecked() && !bText->isChecked() && pv->shownText().startsWith("00000000  23 69"));
                // a picture: Image as well, fitted at first; the wheel zooms at the pointer, the zoom button
                // fits again, a double-click shows 100 % (here: twice, the picture fits at 100 %)
                p->selectPath(V + "/pic.png");
                CHECK(waitFor([&] { return pv->path() == V + "/pic.png" && pv->mode() == "image"; }));   // as its content says
                settle();
                CHECK(bImage->isVisible() && bImage->isChecked() && bText->isVisible() && bHex->isVisible() && zoom->isVisible());
                const double fit = pv->imageScale();
                CHECK(fit > 0 && zoom->text().contains(QString::number(qRound(fit * 100))));
                const QPointF mid = QRectF(image->rect()).center();
                QWheelEvent wheel(mid, image->mapToGlobal(mid), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                                  Qt::NoScrollPhase, false);
                QApplication::sendEvent(image, &wheel);
                CHECK(pv->imageScale() > fit && zoom->text() == QString("%1 %").arg(qRound(pv->imageScale() * 100)));   // larger (100 % passed exactly)
                zoom->click();
                CHECK(qAbs(pv->imageScale() - fit) < 1e-9);
                QTest::mouseDClick(image, Qt::LeftButton, Qt::NoModifier, mid.toPoint());
                CHECK(pv->imageScale() == (fit >= 1 ? 2.0 : 1.0));
                const double before = pv->imageScale();
                image->setFocus();
                QTest::keyClick(image, Qt::Key_Minus, Qt::ControlModifier);   // ZoomOut, kept from the window
                CHECK(pv->imageScale() < before);
                // as hex and back to the picture
                bHex->click();
                CHECK(waitFor([&] { return pv->mode() == "hex"; }));
                CHECK(bImage->isVisible() && pv->shownText().startsWith("00000000  89 50 4e 47"));   // PNG's signature
                bImage->click();
                CHECK(waitFor([&] { return pv->mode() == "image"; }));
                // the next item is shown as its content says again
                p->selectPath(V + "/hello.cpp");
                CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && pv->mode() == "text"; }));
                CHECK(!bImage->isVisible() && !zoom->isVisible());
            }
        }

        // find in the preview: Ctrl+F (file.find) with the focus in the preview; F3 / Shift+F3 / Esc
        {
            auto* text = pv->findChild<QPlainTextEdit*>("previewText");
            auto* bar = pv->findChild<QWidget*>("previewFindBar");
            auto* edit = pv->findChild<QLineEdit*>("previewFind");
            auto* count = pv->findChild<QLabel*>("previewFindCount");
            CHECK(text && bar && edit && count && pv->canFind() && bar->isHidden());
            if (text && bar && edit && count) {
                l->findPanel()->parentWidget()->hide();   // File Find closed
                l->activateWindow();
                text->setFocus();
                settle();
                l->runCommand("file.find", {});
                CHECK(!bar->isHidden() && !l->findPanel()->isVisible());
                const int n = int(pv->shownText().count("in"));   // #include, int, main
                CHECK(n >= 2);
                edit->setText("in");
                CHECK(pv->findMatches() == n && pv->findCurrent() == 1 && count->text() == QString("1 of %1").arg(n));
                // marks on the scrollbar: one per match, at its line (0..1 of the text); the selected one apart
                CHECK(pv->scrollMarks().size() == n && pv->scrollMarks().first() == 0.0 && pv->currentScrollMark() == 0.0);
                CHECK(pv->scrollMarks().last() > 0.0 && pv->scrollMarks().last() <= 1.0);
                QTest::keyClick(edit, Qt::Key_Return);
                CHECK(pv->findCurrent() == 2);
                QTest::keyClick(edit, Qt::Key_F3, Qt::ShiftModifier);
                QTest::keyClick(edit, Qt::Key_F3, Qt::ShiftModifier);   // before the first: round to the last
                CHECK(pv->findCurrent() == n);
                pv->findChild<QCheckBox*>("previewFindCase")->setChecked(true);
                edit->setText("IN");
                CHECK(pv->findMatches() == 0 && count->text() == "Not found");
                QTest::keyClick(edit, Qt::Key_Escape);
                CHECK(bar->isHidden() && text->extraSelections().isEmpty());
                CHECK(pv->scrollMarks().isEmpty() && pv->currentScrollMark() < 0);
                pv->findChild<QCheckBox*>("previewFindCase")->setChecked(false);
                // with File Find open: focus in a file list (clicked into it) -> File Find; anywhere else
                // (File Find itself, the preview) -> the preview
                l->showFind();
                p->view()->setFocus();
                settle();
                l->runCommand("file.find", {});
                CHECK(bar->isHidden() && l->findPanel()->isVisible());
                CHECK(QApplication::focusWidget() && l->findPanel()->isAncestorOf(QApplication::focusWidget()));
                l->runCommand("file.find", {});   // the focus is in File Find now
                CHECK(!bar->isHidden());
                pv->closeFind();
                text->setFocus();
                settle();
                l->runCommand("file.find", {});
                CHECK(!bar->isHidden());
                pv->closeFind();
                // focus in the list and File Find closed: File Find as before
                l->findPanel()->parentWidget()->hide();
                p->view()->setFocus();
                settle();
                l->runCommand("file.find", {});
                CHECK(bar->isHidden() && l->findPanel()->isVisible());
                l->findPanel()->parentWidget()->hide();
                // File Find's text handed over (To preview): the bar opens with it, for each text file shown
                pv->takeSearch("i[nm]", true, false);
                CHECK(!bar->isHidden() && edit->text() == "i[nm]" && pv->findIsRegex());
                {
                    int expect = 0;
                    auto it = QRegularExpression("i[nm]", QRegularExpression::CaseInsensitiveOption).globalMatch(pv->shownText());
                    while (it.hasNext()) { it.next(); ++expect; }
                    CHECK(expect > 0 && pv->findMatches() == expect && pv->findCurrent() == 1);
                }
                p->selectPath(V + "/pic.png");                  // no text: the bar goes away for now
                CHECK(waitFor([&] { return pv->shownKind() == "image"; }));
                CHECK(bar->isHidden());
                p->selectPath(V + "/plain.txt");                // text again: back with the search
                CHECK(waitFor([&] { return pv->path() == V + "/plain.txt" && pv->shownKind() == "text"; }));
                CHECK(!bar->isHidden() && edit->text() == "i[nm]");
                {   // the first match of a file shown: at the top of the preview, two lines below its edge
                    QStringList lines;
                    for (int i = 0; i < 300; ++i) lines << (i == 200 ? QStringLiteral("the needle is here") : QStringLiteral("line %1").arg(i));
                    QFile f(V + "/long.txt");
                    CHECK(f.open(QIODevice::WriteOnly) && f.write(lines.join('\n').toUtf8()) > 0);
                    f.close();
                    pv->takeSearch("needle", false, false);
                    p->selectPath(V + "/long.txt");
                    CHECK(waitFor([&] { return pv->path() == V + "/long.txt" && pv->shownKind() == "text"; }));
                    settle(100);
                    const int ls = text->fontMetrics().lineSpacing();
                    const int top = text->cursorRect().top();
                    CHECK(pv->findCurrent() == 1 && text->textCursor().selectedText() == "needle");
                    CHECK(top >= ls && top <= 3 * ls);
                    pv->takeSearch("i[nm]", true, false);
                    p->selectPath(V + "/plain.txt");
                    CHECK(waitFor([&] { return pv->path() == V + "/plain.txt"; }));
                    QFile::remove(V + "/long.txt");
                }
                pv->takeSearch("(", true, false);               // an invalid expression says so
                CHECK(count->text() == "Invalid expression" && pv->findMatches() == 0);
                pv->closeFind();                                 // closed: the next file shows no bar
                p->selectPath(V + "/hello.cpp");
                CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && pv->shownKind() == "text"; }));
                CHECK(bar->isHidden());
                pv->findChild<QCheckBox*>("previewFindRegex")->setChecked(false);
            }
        }
        // File Find keeps what was entered (find.json): a new window's panel starts with it
        {
            FindPanel* f = l->findPanel();
            f->findChild<QLineEdit*>("findNames")->setText("*.cpp");
            f->findChild<QLineEdit*>("findText")->setText("ma.n");
            f->findChild<QComboBox*>("findTextMode")->setCurrentIndex(2);   // regular expression
            f->findChild<QCheckBox*>("findCase")->setChecked(true);
            f->findChild<QCheckBox*>("findSub")->setChecked(false);
            CHECK(waitFor([] { return QFile::exists(FindPanel::stateFile()); }, 3000));   // shortly after the edits
            f->saveState();
            auto readState = [] {
                QFile s(FindPanel::stateFile());
                return s.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(s.readAll()).object() : QJsonObject();
            };
            QJsonObject st = readState();
            CHECK(st.value("names") == "*.cpp" && st.value("text") == "ma.n" && st.value("textMode") == "regex"
                  && st.value("caseSensitive").toBool() && !st.value("subfolders").toBool(true));
            Window* l2 = Window::openNew(V);
            FindPanel* f2 = l2->findPanel();
            CHECK(f2->findChild<QLineEdit*>("findNames")->text() == "*.cpp" && f2->findChild<QLineEdit*>("findText")->text() == "ma.n");
            CHECK(f2->findChild<QComboBox*>("findTextMode")->currentIndex() == 2 && f2->findChild<QCheckBox*>("findCase")->isChecked()
                  && !f2->findChild<QCheckBox*>("findSub")->isChecked());
            // a search goes into the history, offered as completions (a new panel has them too)
            l2->showFind();
            f2->start();
            CHECK(waitFor([&] { return !f2->isSearching(); }));
            st = readState();
            CHECK(st.value("history").toObject().value("names").toArray().first() == "*.cpp"
                  && st.value("history").toObject().value("texts").toArray().first() == "ma.n"
                  && !st.value("history").toObject().value("folders").toArray().isEmpty());
            auto* model = qobject_cast<QStringListModel*>(f2->findChild<QLineEdit*>("findNames")->completer()->model());
            CHECK(model && model->stringList().value(0) == "*.cpp");
            l2->close();
            settle();
            // back to empty fields for the tests further down
            f->findChild<QLineEdit*>("findNames")->clear();
            f->findChild<QLineEdit*>("findText")->clear();
            f->findChild<QComboBox*>("findTextMode")->setCurrentIndex(0);
            f->findChild<QCheckBox*>("findCase")->setChecked(false);
            f->findChild<QCheckBox*>("findSub")->setChecked(true);
            QFile::remove(FindPanel::stateFile());
            f->saveState();
            QFile::remove(FindPanel::stateFile());
        }
        // saving in the preview keeps the place in the file (it is shown again from the file)
        {
            const QString longFile = V + "/long.txt";
            {
                QFile lf(longFile);
                CHECK(lf.open(QIODevice::WriteOnly));
                for (int i = 0; i < 500; ++i) lf.write("line " + QByteArray::number(i) + "\n");
            }
            pv->showNow(longFile);
            CHECK(waitFor([&] { return pv->path() == longFile && pv->shownKind() == "text" && !pv->isLoading(); }));
            auto* text = pv->findChild<QPlainTextEdit*>("previewText");
            CHECK(pv->canEdit());
            pv->startEditing();
            QTextCursor c = text->textCursor();
            c.setPosition(text->document()->findBlockByNumber(300).position());
            text->setTextCursor(c);
            text->insertPlainText("x");
            text->verticalScrollBar()->setValue(280);
            const int v = text->verticalScrollBar()->value();
            const int pos = text->textCursor().position();
            CHECK(v == 280);
            bool reloaded = false;
            auto conn = QObject::connect(pv, &PreviewPane::loaded, [&] { reloaded = true; });
            CHECK(pv->save());
            CHECK(waitFor([&] { return reloaded; }));
            QObject::disconnect(conn);
            CHECK(!pv->isEditing() && text->verticalScrollBar()->value() == v && text->textCursor().position() == pos);
            QFile lf(longFile);
            CHECK(lf.open(QIODevice::ReadOnly) && lf.readAll().contains("xline 300"));
        }
        p->selectPath(V + "/pic.png");
        CHECK(waitFor([&] { return pv->shownKind() == "image"; }));
        CHECK(!pv->canFind() && !pv->openFind());

        // editing a text file in the preview
        {
            auto bytesOf = [](const QString& f) { QFile x(f); return x.open(QIODevice::ReadOnly) ? x.readAll() : QByteArray(); };
            auto writeBytes = [](const QString& f, const QByteArray& b) { QFile x(f); if (x.open(QIODevice::WriteOnly)) x.write(b); };
            // when a top-level widget with this name shows: act on it (once)
            auto onDialog = [](const QString& name, std::function<void(QWidget*)> act) {
                auto* t = new QTimer;
                t->setInterval(20);
                QObject::connect(t, &QTimer::timeout, [t, name, act] {
                    for (QWidget* w : QApplication::topLevelWidgets())
                        if (w->objectName() == name && w->isVisible()) { t->stop(); t->deleteLater(); act(w); return; }
                });
                t->start();
            };
            auto answer = [](QWidget* w, QMessageBox::StandardButton b) {
                if (auto* mb = qobject_cast<QMessageBox*>(w)) mb->button(b)->click();
            };
            auto* text = pv->findChild<QPlainTextEdit*>("previewText");
            QDockWidget* dock = l->previewDock();
            auto* edit = dock->findChild<QToolButton*>("previewEdit");
            auto* save = dock->findChild<QToolButton*>("previewSave");
            auto* cancel = dock->findChild<QToolButton*>("previewCancel");
            auto* title = dock->findChild<QLabel*>("previewDockTitle");   // the name (and " *") is in the dock's title
            CHECK(text && edit && save && cancel && title && !pv->findChild<QLabel*>("previewTitle"));
            // the buttons sit in the dock's title bar, next to Float and Close
            QWidget* bar = dock->titleBarWidget();
            QToolButton* flt = bar ? bar->findChild<QToolButton*>("dockFloat") : nullptr;
            QToolButton* cls = bar ? bar->findChild<QToolButton*>("dockClose") : nullptr;
            CHECK(bar && edit && bar->isAncestorOf(edit) && flt && cls && flt->isVisible() && cls->isVisible());
            CHECK(!pv->isAncestorOf(edit));
            if (flt) {
                flt->click();
                CHECK(waitFor([&] { return dock->isFloating(); }));
                flt->click();
                CHECK(waitFor([&] { return !dock->isFloating(); }));
                l->activateWindow();   // offscreen: not active again by itself; Ctrl+S needs an active window
                settle(50);
            }
            auto show = [&](const QString& f, const QString& kind) {
                p->selectPath(f);
                return waitFor([&] { return pv->path() == f && !pv->isLoading() && pv->shownKind() == kind && !pv->isEditing(); });
            };
            // pictures and binary files: no Edit
            CHECK(!pv->canEdit() && !edit->isVisible());
            CHECK(show(V + "/data.bin", "binary") && !pv->canEdit());
            // while the next item loads, the text still on screen is the previous one's: no Edit for it
            CHECK(show(V + "/hello.cpp", "text") && pv->canEdit());
            pv->showNow(V + "/plain.txt");
            CHECK(pv->isLoading() && !pv->canEdit() && !edit->isVisible());
            pv->startEditing();
            CHECK(!pv->isEditing());
            CHECK(waitFor([&] { return !pv->isLoading(); }));
            // a UTF-8 file with CRLF line ends and a BOM: edited and written back the same way
            writeBytes(V + "/crlf.txt", "\xEF\xBB\xBF" "one\r\ntwo\r\n");
            CHECK(waitFor([&] { return p->isFolder(V) && QFileInfo::exists(V + "/crlf.txt"); }));
            CHECK(show(V + "/crlf.txt", "text"));
            CHECK(pv->canEdit() && edit->isVisible() && !save->isVisible() && text->isReadOnly());
            edit->click();
            CHECK(pv->isEditing() && !text->isReadOnly() && save->isVisible() && cancel->isVisible() && !edit->isVisible());
            CHECK(!save->isEnabled());   // nothing changed yet
            text->moveCursor(QTextCursor::End);
            text->insertPlainText(QStringLiteral("thr") + QChar(0xA0) + QStringLiteral("ee\n"));
            CHECK(pv->isModified() && save->isEnabled() && pv->title().endsWith(" *"));
            CHECK(title->toolTip().endsWith(" *") || title->text().endsWith(" *"));
            save->click();
            CHECK(waitFor([&] { return !pv->isEditing() && pv->shownKind() == "text"; }));
            CHECK(bytesOf(V + "/crlf.txt") == QByteArray("\xEF\xBB\xBF" "one\r\ntwo\r\nthr\xC2\xA0" "ee\r\n"));
            CHECK(waitFor([&] { return pv->shownText().contains("two\nthr") && pv->shownText().contains("ee"); }));   // shown again from the file
            CHECK(!pv->title().endsWith(" *") && !title->text().endsWith(" *"));
            // UTF-16: stays UTF-16 with its BOM; Ctrl+S saves
            CHECK(show(V + "/wide.txt", "text"));
            edit->click();
            text->moveCursor(QTextCursor::End);
            text->insertPlainText(QStringLiteral(" ä"));
            QTest::keyClick(text, Qt::Key_S, Qt::ControlModifier);
            CHECK(waitFor([&] { return !pv->isEditing(); }));
            const QString wide = QStringLiteral("wide text ä");
            CHECK(bytesOf(V + "/wide.txt") == QByteArray("\xFF\xFE") + QByteArray(reinterpret_cast<const char*>(wide.utf16()), wide.size() * 2));
            // Cancel: the file and the text stay as they were
            CHECK(show(V + "/plain.txt", "text"));
            const QByteArray plainBefore = bytesOf(V + "/plain.txt");
            edit->click();
            text->insertPlainText("XXX");
            cancel->click();
            CHECK(!pv->isEditing() && !pv->shownText().contains("XXX") && bytesOf(V + "/plain.txt") == plainBefore);
            // another item chosen with unsaved changes: Keep Editing stays (and asks no more), Cancel then follows
            edit->click();
            text->insertPlainText("YYY");
            int asked = 0;
            onDialog("previewUnsaved", [&](QWidget* w) { ++asked; answer(w, QMessageBox::Cancel); });
            p->selectPath(V + "/hello.cpp");
            CHECK(waitFor([&] { return asked == 1; }));
            settle(300);
            CHECK(pv->isEditing() && pv->path() == V + "/plain.txt" && text->toPlainText().contains("YYY"));
            p->selectPath(V + "/pic.png");   // still editing: no second question
            settle(300);
            CHECK(asked == 1 && pv->isEditing());
            cancel->click();
            CHECK(waitFor([&] { return pv->path() == V + "/pic.png" && pv->shownKind() == "image"; }));   // the last one chosen
            CHECK(bytesOf(V + "/plain.txt") == plainBefore);
            // Discard: on to the other item, the file unchanged
            CHECK(show(V + "/plain.txt", "text"));
            edit->click();
            text->insertPlainText("ZZZ");
            onDialog("previewUnsaved", [&](QWidget* w) { answer(w, QMessageBox::Discard); });
            p->selectPath(V + "/hello.cpp");
            CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && pv->shownKind() == "text" && !pv->isEditing(); }));
            CHECK(bytesOf(V + "/plain.txt") == plainBefore);
            // Save from the question: written, then the other item
            CHECK(show(V + "/plain.txt", "text"));
            edit->click();
            text->moveCursor(QTextCursor::End);
            text->insertPlainText("saved\n");
            onDialog("previewUnsaved", [&](QWidget* w) { answer(w, QMessageBox::Save); });
            p->selectPath(V + "/hello.cpp");
            CHECK(waitFor([&] { return pv->path() == V + "/hello.cpp" && !pv->isEditing(); }));
            CHECK(bytesOf(V + "/plain.txt") == plainBefore + "saved\n");
            // changed by another program meanwhile: overwriting it is asked, No keeps the file
            CHECK(show(V + "/plain.txt", "text"));
            edit->click();
            text->insertPlainText("mine");
            QTest::qWait(1100);   // a later modification time
            writeBytes(V + "/plain.txt", "theirs\n");
            bool warned = false;
            onDialog("previewChangedOnDisk", [&](QWidget* w) { warned = true; answer(w, QMessageBox::No); });
            save->click();
            CHECK(warned && pv->isEditing() && bytesOf(V + "/plain.txt") == "theirs\n");
            // closing the window with unsaved changes: Keep Editing keeps the window open
            onDialog("previewUnsaved", [&](QWidget* w) { answer(w, QMessageBox::Cancel); });
            l->close();
            settle(100);
            CHECK(l->isVisible() && pv->isEditing());
            cancel->click();
            CHECK(!pv->isEditing());
            writeBytes(V + "/plain.txt", plainBefore);
            CHECK(show(V + "/pic.png", "image"));   // where the test below expects it
            // Close in the title bar hides the pane like the standard one
            if (cls) {
                cls->click();
                CHECK(waitFor([&] { return dock->isHidden(); }));
                l->runCommand("view.preview", {});
                CHECK(waitFor([&] { return !dock->isHidden(); }));
            }
        }
        l->runCommand("view.preview", {});
        CHECK(l->previewDock()->isHidden());
        p->selectPath(V + "/plain.txt");
        settle(300);
        CHECK(pv->path() == V + "/pic.png");   // hidden: not loading anything
        l->close();
    }

    // ------------------------------------------------------------ dual pane: a tab row per side, active side
    {
        const QString D = R + "/dual";
        QDir().mkpath(D + "/left");
        QDir().mkpath(D + "/right");
        QDir().mkpath(D + "/other");
        touch(D + "/left/doc.txt", 7);
        Window* l = Window::openNew(D + "/left");
        CHECK(waitFor([&] { return l->isVisible(); }));
        CHECK(!l->isDual() && l->tabs(1)->isHidden() && l->activeSide() == 0);
        l->runCommand("layout.dual", {});
        CHECK(l->isDual() && l->tabs(1)->isVisible() && l->tabs(1)->count() == 1);
        FolderTab* lt = l->currentTab(0);
        FolderTab* rt = l->currentTab(1);
        CHECK(lt && rt && lt != rt);
        CHECK(rt->pane()->path() == D + "/left");           // starts where the left side is
        // both sides are the same kind of tab and pane
        CHECK(QString(lt->metaObject()->className()) == rt->metaObject()->className());
        CHECK(l->source() == lt->pane() && l->dest() == rt->pane());
        CHECK(lt->pane()->isActive() && !rt->pane()->isActive());
        rt->pane()->goTo(D + "/right");
        CHECK(waitFor([&] { return rt->pane()->path() == D + "/right"; }));
        // each side has its own status bar under its file display, with its own numbers
        {
            QStatusBar* lb = l->statusBarOf(0);
            QStatusBar* rb = l->statusBarOf(1);
            CHECK(lb && rb && lb != rb && lb->isVisible() && rb->isVisible());
            CHECK(rb->parentWidget() == l->findChild<QWidget*>("rightSide"));
            CHECK(rb->mapTo(l, QPoint(0, 0)).x() == l->tabs(1)->mapTo(l, QPoint(0, 0)).x());   // lines up with its side
            CHECK(rb->mapTo(l, QPoint(0, 0)).y() > l->tabs(1)->mapTo(l, QPoint(0, 0)).y());   // below it
            // the same height and line: no hidden item (the administrator note) makes the left one higher
            CHECK(lb->height() == rb->height() && lb->mapTo(l, QPoint(0, 0)).y() == rb->mapTo(l, QPoint(0, 0)).y());
            CHECK(!AdminMode::active() && !lb->findChild<QWidget*>("adminEnd")->isVisible());
            CHECK(l->statusInfo(0).dir == QDir::toNativeSeparators(D + "/left") && l->statusInfo(1).dir == QDir::toNativeSeparators(D + "/right"));
            CHECK(waitFor([&] { return l->statusInfo(0).totFiles == 1 && l->statusInfo(1).totFiles == 0; }));
            CHECK(l->statusInfo(0).dest == QDir::toNativeSeparators(D + "/right"));   // the other side is the destination
            CHECK(waitFor([&] { return l->statusSections(0)->visibleSectionTexts().join('|').contains("[file] 0 / 1")
                                    && l->statusSections(1)->visibleSectionTexts().join('|').contains("[dir] 0 / 0"); }));
            CHECK(l->statusInfo(1).diskFree >= 0 || waitFor([&] { return l->statusInfo(1).diskFree >= 0; }));   // free space per side
            if (Window::sourceWindow() == l) CHECK(l->statusInfo(0).windowState == "SOURCE" && l->statusInfo(1).windowState == "DEST");
            // a message goes to the active side's bar
            l->showMessage("only left");
            CHECK(lb->currentMessage() == "only left" && rb->currentMessage().isEmpty());
            lb->clearMessage();
        }

        // clicking into the right side makes it the SOURCE; the path field colours follow
        emit rt->pane()->activated();
        CHECK(l->activeSide() == 1 && l->source() == rt->pane() && l->dest() == lt->pane());
        CHECK(rt->pane()->isActive() && !lt->pane()->isActive());
        CHECK(l->tabs() == l->tabs(1));
        emit l->tabs(0)->barPressed();                      // a click on the left tab row
        CHECK(l->activeSide() == 0);
        emit rt->pane()->activated();

        // tabs on the right side: new tab, rename, lock - the same commands act on the active side
        l->runCommand("tab.new", {});
        CHECK(l->tabs(1)->count() == 2 && l->tabs(0)->count() == 1);
        FolderTab* rt2 = l->currentTab(1);
        CHECK(rt2 != rt && l->currentTab() == rt2 && rt2->pane()->path() == D + "/right");
        l->runCommand("tab.rename", {{"name", "Right Two"}});
        CHECK(rt2->label() == "Right Two" && l->tabs(1)->tabText(1) == "Right Two" && lt->label().isEmpty());
        l->runCommand("tab.lock", {});
        CHECK(rt2->isLocked());
        rt2->pane()->goTo(D + "/other");                    // locked: a new tab, on the same side
        CHECK(waitFor([&] { return l->tabs(1)->count() == 3; }));
        CHECK(l->tabs(0)->count() == 1 && l->currentTab(1)->pane()->path() == D + "/other");
        rt2->setLocked(false);
        // the tab menu on the right side (right-click there)
        QStringList entries;
        InternalCommands::setMenuHook([&](QMenu* m) { entries.clear(); for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->objectName(); });
        emit l->tabs(0)->tabMouseAction(0, "right");
        CHECK(l->activeSide() == 0 && entries.contains("tab.lock"));
        emit l->tabs(1)->tabMouseAction(2, "right");
        CHECK(l->activeSide() == 1 && l->tabs(1)->currentIndex() == 2);
        // the keyboard focus goes along with the coloured side: when a dialog (Connect to Server) closes, the focus
        // comes back and must not make the other side active again; also after Duplicate Tab from the tab menu
        {
            InternalCommands::setMenuHook([](QMenu*) {});
            l->activateWindow();
            CHECK(QTest::qWaitForWindowActive(l));
            emit lt->pane()->activated();
            lt->pane()->currentView()->setFocus();
            CHECK(l->activeSide() == 0 && lt->pane()->isAncestorOf(QApplication::focusWidget()));
            emit l->tabs(1)->tabMouseAction(2, "right");              // right-click on a tab of the other side
            CHECK(l->activeSide() == 1 && l->source() == l->currentTab(1)->pane());
            l->runCommand("tab.duplicate", {});
            FolderTab* dup = l->currentTab(1);
            CHECK(l->tabs(1)->count() == 4 && l->tabs(1)->currentIndex() == 3 && dup->pane()->isActive());
            CHECK(dup->pane()->isAncestorOf(QApplication::focusWidget()));
            QDialog dlg(l);
            QTimer::singleShot(0, &dlg, &QDialog::accept);
            dlg.exec();
            QCoreApplication::processEvents();
            CHECK(l->activeSide() == 1 && l->source() == dup->pane() && dup->pane()->isActive() && !lt->pane()->isActive());
            l->runCommand("tab.close", {});
            CHECK(l->tabs(1)->count() == 3 && l->tabs(1)->currentIndex() == 2);
        }
        InternalCommands::setMenuHook({});

        // copying goes from the active side to the other one
        emit lt->pane()->activated();
        CHECK(l->dest() == l->currentTab(1)->pane());
        l->runCommand("Copy", {{"files", QStringList{D + "/left/doc.txt"}}});
        CHECK(waitFor([&] { return QFileInfo::exists(D + "/other/doc.txt"); }, 8000));

        // a tab moves from one side to the other (also by dragging it there)
        CHECK(l->moveTabToSide(l->currentTab(1), 0));
        CHECK(l->tabs(0)->count() == 2 && l->tabs(1)->count() == 2 && l->activeSide() == 0);
        CHECK(!l->moveTabToSide(l->currentTab(1), 1));      // already there

        // a layout keeps both sides
        const QJsonObject lay = Layouts::capture(l, true);
        CHECK(lay.value("dual").toBool() && lay.value("tabs").toArray().size() == 2 && lay.value("rightTabs").toArray().size() == 2);
        CHECK(lay.value("rightTabs").toArray().at(1).toObject().value("label") == "Right Two");

        // dual off hides the right side but keeps its tabs; on again brings them back
        l->runCommand("layout.toggleDual", {});
        CHECK(!l->isDual() && l->tabs(1)->isHidden() && l->activeSide() == 0 && l->tabs(1)->count() == 2);
        CHECK(l->dest() != lt->pane());                     // no other side now: another window, or none
        l->runCommand("layout.toggleDual", {});
        CHECK(l->isDual() && l->tabs(1)->count() == 2);

        // closing the right side's last tabs turns dual off
        emit l->currentTab(1)->pane()->activated();
        l->runCommand("tab.close", {});
        l->runCommand("tab.close", {});
        CHECK(!l->isDual() && l->tabs(1)->count() == 0 && l->activeSide() == 0);

        Layouts::apply(l, lay);
        CHECK(l->isDual() && l->tabs(0)->count() == 2 && l->tabs(1)->count() == 2);
        CHECK(l->currentTab(1)->label() == "Right Two" || l->tabs(1)->tabText(1) == "Right Two");
        // a layout from earlier versions (two panes inside one tab)
        Layouts::apply(l, QJsonObject{{"tabs", QJsonArray{QJsonObject{{"path", D + "/left"}, {"right", D + "/right"}}}}});
        settle(50);
        CHECK(l->isDual() && l->tabs(0)->count() == 1 && l->tabs(1)->count() == 1);
        CHECK(l->currentTab(1)->pane()->path() == D + "/right");

        // path field colours: Preferences > File Displays > Dual Pane
        CHECK(FilePane::pathColor(true, false) == QApplication::palette().color(QPalette::Highlight));
        {
            PreferencesDialog dlg;
            dlg.showPage("dualpane");
            auto* b = dlg.findChild<QToolButton*>("pathColor_activeBorder");
            auto* bg = dlg.findChild<QToolButton*>("pathColor_inactiveBackground");
            CHECK(b && bg && dlg.findChild<QLineEdit*>("pathPreviewActive"));
            b->setProperty("color", "#ff0000");
            bg->setProperty("color", "#eeeeee");
            dlg.apply();
        }
        DisplayConfig dc = DisplayConfig::load();
        CHECK(dc.pathActiveBorder == "#ff0000" && dc.pathInactiveBack == "#eeeeee" && dc.pathActiveBack.isEmpty());
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
        CHECK(FilePane::pathColor(true, false) == QColor(Qt::red));
        // the colours are on the frame around the path field and its buttons
        auto* activeEdit = l->source()->findChild<QWidget*>("pathFrame");
        auto* otherEdit = l->dest()->findChild<QWidget*>("pathFrame");
        CHECK(activeEdit && activeEdit->styleSheet().contains("#ffff0000"));
        CHECK(otherEdit && otherEdit->styleSheet().contains("#ffeeeeee") && !otherEdit->styleSheet().contains("#ffff0000"));
        {
            PreferencesDialog dlg;
            dlg.findChild<QToolButton*>("pathColorReset_activeBorder")->click();
            dlg.findChild<QToolButton*>("pathColorReset_inactiveBackground")->click();
            dlg.apply();
        }
        CHECK(DisplayConfig::load().pathActiveBorder.isEmpty() && !activeEdit->styleSheet().contains("#ffff0000"));
        CHECK(DisplayConfig::fromJson(QJsonObject{{"pathColors", QJsonObject{{"activeBorder", "not a colour"}}}}).pathActiveBorder.isEmpty());

        // backdrops: Preferences > Windows > Backdrops
        {
            const QString pic = D + "/backdrop.png";
            QImage red(40, 20, QImage::Format_RGB32);
            red.fill(Qt::red);
            CHECK(red.save(pic));
            CHECK(!DisplayConfig::load().fileBackdrop.isOn() && DisplayConfig::load().fileBackdrop.opacity == 25);
            {
                PreferencesDialog dlg;
                dlg.showPage("backdrops");
                auto* image = dlg.findChild<QLineEdit*>("backdropImage_files");
                auto* mode = dlg.findChild<QComboBox*>("backdropMode_files");
                auto* opacity = dlg.findChild<QSpinBox*>("backdropOpacity_files");
                CHECK(image && mode && opacity && dlg.findChild<QLineEdit*>("backdropImage_window"));
                CHECK(!mode->isEnabled());   // nothing to place without a picture
                image->setText(QDir::toNativeSeparators(pic));
                CHECK(mode->isEnabled());
                mode->setCurrentIndex(mode->findData("stretch"));
                opacity->setValue(100);
                dlg.findChild<QLineEdit*>("backdropImage_window")->setText(QDir::toNativeSeparators(pic));
                dlg.apply();
            }
            dc = DisplayConfig::load();
            CHECK(dc.fileBackdrop == (Backdrop::Spec{pic, "stretch", 100}));
            CHECK(dc.windowBackdrop.image == pic && dc.windowBackdrop.mode == "fill" && dc.windowBackdrop.opacity == 100);
            CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
            CHECK(Backdrop::get(Backdrop::FileDisplay) == dc.fileBackdrop && Backdrop::get(Backdrop::WindowFrame) == dc.windowBackdrop);
            // the file display shows it where no row is drawn (bottom right corner)
            if (auto* fv = l->source()->findChild<FileView*>()) {
                fv->resize(400, 300);
                const QImage shot = fv->viewport()->grab().toImage();
                CHECK(QColor(shot.pixel(shot.width() - 3, shot.height() - 3)) == QColor(Qt::red));
            } else CHECK(false);
            // bad values keep the defaults; "fit" leaves the background colour at the sides
            const Backdrop::Spec bad = Backdrop::Spec::fromJson(QJsonObject{{"image", pic}, {"mode", "sideways"}, {"opacity", 900}}, Backdrop::Spec{});
            CHECK(bad.mode == "fill" && bad.opacity == 100);
            QImage canvas(100, 20, QImage::Format_RGB32);
            {
                QPainter p(&canvas);
                CHECK(Backdrop::paint(p, canvas.rect(), Backdrop::Spec{pic, "fit", 100}, Qt::white));
                CHECK(!Backdrop::paint(p, QRect(0, 0, 10, 10), Backdrop::Spec{D + "/missing.png", "fit", 100}, Qt::white));
            }
            CHECK(QColor(canvas.pixel(50, 10)) == QColor(Qt::red) && QColor(canvas.pixel(2, 10)) == QColor(Qt::white));
            // back to none
            QJsonObject cfg = ToolbarBuilder::loadConfig();
            QJsonObject disp = cfg["display"].toObject();
            disp.remove("backdrops");
            cfg["display"] = disp;
            CHECK(ToolbarBuilder::saveUserConfig(cfg));
            DisplayConfig::load().applyGlobal();
            CHECK(!Backdrop::get(Backdrop::FileDisplay).isOn() && !Backdrop::get(Backdrop::WindowFrame).isOn());
        }

        // tray icon: Preferences > General > Start and Tray Icon (offscreen there is no tray: nothing keeps running)
        {
#ifdef Q_OS_WIN
            CHECK(DisplayConfig::defaults().trayIcon);
#endif
            CHECK(!DisplayConfig::defaults().trayKeepRunning);
            {
                PreferencesDialog dlg;
                dlg.showPage("tray");
                auto* icon = dlg.findChild<QCheckBox*>("trayIcon");
                auto* keep = dlg.findChild<QCheckBox*>("trayKeepRunning");
                CHECK(icon && keep);
                icon->setChecked(true);
                keep->setChecked(true);
                CHECK(keep->isEnabled());
                dlg.apply();
            }
            DisplayConfig t = DisplayConfig::load();
            CHECK(t.trayIcon && t.trayKeepRunning && DisplayConfig::fromJson(t.toJson()) == t);
            // in test mode (tests, --screenshot) never an icon: Windows would list this program file in its settings
            CHECK(!Tray::icon() && !Tray::keepsRunning() && QApplication::quitOnLastWindowClosed());
            CHECK(!Tray::appIcon().isNull() && Tray::appIcon().availableSizes().contains(QSize(16, 16)));
            QMenu* m = Tray::buildMenu(nullptr);
            QStringList names;
            for (QAction* a : m->actions()) if (!a->isSeparator()) names << a->objectName();
            CHECK(names.first() == "trayNewWindow" && names.contains("trayWindow") && names.last() == "trayQuit"
                  && names.contains("trayPreferences"));
            delete m;
            t.trayIcon = false;
            t.trayKeepRunning = false;
            CHECK(DisplayConfig::save(t));
            t.applyGlobal();
            CHECK(!Tray::icon() && !Tray::keepsRunning() && QApplication::quitOnLastWindowClosed());
        }
        // start with the login: the system's entry (in test mode a file in the test folders), and its Preferences
        {
            CHECK(Platform::setAutostart(false));
            CHECK(!Platform::autostart().on);
            CHECK(Platform::setAutostart(true, {"--autostart", "--tray"}));
            const Platform::Autostart a = Platform::autostart();
            CHECK(a.on && Platform::pathsEqual(a.program, Platform::autostartProgram())
                  && a.args == QStringList({"--autostart", "--tray"}));
            const QString testConfig = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
#if defined(Q_OS_WIN)
            CHECK(QFile::exists(testConfig + "/autostart-run.ini"));   // not the registry
#elif defined(Q_OS_MACOS)
            CHECK(QFile::exists(testConfig + "/LaunchAgents/directorymaestro.login.plist"));
#else
            CHECK(QFile::exists(testConfig + "/autostart/directorymaestro.desktop"));
#endif
            {
                PreferencesDialog dlg;
                auto* start = dlg.findChild<QCheckBox*>("autostart");
                auto* trayOnly = dlg.findChild<QCheckBox*>("autostartTray");
                auto* icon = dlg.findChild<QCheckBox*>("trayIcon");
                auto* keep = dlg.findChild<QCheckBox*>("trayKeepRunning");
                CHECK(start && trayOnly && icon && keep && start->isChecked() && trayOnly->isChecked());
                if (start && trayOnly && icon && keep) {
                    CHECK(!trayOnly->isEnabled());   // the icon is off: no start in the notification area
                    icon->setChecked(true);
                    keep->setChecked(true);
                    CHECK(trayOnly->isEnabled());
                    trayOnly->setChecked(false);
                    dlg.apply();
                    CHECK(Platform::autostart().on && Platform::autostart().args == QStringList{"--autostart"});
                    start->setChecked(false);
                    CHECK(!trayOnly->isEnabled());
                    dlg.apply();
                    CHECK(!Platform::autostart().on);
                }
            }
            // open folders with Directory Maestro: the system's entries (in test mode files in the test folders); what
            // opened them before comes back when it is turned off
#ifndef Q_OS_MACOS
            {
                CHECK(Platform::folderHandlerSupported() && Platform::setFolderHandler(false) && !Platform::folderHandler().on);
#  ifdef Q_OS_WIN
                const QString ini = testConfig + "/folder-handler.ini";
                const QString winE = "CLSID/{52205fd8-5dfb-447d-801a-d0b52f2e83e1}/shell/opennewwindow/command/";
                QSettings(ini, QSettings::IniFormat).setValue("Directory/shell/Default", "other");   // an earlier default
#  else
                const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
                const QString desktop = data + "/applications/directorymaestro-folders.desktop";
                const QString service = data + "/dbus-1/services/org.freedesktop.FileManager1.service";
                const QString mime = testConfig + "/folder-handler-mime.txt";
                const auto readFile = [](const QString& f) {
                    QFile in(f);
                    return in.open(QIODevice::ReadOnly) ? QString::fromUtf8(in.readAll()) : QString();
                };
                {
                    QFile out(mime);
                    CHECK(out.open(QIODevice::WriteOnly) && out.write("other.desktop") > 0);
                }
#  endif
                CHECK(Platform::setFolderHandler(true));
                const Platform::FolderHandler h = Platform::folderHandler();
                CHECK(h.on && Platform::pathsEqual(h.program, Platform::autostartProgram()) && Platform::folderHandlerInstalled());
#  ifdef Q_OS_WIN
                {
                    QSettings k(ini, QSettings::IniFormat);
                    CHECK(k.value("Directory/shell/Default") == "DirectoryMaestro" && k.value("Drive/shell/Default") == "DirectoryMaestro");
                    CHECK(k.value("Directory/shell/DirectoryMaestro/command/Default").toString().endsWith("\" \"%1\""));
                    CHECK(k.value("Directory/shell/DirectoryMaestro/PreviousDefault") == "other" && !k.contains("Drive/shell/DirectoryMaestro/PreviousDefault"));
                    CHECK(k.contains(winE + "Default") && k.contains(winE + "DelegateExecute") && k.value(winE + "DelegateExecute").toString().isEmpty());
                }
#  else
                CHECK(readFile(desktop).contains("MimeType=inode/directory;") && readFile(desktop).contains("NoDisplay=true")
                      && readFile(desktop).contains("X-DirectoryMaestro-Previous=other.desktop"));
                CHECK(readFile(service).contains("Name=org.freedesktop.FileManager1") && readFile(service).contains("--file-manager-service"));
                CHECK(readFile(mime) == "directorymaestro-folders.desktop");
#  endif
                {
                    PreferencesDialog dlg;
                    dlg.showPage("tray");
                    auto* box = dlg.findChild<QCheckBox*>("folderHandler");
                    CHECK(box && box->isChecked());
                    if (box) box->setChecked(false);
                    dlg.apply();
                }
                CHECK(!Platform::folderHandler().on && !Platform::folderHandlerInstalled());
#  ifdef Q_OS_WIN
                {
                    QSettings k(ini, QSettings::IniFormat);
                    CHECK(k.value("Directory/shell/Default") == "other" && !k.contains("Drive/shell/Default"));
                    CHECK(k.allKeys().filter("DirectoryMaestro").isEmpty() && k.allKeys().filter("CLSID").isEmpty());
                }
#  else
                CHECK(readFile(mime) == "other.desktop" && !QFile::exists(desktop) && !QFile::exists(service));
#  endif
            }
#endif
            DisplayConfig off = DisplayConfig::load();
            off.trayIcon = off.trayKeepRunning = false;
            CHECK(DisplayConfig::save(off));
            off.applyGlobal();
            // after a start in the notification area only, the first window opened from it brings back the session
            l->markActive();
            Layouts::saveSession();
            const QString shown = l->source()->path();
            const QList<Window*> had = Window::all();
            Tray::openSessionOnFirstWindow();
            QMenu* tm = Tray::buildMenu(nullptr);
            for (QAction* act : tm->actions()) if (act->objectName() == "trayNewWindow") act->trigger();
            delete tm;
            Window* opened = Window::sourceWindow();   // the session's SOURCE window: l's copy
            CHECK(opened && !had.contains(opened) && opened->source() && opened->source()->path() == shown);
            for (Window* w : Window::all()) if (!had.contains(w)) w->close();
            settle();
        }
        for (FolderTab* t : l->allTabs()) t->setLocked(false);
        l->close();
    }

    // ------------------------------------------------------------ the buttons beside the path: to the other
    // pane, swap, synchronized navigation
    {
        const QString P = R + "/panes";
        for (const char* d : {"S/a/sub1/deep", "T/a/sub1", "A", "B"}) QDir().mkpath(P + "/" + d);
        Window* l = Window::openNew(P + "/A");
        CHECK(waitFor([&] { return l->isVisible(); }));
        FolderTab* lt = l->currentTab(0);
        // the bar beside the path ("area": "path", toolbar_path.json): one copy per file display
        auto toolsOf = [](FolderTab* t) { return t->pane()->findChild<QWidget*>("pathTools"); };
        auto barOf = [](FolderTab* t) { return t->pane()->findChild<QToolBar*>("path"); };
        auto actionsOf = [&](FolderTab* t) { return barOf(t)->actions(); };
        auto buttonsOf = [&](FolderTab* t) {
            QList<QToolButton*> out;
            for (QAction* a : actionsOf(t))
                if (auto* b = qobject_cast<QToolButton*>(barOf(t)->widgetForAction(a))) out << b;
            return out;
        };
        auto shown = [&](FolderTab* t) {   // the visible buttons' command ids, in order
            QStringList out;
            for (QAction* a : actionsOf(t))
                if (a->isVisible()) out << a->property("commandId").toString();
            return out;
        };
        CHECK(barOf(lt) && barOf(lt)->parentWidget() == toolsOf(lt) && !barOf(lt)->isMovable());
        CHECK(!l->findChildren<QToolBar*>().contains(nullptr));
        auto xOf = [&](QWidget* w) { return w->mapTo(l, QPoint(0, 0)).x(); };
        // single pane: only "to the other pane", right of the path field
        CHECK(toolsOf(lt) && toolsOf(lt)->isVisible());
        CHECK(shown(lt) == QStringList({"layout.folderToOther"}));
        CHECK(xOf(toolsOf(lt)) > xOf(lt->pane()->findChild<QWidget*>("pathEdit")));
        // to the other pane: dual layout on, the right side at the same folder
        lt->pane()->goTo(P + "/B");
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/B"; }));
        actionsOf(lt).first()->trigger();
        CHECK(l->isDual());
        FolderTab* rt = l->currentTab(1);
        CHECK(rt && rt != lt && rt->pane()->path() == P + "/B");
        CHECK(shown(lt) == QStringList({"layout.folderToOther", "layout.swapPanes"}));
        // the right pane: the same class, the same buttons, right of its path field (by default); its arrow is
        // mirrored (it points to the left pane)
        CHECK(QString(rt->pane()->metaObject()->className()) == lt->pane()->metaObject()->className());
        CHECK(shown(rt) == shown(lt) && xOf(toolsOf(rt)) > xOf(rt->pane()->findChild<QWidget*>("pathEdit")));
        {   // Preferences > Dual Pane: on the right side left of the path field, towards the left side
            DisplayConfig c = DisplayConfig::load();
            c.pathButtonsInner = true;
            Window::applyDisplayToAll(c);
            QApplication::processEvents();
            CHECK(xOf(toolsOf(rt)) < xOf(rt->pane()->findChild<QWidget*>("pathEdit")));
            CHECK(xOf(toolsOf(lt)) > xOf(lt->pane()->findChild<QWidget*>("pathEdit")));   // the left side keeps them right
            CHECK(DisplayConfig::fromJson(c.toJson()).pathButtonsInner && !DisplayConfig::defaults().pathButtonsInner);
            Window::applyDisplayToAll(DisplayConfig::load());
            QApplication::processEvents();
            CHECK(xOf(toolsOf(rt)) > xOf(rt->pane()->findChild<QWidget*>("pathEdit")));
        }
        CHECK(actionsOf(rt).first() != actionsOf(lt).first());
        {
            const QImage li = actionsOf(lt).first()->icon().pixmap(16).toImage();
            const QImage ri = actionsOf(rt).first()->icon().pixmap(16).toImage();
            CHECK(!li.isNull() && ri == Utils::flipped(li, Qt::Horizontal));
        }
        // pressing a button makes its pane the SOURCE first: from the right pane to the left one
        rt->pane()->goTo(P + "/A");
        CHECK(waitFor([&] { return rt->pane()->path() == P + "/A"; }));
        QTest::mouseClick(buttonsOf(rt).first(), Qt::LeftButton);
        CHECK(l->activeSide() == 1);
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/A"; }));
        // swap: the folders change places, the active side stays
        lt->pane()->goTo(P + "/B");
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/B"; }));
        l->runCommand("layout.swapPanes", {});
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/A" && rt->pane()->path() == P + "/B"; }));
        CHECK(l->activeSide() == 1);
        // synchronized navigation: a button on the button bar (not beside the path), pressed while it is on
        QAction* syncButton = nullptr;
        for (QToolBar* tb : l->findChildren<QToolBar*>())
            for (QAction* a : tb->actions())
                if (a->property("commandId") == "layout.syncNavigation") syncButton = a;
        CHECK(syncButton && syncButton->isCheckable() && !syncButton->isChecked());
        lt->pane()->goTo(P + "/S");
        rt->pane()->goTo(P + "/T");
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/S" && rt->pane()->path() == P + "/T"; }));
        emit lt->pane()->activated();
        l->runCommand("layout.syncNavigation", {{"checked", true}});
        CHECK(l->syncNavigation() && syncButton->isChecked());
        lt->pane()->goTo(P + "/S/a");                      // down
        CHECK(waitFor([&] { return rt->pane()->path() == P + "/T/a"; }));
        lt->pane()->goTo(P + "/S/a/sub1");
        CHECK(waitFor([&] { return rt->pane()->path() == P + "/T/a/sub1"; }));
        lt->pane()->goTo(P + "/S/a/sub1/deep");            // not on the other side: it stays, a message
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/S/a/sub1/deep"; }));
        settle(200);
        CHECK(rt->pane()->path() == P + "/T/a/sub1");
        CHECK(l->statusBarOf(0)->currentMessage().contains("deep"));
        lt->pane()->goBack();                              // back out of "deep": the other side was not in it
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/S/a/sub1"; }));
        settle(200);
        CHECK(rt->pane()->path() == P + "/T/a/sub1");
        lt->pane()->goUp();                                // in step again: both up
        CHECK(waitFor([&] { return rt->pane()->path() == P + "/T/a"; }));
        rt->pane()->goTo(P + "/T/a/sub1");                 // the right side leads too
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/S/a/sub1"; }));
        lt->pane()->goTo(P + "/B");                        // somewhere else: the other side stays
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/B"; }));
        settle(200);
        CHECK(rt->pane()->path() == P + "/T/a/sub1");
        l->runCommand("layout.swapPanes", {});            // a swap is not followed
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/T/a/sub1" && rt->pane()->path() == P + "/B"; }));
        settle(200);
        CHECK(lt->pane()->path() == P + "/T/a/sub1" && rt->pane()->path() == P + "/B");
        // off: no more following; single pane: Swap and Synchronized Navigation hidden
        l->runCommand("layout.syncNavigation", {{"checked", false}});
        CHECK(!l->syncNavigation() && !syncButton->isChecked());
        syncButton->trigger();                             // the button itself switches it
        CHECK(l->syncNavigation() && syncButton->isChecked());
        syncButton->trigger();
        CHECK(!l->syncNavigation());
        lt->pane()->goUp();
        CHECK(waitFor([&] { return lt->pane()->path() == P + "/T/a"; }));
        settle(200);
        CHECK(rt->pane()->path() == P + "/B");
        {   // rebuilding the bars (Customize Toolbars > Apply) and a new tab: no bar opens as a window of its own
            TopLevelBarWatch watch;
            qApp->installEventFilter(&watch);
            Window::reloadAllToolbars();
            l->runCommand("tab.new", {});
            settle(100);
            qApp->removeEventFilter(&watch);
            CHECK(watch.shown == 0);
            CHECK(l->currentTab()->pane()->findChild<QToolBar*>("path") && !l->currentTab()->pane()->findChild<QToolBar*>("path")->isHidden());
            l->runCommand("tab.close", {});
        }
        // the buttons survive a rebuild of the bars and get the theme's pictures
        l->runCommand("layout.single", {});
        CHECK(shown(lt) == QStringList({"layout.folderToOther"}));
        DisplayConfig::load().applyGlobal();
        Window::applyDisplayToAll(DisplayConfig::load());
        CHECK(actionsOf(lt).size() == 2 && !actionsOf(lt).first()->icon().isNull());
        // a toolbar like the others: the Toolbar command hides every copy (and the line beside the path)
        l->runCommand("layout.dual", {});
        CHECK(barOf(rt) && barOf(rt) != barOf(lt));
        CommandRegistry::instance().find("Toolbar")->run(l, {{"name", "path"}, {"close", true}});
        CHECK(barOf(lt)->isHidden() && barOf(rt)->isHidden() && lt->pane()->findChild<QWidget*>("pathSeparator")->isHidden());
        l->runCommand("tab.new", {});                     // a new pane's copy is hidden too
        CHECK(l->currentTab()->pane()->findChild<QToolBar*>("path")->isHidden());
        CommandRegistry::instance().find("Toolbar")->run(l, {{"name", "path"}, {"open", true}});
        CHECK(!barOf(lt)->isHidden() && !lt->pane()->findChild<QWidget*>("pathSeparator")->isHidden());
        l->runCommand("layout.single", {});
        CHECK(!Icons::get("builtin:pane-sync").isNull() && !Icons::get("builtin:pane-swap").isNull());
        {   // also without an icon theme: resources/icons
            const QString was = Icons::theme();
            Icons::setTheme("");
            CHECK(!Icons::get("builtin:pane-to-other").isNull());
            Icons::setTheme(was);
        }
        l->close();
    }

    // ------------------------------------------------------------ thumbnails: the wheel scrolls rows
    {
        const QString W = R + "/wheel";
        QDir().mkpath(W);
        for (int i = 0; i < 120; ++i) touch(W + QStringLiteral("/f%1.txt").arg(i, 3, 10, QChar('0')));
        FilePane pane(W);
        pane.resize(500, 400);
        pane.show();
        pane.setViewMode("thumbnails");
        FileIconView* iv = pane.iconView();
        CHECK(waitFor([&] { return iv->model()->rowCount(iv->rootIndex()) >= 120; }));
        settle(100);
        QScrollBar* sb = iv->verticalScrollBar();
        CHECK(sb->maximum() > 0);
        const int row = iv->gridSize().height();
        CHECK(row > 100 && iv->wheelRows() == 1);
        CHECK(sb->singleStep() == row);                    // the arrows: one row too
        auto wheel = [&](int delta, QPoint pixels = {}, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QWheelEvent e(QPointF(50, 50), iv->viewport()->mapToGlobal(QPointF(50, 50)), pixels, QPoint(0, delta),
                          Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QApplication::sendEvent(iv->viewport(), &e);
        };
        sb->setValue(0);
        wheel(-120);
        CHECK(sb->value() == row);                         // one notch down = one row
        wheel(-60);
        CHECK(sb->value() == row);                         // half a notch (fine wheels) waits for the other half
        wheel(-60);
        CHECK(sb->value() == 2 * row);
        wheel(120);
        CHECK(sb->value() == row);
        iv->setWheelRows(3);
        wheel(-120);
        CHECK(sb->value() == qMin(sb->maximum(), 4 * row));
        iv->setWheelRows(0);                               // by pixels: Qt's own, much less
        sb->setValue(0);
        wheel(-120);
        CHECK(sb->value() > 0 && sb->value() < row);
        // the setting
        DisplayConfig dc;
        CHECK(dc.thumbnailWheelRows == 1);
        dc.thumbnailWheelRows = 4;
        CHECK(DisplayConfig::fromJson(dc.toJson()).thumbnailWheelRows == 4);
        {
            PreferencesDialog dlg;
            dlg.showPage("views");
            auto* spin = dlg.findChild<QSpinBox*>("thumbnailWheelRows");
            CHECK(spin && spin->value() == 1);
            spin->setValue(2);
            dlg.apply();
        }
        CHECK(DisplayConfig::load().thumbnailWheelRows == 2);
        pane.applyDisplay(DisplayConfig::load());
        CHECK(iv->wheelRows() == 2);
        DisplayConfig back = DisplayConfig::load();
        back.thumbnailWheelRows = 1;
        DisplayConfig::save(back);

        // drops reach the viewport in every mode (setMovement(Static) of the thumbnails mode used to refuse
        // them there, also for List and Small Icons once thumbnails had been shown)
        CHECK(iv->viewport()->acceptDrops() && iv->dragEnabled());
        pane.setViewMode("list");
        CHECK(iv->viewport()->acceptDrops());
        pane.setViewMode("icons");
        CHECK(iv->viewport()->acceptDrops());
        pane.setViewMode("thumbnails");
        CHECK(iv->viewport()->acceptDrops());

        // dragging to the bottom edge scrolls on while the pointer rests there (no more drag events), by
        // parts of a row; moving away from the edge, leaving or dropping stops it
        {
            settle(50);
            sb->setValue(0);
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(W + "/f000.txt")});
            const QRect vr = iv->viewport()->rect();
            const QPoint nearBottom(vr.center().x(), vr.bottom() - 4);
            QDragEnterEvent enter(dragPos(nearBottom), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(iv->viewport(), &enter);
            QDragMoveEvent move(dragPos(nearBottom), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(iv->viewport(), &move);
            CHECK(iv->isDragScrolling());
            CHECK(waitFor([&] { return sb->value() > row; }, 3000));   // more than a row, without moving
            const int at = sb->value();
            QDragMoveEvent middle(dragPos(vr.center()), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(iv->viewport(), &middle);
            CHECK(!iv->isDragScrolling());
            settle(100);
            CHECK(sb->value() == at);
            const QPoint nearTop(vr.center().x(), vr.top() + 4);
            QDragMoveEvent up(dragPos(nearTop), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(iv->viewport(), &up);
            CHECK(iv->isDragScrolling());
            CHECK(waitFor([&] { return sb->value() < at; }, 3000));
            QDragLeaveEvent leave;
            QApplication::sendEvent(iv->viewport(), &leave);
            CHECK(!iv->isDragScrolling());
            sb->setValue(0);
        }

        // thumbnail shape and gap: the defaults keep the cells as they were; a wide shape and no gap pack them
        iv->setThumbnailSize(512);
        CHECK(iv->thumbnailShape() == "square" && iv->thumbnailGap() == 16);
        const int lines = 2 * iv->fontMetrics().lineSpacing();
        CHECK(iv->gridSize() == QSize(512 + 24, 512 + lines + 16) && iv->spacing() == 6);
        iv->setThumbnailLayout("3:2", 0);
        CHECK(iv->thumbnailBox() == QSize(512, 341));
        CHECK(iv->gridSize() == QSize(512 + 8, 341 + lines + 6) && iv->spacing() == 0);
        iv->setThumbnailLayout("16:9", 99);                // clamped
        CHECK(iv->thumbnailBox().height() == 288 && iv->thumbnailGap() == 48);
        CHECK(DisplayConfig().thumbnailShape == "square" && DisplayConfig().thumbnailGap == 16);
        DisplayConfig sh;
        sh.thumbnailShape = "4:3";
        sh.thumbnailGap = 4;
        const DisplayConfig shBack = DisplayConfig::fromJson(sh.toJson());
        CHECK(shBack.thumbnailShape == "4:3" && shBack.thumbnailGap == 4);
        CHECK(DisplayConfig::fromJson(QJsonObject{{"view", QJsonObject{{"thumbnailShape", "bogus"}, {"thumbnailGap", -5}}}}).thumbnailShape == "square");
        CHECK(DisplayConfig::fromJson(QJsonObject{{"view", QJsonObject{{"thumbnailGap", -5}}}}).thumbnailGap == 0);
        {
            PreferencesDialog dlg;
            dlg.showPage("views");
            auto* shape = dlg.findChild<QComboBox*>("thumbnailShape");
            auto* gap = dlg.findChild<QSpinBox*>("thumbnailGap");
            CHECK(shape && gap && shape->currentData().toString() == "square" && gap->value() == 16);
            shape->setCurrentIndex(shape->findData("4:3"));
            gap->setValue(2);
            dlg.apply();
        }
        CHECK(DisplayConfig::load().thumbnailShape == "4:3" && DisplayConfig::load().thumbnailGap == 2);
        pane.applyDisplay(DisplayConfig::load());
        const int ts = iv->thumbnailSize();                // the configured size (applyDisplay sets it too)
        CHECK(iv->thumbnailShape() == "4:3" && iv->thumbnailBox() == QSize(ts, ts * 3 / 4) && iv->thumbnailGap() == 2);
        back = DisplayConfig::load();
        back.thumbnailShape = "square";
        back.thumbnailGap = 16;
        DisplayConfig::save(back);
        pane.close();
    }

    // ------------------------------------------------------------ thumbnails in rows: each picture its own shape
    {
        const QString P = R + "/rows";
        QDir().mkpath(P + "/sub");
        auto png = [&](const QString& name, int w, int h) {
            QImage img(w, h, QImage::Format_RGB32);
            img.fill(Qt::darkCyan);
            CHECK(img.save(P + "/" + name, "PNG"));
        };
        png("a_wide.png", 900, 300);        // 3:1
        png("b_landscape.png", 600, 400);   // 3:2
        png("c_portrait.png", 400, 600);    // 2:3
        png("d_square.png", 300, 300);
        png("e_pano.png", 1200, 200);       // 6:1, kept at 3:1
        touch(P + "/f_text.txt", 10);
        CHECK(Thumbnailer::imageSize(P + "/b_landscape.png") == QSize(600, 400));

        FilePane pane(P);
        pane.resize(1600, 700);
        pane.show();
        pane.setViewMode("thumbnails");
        FileIconView* iv = pane.iconView();
        FileView* v = pane.view();
        CHECK(waitFor([&] { return iv->model()->rowCount(iv->rootIndex()) == 7; }));
        iv->setThumbnailSize(128);
        CHECK(iv->thumbnailArrangement() == "grid" && !iv->rowsLayout() && iv->gridSize().isValid());
        iv->setThumbnailArrangement("rows");
        CHECK(iv->rowsLayout() && !iv->gridSize().isValid() && iv->spacing() == 12);   // gap 16 - 4
        auto rect = [&](const QString& name) { return iv->visualRect(rowByName(v, v->rootIndex(), name)); };
        // the shapes are read in the background, then the rows are laid out again
        // (all of them: a preview that came before the header is corrected one layout later)
        CHECK(waitFor([&] { return rect("a_wide.png").width() == 384 + 4 && rect("c_portrait.png").width() == 85 + 4
                             && rect("b_landscape.png").width() == 192 + 4; }));
        CHECK(rect("d_square.png").width() == 128 + 4);
        CHECK(rect("e_pano.png").width() == 3 * 128 + 4);    // within 3:1
        // folders and files without a preview: as wide as their icon without its transparent border, once
        // painted (half the height at least, for the name)
        {
            const qreal dpr = iv->devicePixelRatioF();
            auto expected = [&](const QString& name, QStyle::StandardPixmap fallback) {
                QIcon icon = rowByName(v, v->rootIndex(), name).data(Qt::DecorationRole).value<QIcon>();
                if (icon.isNull()) icon = iv->style()->standardIcon(fallback);
                const QPixmap t = iv->trimmedIcon(icon, 128, dpr);
                return qBound(64, qCeil(t.width() / dpr), 384) + 4;
            };
            iv->viewport()->repaint();
            const int wSub = expected("sub", QStyle::SP_DirIcon), wTxt = expected("f_text.txt", QStyle::SP_FileIcon);
            CHECK(waitFor([&] { return rect("sub").width() == wSub && rect("f_text.txt").width() == wTxt; }));
            // a 256 px icon with a transparent border all round: cut away, then made 128 high at most
            QPixmap framed(256, 256);
            framed.fill(Qt::transparent);
            { QPainter p(&framed); p.fillRect(QRect(40, 100, 176, 120), Qt::yellow); }
            CHECK(iv->trimmedIcon(QIcon(framed), 128, 1.0).size() == QSize(176, 120));    // smaller: as it is
            const QSize small = iv->trimmedIcon(QIcon(framed), 50, 1.0).size();         // at most 50 high, its shape
            CHECK(small.height() <= 50 && small.height() >= 44 && qAbs(qreal(small.width()) / small.height() - 176.0 / 120) < 0.06);
        }
        // pictures: one height, names line up; icons: as high as they are drawn (never higher than a picture);
        // side by side with only the spacing between them
        const int lines = 2 * iv->fontMetrics().lineSpacing() + 8;
        const int h = rect("d_square.png").height();
        for (const QString n : {"a_wide.png", "b_landscape.png", "c_portrait.png", "e_pano.png"})
            CHECK(rect(n).height() == h);
        CHECK(h == 128 + lines && iv->rowStep() == h + 12);
        for (const QString n : {"f_text.txt", "sub"}) {
            const QModelIndex i = rowByName(v, v->rootIndex(), n);
            CHECK(rect(n).height() == iv->pictureBox(i).height() + lines && rect(n).height() <= h);
        }
        const QModelIndex first = rowByName(v, v->rootIndex(), "sub");   // folders first
        const QModelIndex second = rowByName(v, v->rootIndex(), "a_wide.png");
        CHECK(iv->visualRect(first).top() == iv->visualRect(second).top());
        CHECK(iv->visualRect(second).left() == iv->visualRect(first).right() + 1 + 12);
        // the picture is made for its area: 3:2 at 1.5 x the row height
        {
            const QModelIndex li = rowByName(v, v->rootIndex(), "b_landscape.png");
            const auto info = iv->itemInfo(li);
            CHECK(iv->pictureBox(li) == QSize(192, 128));
            iv->viewport()->repaint();   // asks for the previews
            CHECK(waitFor([&] { return !iv->thumbnailer()->get(info.first, info.second, 192).isNull(); }));
            CHECK(iv->thumbnailer()->get(info.first, info.second, 192).size() == QSize(192, 128));
            CHECK(iv->thumbnailer()->aspect(info.first, info.second) == 1.5);
        }
        // renaming a thumbnail: the name stays centred where it was drawn; the editor one line high and wide
        // enough to type in, even below a narrow portrait picture, centred on it
        {
            const QModelIndex pi = rowByName(v, v->rootIndex(), "c_portrait.png");
            const QRect item = iv->visualRect(pi);
            CHECK(iv->startEdit(pi));
            auto* ed = iv->viewport()->findChild<QLineEdit*>("renameEditor");
            CHECK(ed && ed->isVisible());
            if (ed) {
                CHECK(ed->alignment() & Qt::AlignHCenter);
                CHECK(ed->height() == ed->sizeHint().height());
                CHECK(ed->width() >= iv->fontMetrics().averageCharWidth() * 20 && ed->width() > item.width());
                CHECK(qAbs(ed->geometry().center().x() - item.center().x()) <= 1 || ed->geometry().left() == 0);
                CHECK(ed->geometry().top() > item.top() + 128);   // below the picture
                QTest::keyClick(ed, Qt::Key_Escape);
            }
            CHECK(waitFor([&] { return !iv->viewport()->findChild<QLineEdit*>("renameEditor"); }));
        }
        // the largest size: icons are not enlarged, so their items are only as high as the icon is drawn (a row
        // of folders is lower than a row of photos instead of leaving the space above the icons empty)
        {
            iv->setThumbnailSize(512);
            iv->viewport()->repaint();
            const QModelIndex sub = rowByName(v, v->rootIndex(), "sub");
            CHECK(waitFor([&] { return rect("a_wide.png").height() == 512 + lines; }));
            settle(400);   // the icon is painted, its size noted, the rows laid out again
            iv->viewport()->repaint();
            settle(400);
            const QSize box = iv->pictureBox(sub);
            CHECK(box.height() <= 512 && rect("sub").height() == box.height() + lines);
            const QIcon framed = [] { QPixmap p(256, 256); p.fill(Qt::transparent); QPainter(&p).fillRect(40, 100, 176, 120, Qt::red); return QIcon(p); }();
            CHECK(iv->trimmedIcon(framed, 512, 1.0).size() == QSize(176, 120));   // a 256 px icon stays as it is
            iv->setThumbnailSize(128);
            CHECK(waitFor([&] { return rect("d_square.png").height() == 128 + lines; }));
        }
        // a narrow window: the rows wrap; rows of pictures all as high as each other
        pane.resize(500, 700);
        CHECK(waitFor([&] { return rect("e_pano.png").top() > rect("a_wide.png").top(); }));
        CHECK((rect("e_pano.png").top() - rect("a_wide.png").top()) % iv->rowStep() == 0);
        // back to the grid: cells of one size again
        iv->setThumbnailArrangement("grid");
        CHECK(!iv->rowsLayout() && iv->gridSize().isValid() && iv->pictureBox(first) == iv->thumbnailBox());

        // the setting: saved, read back, Preferences (the shape is the grid's: off in rows)
        CHECK(DisplayConfig().thumbnailLayout == "grid");
        DisplayConfig tl;
        tl.thumbnailLayout = "rows";
        CHECK(DisplayConfig::fromJson(tl.toJson()).thumbnailLayout == "rows");
        CHECK(DisplayConfig::fromJson(QJsonObject{{"view", QJsonObject{{"thumbnailLayout", "masonry"}}}}).thumbnailLayout == "grid");
        const DisplayConfig before = DisplayConfig::load();
        {
            PreferencesDialog dlg;
            dlg.showPage("views");
            auto* layout = dlg.findChild<QComboBox*>("thumbnailLayout");
            auto* shape = dlg.findChild<QComboBox*>("thumbnailShape");
            CHECK(layout && shape && layout->currentData().toString() == "grid" && shape->isEnabled());
            layout->setCurrentIndex(layout->findData("rows"));
            CHECK(!shape->isEnabled());
            dlg.apply();
        }
        CHECK(DisplayConfig::load().thumbnailLayout == "rows");
        pane.applyDisplay(DisplayConfig::load());
        CHECK(iv->thumbnailArrangement() == "rows" && pane.display().thumbnailLayout == "rows");
        DisplayConfig::save(before);
        pane.close();
    }

    // ------------------------------------------------------------ Small Icons: every name in its own column
    {
        // Qt sizes all items like the first one: a long first name made every item that wide (overlapping)
        const QString S = R + "/smallicons";
        QDir().mkpath(S);
        touch(S + "/a_" + QString(90, QChar('x')) + ".txt");
        for (int i = 0; i < 12; ++i) touch(S + QStringLiteral("/b%1.txt").arg(i));
        FilePane pane(S);
        pane.resize(900, 400);
        pane.show();
        pane.setViewMode("icons");
        FileIconView* iv = pane.iconView();
        FileView* v = pane.view();
        CHECK(waitFor([&] { return iv->model()->rowCount(iv->rootIndex()) == 13; }));
        settle(100);
        const int cell = iv->gridSize().width();
        CHECK(cell > 0);
        QList<QRect> rects;
        for (int r = 0; r < iv->model()->rowCount(iv->rootIndex()); ++r) {
            const QRect rr = iv->visualRect(iv->model()->index(r, 0, iv->rootIndex()));
            CHECK(rr.width() == cell - 6);
            rects << rr;
        }
        for (int a = 0; a < rects.size(); ++a)
            for (int b = a + 1; b < rects.size(); ++b)
                if (rects[a].intersects(rects[b])) { CHECK(false); a = int(rects.size()); break; }
        // the long name is shortened in the middle, the short ones are whole
        const QModelIndex longOne = rowByName(v, v->rootIndex(), "a_" + QString(90, QChar('x')) + ".txt");
        CHECK(iv->visualRect(longOne).width() < iv->fontMetrics().horizontalAdvance(longOne.data().toString()));
        pane.close();
    }

    // ------------------------------------------------------------ tabs: close buttons, double-click closes
    {
        Window* l = Window::openNew(R);
        CHECK(waitFor([&] { return l->isVisible(); }));
        l->runCommand("tab.new", {});
        WindowTabBar* bar = l->tabs()->tabBar();
        CHECK(bar->tabsClosable() && bar->tabButton(0, QTabBar::RightSide) && !bar->tabButton(bar->plusIndex(), QTabBar::RightSide));
        {
            PreferencesDialog dlg;
            dlg.showPage("tabs");
            auto* buttons = dlg.findChild<QCheckBox*>("tabsCloseButtons");
            auto* dbl = dlg.findChild<QCheckBox*>("tabDoubleClose");
            auto* mouseDbl = dlg.findChild<QComboBox*>("mouse.tab.double");
            CHECK(buttons && dbl && mouseDbl && buttons->isChecked() && !dbl->isChecked());
            buttons->setChecked(false);
            dbl->setChecked(true);
            CHECK(mouseDbl->currentData() == "tab.close");   // the Mouse page shows the same
            dlg.apply();
        }
        const DisplayConfig dc = DisplayConfig::load();
        CHECK(!dc.tabsCloseButtons && dc.mouseAction("tab", "double").command == "tab.close");
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
        CHECK(!bar->tabsClosable() && !bar->tabButton(0, QTabBar::RightSide));
        l->runCommand("tab.new", {});
        CHECK(!bar->tabButton(1, QTabBar::RightSide) && !bar->tabButton(2, QTabBar::RightSide));
        CHECK(l->tabs()->count() == 3);
        emit bar->tabMouseAction(2, "double");               // what a double-click on a tab does
        CHECK(l->tabs()->count() == 2);
        qobject_cast<FolderTab*>(l->tabs()->widget(1))->setLocked(true);
        emit bar->tabMouseAction(1, "double");
        CHECK(l->tabs()->count() == 2);                      // locked: stays
        qobject_cast<FolderTab*>(l->tabs()->widget(1))->setLocked(false);
        {
            PreferencesDialog dlg;
            auto* mouseDbl = dlg.findChild<QComboBox*>("mouse.tab.double");
            auto* dbl = dlg.findChild<QCheckBox*>("tabDoubleClose");
            CHECK(dbl->isChecked());
            mouseDbl->setCurrentIndex(mouseDbl->findData("tab.new"));
            CHECK(!dbl->isChecked());                        // changed on the Mouse page: the box follows
            dbl->setChecked(true);
            dbl->setChecked(false);
            CHECK(mouseDbl->currentData().toString().isEmpty());
            dlg.findChild<QCheckBox*>("tabsCloseButtons")->setChecked(true);
            dlg.apply();
        }
        CHECK(bar->tabsClosable() && bar->tabButton(0, QTabBar::RightSide) && !bar->tabButton(bar->plusIndex(), QTabBar::RightSide));
        CHECK(DisplayConfig::load().mouseAction("tab", "double").command.isEmpty());
        l->close();
    }

    // ------------------------------------------------------------ one Directory Maestro: a later start hands over
    // (Instance.cpp; the test's own configuration folder, so never the user's running one). The later start runs
    // on a worker: it waits for the answer, which needs this thread's event loop.
    {
        CHECK(Instance::serverName().startsWith("DirectoryMaestro-"));
        QStringList gotArgs;
        QString gotCwd;
        int calls = 0;
        Instance::setReceiver([&](const QStringList& args, const QString& cwd) { gotArgs = args; gotCwd = cwd; ++calls; });
        CHECK(!Instance::handOver({}, true) && Instance::listening());   // the first: takes later starts
        auto later = [](const QStringList& args, bool forward) {
            std::atomic<int> result{-1};
            std::thread t([&] { result = Instance::handOver(args, forward) ? 1 : 0; });
            waitFor([&] { return result >= 0; }, 15000);
            t.join();
            return result.load();
        };
        CHECK(later({"some folder", "--dual"}, true) == 1);              // handed over: that start ends
        CHECK(calls == 1 && gotArgs == QStringList({"some folder", "--dual"}) && gotCwd == QDir::currentPath());
        CHECK(later({"other"}, false) == 0 && calls == 1);               // a Directory Maestro of its own
        CHECK(Instance::listening());
        Instance::setReceiver(nullptr);
        // the setting: on by default, on the Start and Tray Icon page
        CHECK(DisplayConfig::defaults().singleInstance && DisplayConfig::load().singleInstance);
        {
            PreferencesDialog dlg;
            dlg.showPage("tray");
            auto* box = dlg.findChild<QCheckBox*>("singleInstance");
            CHECK(box && box->isChecked());
            box->setChecked(false);
            dlg.apply();
        }
        DisplayConfig dc = DisplayConfig::load();
        CHECK(!dc.singleInstance && DisplayConfig::fromJson(dc.toJson()) == dc);
        dc.singleInstance = true;
        CHECK(DisplayConfig::save(dc));
    }

    // ------------------------------------------------------------ Compare Folders: FolderWalk, FolderCompare, the dialog and
    // the copy jobs with their own targets (Job::setTargets)
    {
        const QString A = R + "/cmp/a", B = R + "/cmp/b";
        const QDateTime old = QDateTime::currentDateTime().addDays(-2).addMSecs(-QDateTime::currentDateTime().time().msec()),
                        later = old.addDays(1);
        auto put = [](const QString& f, const QByteArray& data, const QDateTime& t) {
            QDir().mkpath(QFileInfo(f).absolutePath());
            QFile x(f);
            CHECK(x.open(QIODevice::WriteOnly));
            x.write(data);
            x.close();
            CHECK(x.open(QIODevice::Append) && x.setFileTime(t, QFileDevice::FileModificationTime));
        };
        auto read = [](const QString& f) { QFile x(f); return x.open(QIODevice::ReadOnly) ? x.readAll() : QByteArray("-"); };
        put(A + "/same.txt", "abc", old);           put(B + "/same.txt", "abc", old);
        put(A + "/leftnew.txt", "new left", later); put(B + "/leftnew.txt", "old", old);
        put(A + "/rightnew.txt", "old", old);       put(B + "/rightnew.txt", "new right", later);
        put(A + "/differ.txt", "abc", old);         put(B + "/differ.txt", "abcd", old);
        put(A + "/onlyLeft.txt", "L", old);
        put(A + "/onlyLeftDir/x/z.txt", "z", old);
        put(B + "/onlyRightDir/y.txt", "y", old);
        put(A + "/kind/k.txt", "k", old);           put(B + "/kind", "file", old);
        put(A + "/sub/s.txt", "s", old);            put(B + "/sub/s.txt", "s", old);
        put(A + "/sub/deep/inner.txt", "i", old);

        // the walk: everything below, folders before their contents; not deep: only the first level
        QStringList walked;
        CHECK(FolderWalk::walk(A, [&](const FolderWalk::Item& i) { walked << i.rel; }).error.isEmpty());
        CHECK(walked.contains("sub/deep/inner.txt") && walked.indexOf("sub") < walked.indexOf("sub/deep") && !walked.contains(""));
        QStringList flat;
        FolderWalk::walk(A, [&](const FolderWalk::Item& i) { flat << i.rel; }, {}, false);
        CHECK(flat.size() == 8 && !flat.contains("sub/s.txt"));
        CHECK(!FolderWalk::walk(A + "/nothing", [](const FolderWalk::Item&) {}).error.isEmpty());
        CHECK(FolderSize::compute(A).files == 9 && FolderSize::compute(A).dirs == 5);

        // the rows: one per difference, a folder on one side is one row, folders on both sides none
        FolderCompare::Result res = FolderCompare::compare(A, B, true);
        CHECK(res.error.isEmpty() && !res.cancelled);
        QHash<QString, FolderCompare::State> st;
        for (const FolderCompare::Row& r : std::as_const(res.rows)) st.insert(r.rel, r.state);
        using S = FolderCompare::State;
        CHECK(st.size() == 10 && st.value("same.txt") == S::Same && st.value("leftnew.txt") == S::LeftNewer);
        CHECK(st.value("rightnew.txt") == S::RightNewer && st.value("differ.txt") == S::Differ);
        CHECK(st.value("onlyLeft.txt") == S::LeftOnly && st.value("onlyLeftDir") == S::LeftOnly && st.value("onlyRightDir") == S::RightOnly);
        CHECK(st.value("kind") == S::Kinds && st.value("sub/deep") == S::LeftOnly && st.value("sub/s.txt") == S::Same);
        CHECK(!st.contains("sub") && !st.contains("onlyLeftDir/x/z.txt") && !st.contains("kind/k.txt"));
        CHECK(FolderCompare::compare(A, B, false).rows.size() == 8);   // nothing inside sub is looked at
        CHECK(!FolderCompare::compare(A, B + "/nothing", true).error.isEmpty());
        CHECK(FolderCompare::compare(A, B, true, [] { return true; }).cancelled);
        {   // names that differ only in case: the same on Windows, two items elsewhere
            QList<FolderWalk::Item> l{{"Case.TXT", false, false, 1, old}}, r{{"case.txt", false, false, 1, old}};
            CHECK(FolderCompare::match(l, r, true).size() == 1 && FolderCompare::match(l, r, true).first().state == S::Same);
            CHECK(FolderCompare::match(l, r, false).size() == 2);
        }
        using A_ = FolderCompare::Action;
        using D = FolderCompare::Direction;
        CHECK(FolderCompare::defaultAction(S::LeftOnly, D::Both) == A_::ToRight && FolderCompare::defaultAction(S::RightNewer, D::Both) == A_::ToLeft);
        CHECK(FolderCompare::defaultAction(S::RightNewer, D::ToRight) == A_::None && FolderCompare::defaultAction(S::Differ, D::Both) == A_::None);
        FolderCompare::Row kindRow;
        kindRow.state = S::Kinds;
        kindRow.left.exists = kindRow.right.exists = true;
        CHECK(!FolderCompare::allows(kindRow, A_::ToRight, true, true) && FolderCompare::allows(kindRow, A_::None, true, true));
        touch(R + "/cmp/x.zip");
        CHECK(FolderCompare::writable(A) && !FolderCompare::writable(R + "/cmp/x.zip") && !FolderCompare::writable(R + "/cmp/x.zip/inner"));
        CHECK(QCoreApplication::translate("Commands", "Compare Folders...") != QString());

        // the panel, from the command (in the dock with Find): both ways by default; the choice changes what is copied
        Undo::setTrashOverwritten(false);   // nothing goes to the system's trash
        Window* l = Window::openNew(A);
        CHECK(waitFor([&] { return l->isVisible(); }));
        const bool treeBefore = l->source()->isRecursive();
        l->runCommand("file.compareFolders", {{"left", A}, {"right", B}});
        auto* dlg = l->findChild<ComparePanel*>("comparePanel");
        CHECK(dlg && l->compareDock()->isVisible() && dlg->left() == A && dlg->right() == B);
        CHECK(waitFor([&] { return !dlg->isComparing(); }, 15000));
        FilePane* p = l->source();
        auto rowIn = [](FilePane* pane, const QString& name) {   // the item's row in a file list (none: not listed)
            const QAbstractItemModel* model = pane->view()->model();
            const QModelIndex root = pane->view()->rootIndex();
            for (int r = 0; r < model->rowCount(root); ++r)
                if (model->index(r, 0, root).data().toString() == name) return model->index(r, 0, root);
            return QModelIndex();
        };
        auto rowOf = [&](const QString& name) { return rowIn(p, name); };
        auto select = [&](const QStringList& names) {   // these items selected in the file list
            p->view()->clearSelection();
            for (const QString& n : names)
                if (const QModelIndex i = rowOf(n); i.isValid())
                    p->view()->selectionModel()->select(i, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        };
        using F = FolderCompare::Show;
        CHECK(dlg->shown() == (F::ShowDifferent | F::ShowToRight | F::ShowToLeft));   // the same ones not listed
        CHECK(waitFor([&] { return rowOf("onlyLeft.txt").isValid(); }) && !rowOf("same.txt").isValid());
        dlg->setShown(F::ShowToRight);   // only what goes to the right (and folders with differences inside)
        CHECK(rowOf("onlyLeft.txt").isValid() && rowOf("leftnew.txt").isValid() && !rowOf("rightnew.txt").isValid());
        CHECK(!rowOf("differ.txt").isValid() && rowOf("sub").isValid());
        dlg->setShown(F::ShowSame);
        CHECK(rowOf("same.txt").isValid() && !rowOf("onlyLeft.txt").isValid() && !rowOf("sub").isValid());
        dlg->setShown(F::ShowDifferent);   // the name on both sides and the files differ (copied or not)
        CHECK(rowOf("leftnew.txt").isValid() && rowOf("differ.txt").isValid() && rowOf("kind").isValid());
        CHECK(!rowOf("onlyLeft.txt").isValid() && !rowOf("same.txt").isValid());   // on one side and copied: not "Different"
        dlg->setShown(F::ShowAll);
        CHECK(rowOf("same.txt").isValid() && rowOf("differ.txt").isValid() && rowOf("kind").isValid());
        {   // the file list shows it too: the Copy box first, the state after the name; a tree (subfolders compared);
            // while the panel is open, never saved
            QHeaderView* h = p->view()->header();
            CHECK(waitFor([&] { return !h->isSectionHidden(DisplayConfig::Compare); }));
            CHECK(p->compareColumnShown() && h->visualIndex(DisplayConfig::CompareAction) == 0
                  && h->visualIndex(DisplayConfig::Compare) == h->visualIndex(DisplayConfig::Name) + 1);
            bool saved = false;
            for (const DisplayConfig::ColumnSpec& cs : p->display().columns) saved = saved || cs.id.startsWith("compare");
            CHECK(!saved);
            CHECK(p->isRecursive() && p->display().recursive == treeBefore);
            CHECK(waitFor([&] { return p->view()->isExpanded(rowOf("sub")); }));
            auto cell = [&](const QString& name, int role) {
                const QModelIndex i = rowOf(name);
                return i.isValid() ? i.siblingAtColumn(DisplayConfig::Compare).data(role) : QVariant();
            };
            CHECK(waitFor([&] { return rowOf("onlyLeft.txt").isValid(); }));
            CHECK(cell("onlyLeft.txt", Qt::DisplayRole).toString() == "Only here");
            CHECK(cell("leftnew.txt", Qt::DisplayRole).toString() == "Newer here" && cell("rightnew.txt", Qt::DisplayRole).toString() == "Older here");
            CHECK(cell("same.txt", Qt::DisplayRole).toString() == "Same" && cell("differ.txt", Qt::DisplayRole).toString() == "Other size");
            CHECK(cell("onlyLeft.txt", Qt::DecorationRole).isNull());   // words only, no symbol
            CHECK(cell("rightnew.txt", Qt::ToolTipRole).toString().contains("Right:") && cell("rightnew.txt", Qt::DisplayRole).toString() == "Older here");
            const QModelIndex box = rowOf("rightnew.txt").siblingAtColumn(DisplayConfig::CompareAction);   // the arrow apart
            CHECK(box.data(Qt::DisplayRole).toString().isEmpty() && !box.data(Qt::DecorationRole).value<QIcon>().isNull());
            CHECK(box.data(Qt::ToolTipRole).toString().contains("the other side's item here"));   // copied from the right: empty here
            CHECK(FolderCompare::cellData(B + "/rightnew.txt", DisplayConfig::CompareAction, Qt::ToolTipRole).toString().contains("copies it to the left"));
            CHECK(rowOf("sub").siblingAtColumn(DisplayConfig::CompareAction).data(Qt::DecorationRole).isNull());   // on both sides: no box
            CHECK(cell("sub", Qt::DisplayRole).toString().startsWith("Differences inside: 1"));   // sub/deep is only on the left
            CHECK(FolderCompare::cellData(A + "/onlyLeftDir/x/z.txt", DisplayConfig::Compare, Qt::DisplayRole).toString() == "Only here");   // in a folder only here
            CHECK(FolderCompare::cellData(A + "/onlyLeftDir/x/z.txt", DisplayConfig::CompareAction, Qt::ToolTipRole).toString().contains("as a whole"));
            CHECK(FolderCompare::cellData(B + "/rightnew.txt", DisplayConfig::Compare, Qt::DisplayRole).toString() == "Newer here");   // seen from the right
            CHECK(FolderCompare::covers(A + "/sub") && !FolderCompare::covers(R));
        }
        auto actionOf = [&](const QString& rel) {
            for (const FolderCompare::Row& r : dlg->rows()) if (r.rel == rel) return r.action;
            return A_::None;
        };
        CHECK(actionOf("onlyLeft.txt") == A_::ToRight && actionOf("rightnew.txt") == A_::ToLeft && actionOf("onlyRightDir") == A_::ToLeft);
        CHECK(actionOf("differ.txt") == A_::None && actionOf("kind") == A_::None && actionOf("same.txt") == A_::None);
        auto count = [&](int type, int way) {   // the Summary: [files, folders][to the right, to the left]
            const auto* x = dlg->findChild<QLabel*>(QString("compareCount%1%2").arg(type).arg(way));
            return x ? x->text() : QString("-");
        };
        CHECK(count(0, 0) == "2" && count(1, 0) == "2" && count(0, 1) == "1" && count(1, 1) == "1");   // onlyLeftDir and sub/deep
        CHECK(dlg->summary().isEmpty());   // nothing going on
        dlg->setDirection(D::ToRight);
        CHECK(actionOf("rightnew.txt") == A_::None && actionOf("onlyLeft.txt") == A_::ToRight);
        CHECK(count(0, 1) == "0" && count(1, 1) == "0" && count(0, 0) == "2");
        dlg->setDirection(D::Both);
        // a click on an item's box: copy it from this side to the other one, or not; the same file on the other
        // side is then not copied (one action per name); for the whole selection when the clicked item is selected
        auto clickBox = [&](const QString& name) {
            const QModelIndex i = rowOf(name).siblingAtColumn(DisplayConfig::CompareAction);
            p->view()->scrollTo(i);
            QTest::mouseClick(p->view()->viewport(), Qt::LeftButton, {}, p->view()->visualRect(i).center());
        };
        auto tipOf = [&](const QString& path) {
            return FolderCompare::cellData(path, DisplayConfig::CompareAction, Qt::ToolTipRole).toString();
        };
        select({"differ.txt", "kind"});
        clickBox("differ.txt");
        CHECK(actionOf("differ.txt") == A_::ToRight && actionOf("kind") == A_::None);   // a file never replaces a folder
        CHECK(p->selectedPaths().size() == 2);   // the selection stays
        CHECK(tipOf(A + "/differ.txt").contains("copies it to the right") && tipOf(B + "/differ.txt").contains("the other side's item here"));
        CHECK(rowOf("kind").siblingAtColumn(DisplayConfig::CompareAction).data(Qt::DecorationRole).isNull());   // no box
        clickBox("differ.txt");
        CHECK(actionOf("differ.txt") == A_::None && tipOf(B + "/differ.txt").contains("leaves it as it is"));
        clickBox("onlyLeft.txt");   // not selected: just this one
        CHECK(actionOf("onlyLeft.txt") == A_::None && actionOf("differ.txt") == A_::None);
        clickBox("onlyLeft.txt");
        CHECK(actionOf("onlyLeft.txt") == A_::ToRight);
        clickBox("rightnew.txt");   // copied from the right so far: now from here, the right one's box is empty
        CHECK(actionOf("rightnew.txt") == A_::ToRight && tipOf(B + "/rightnew.txt").contains("the other side's item here"));
        p->goTo(B);   // the right folder in the same list: its boxes copy to the left
        CHECK(waitFor([&] { return rowOf("onlyRightDir").isValid(); }));
        clickBox("rightnew.txt");
        CHECK(actionOf("rightnew.txt") == A_::ToLeft && tipOf(A + "/rightnew.txt").contains("the other side's item here"));
        clickBox("differ.txt");
        CHECK(actionOf("differ.txt") == A_::ToLeft);
        clickBox("onlyRightDir");
        CHECK(actionOf("onlyRightDir") == A_::None);
        clickBox("onlyRightDir");
        CHECK(actionOf("onlyRightDir") == A_::ToLeft);
        p->goTo(A);
        CHECK(waitFor([&] { return rowOf("differ.txt").isValid(); }));
        bool again = false;
        QObject::connect(dlg, &ComparePanel::compared, dlg, [&] { again = true; });
        CHECK(dlg->synchronize(false) == 2);
        CHECK(waitFor([&] { return again; }, 30000));
        CHECK(QFileInfo::exists(B + "/onlyLeft.txt") && read(B + "/onlyLeftDir/x/z.txt") == "z" && read(A + "/onlyRightDir/y.txt") == "y");
        CHECK(read(B + "/leftnew.txt") == "new left" && read(A + "/rightnew.txt") == "new right" && read(A + "/differ.txt") == "abcd");
        CHECK(read(B + "/sub/deep/inner.txt") == "i" && QFileInfo(B + "/kind").isFile() && QFileInfo(A + "/kind").isDir());
        int left = 0;
        for (const FolderCompare::Row& r : dlg->rows()) if (r.state != S::Same) ++left;
        CHECK(left == 1);   // only the file and the folder named "kind"
        l->compareDock()->close();   // closed: the column goes, the panel is empty
        CHECK(l->source()->view()->header()->isSectionHidden(DisplayConfig::Compare) && !l->source()->compareColumnShown());
        CHECK(dlg->left().isEmpty() && dlg->rows().isEmpty() && !FolderCompare::covers(A));
        CHECK(FolderCompare::cellData(A + "/differ.txt", DisplayConfig::Compare, Qt::DisplayRole).isNull());
        CHECK(l->source()->isRecursive() == treeBefore);   // the tree view as before
        l->close();

        // Compare contents: files of the same size are read; then two file lists of a comparison scroll, and open
        // and close folders, together
        const QString C = R + "/cmp/c", E = R + "/cmp/e";
        put(C + "/content.txt", "abc", old); put(E + "/content.txt", "abd", old);   // same size and time
        put(C + "/bytes.txt", "xyz", old);   put(E + "/bytes.txt", "xyz", later);   // same bytes, other time
        put(C + "/zdir/in.txt", "1", old);   put(E + "/zdir/in.txt", "22", old);
        for (int i = 0; i < 80; ++i) {
            const QString n = QString("/f%1.txt").arg(i, 2, 10, QChar('0'));
            put(C + n, "same", old);
            put(E + n, "same", old);
        }
        auto stateOf = [](const FolderCompare::Result& r, const QString& rel) {
            for (const FolderCompare::Row& x : r.rows) if (x.rel == rel) return x.state;
            return S::Kinds;   // no row
        };
        const FolderCompare::Result plain = FolderCompare::compare(C, E, true), bytes = FolderCompare::compare(C, E, true, {}, true);
        CHECK(stateOf(plain, "content.txt") == S::Same && stateOf(plain, "bytes.txt") == S::RightNewer);
        CHECK(stateOf(bytes, "content.txt") == S::Content && stateOf(bytes, "bytes.txt") == S::Same && stateOf(bytes, "zdir/in.txt") == S::Differ);
        CHECK(FolderCompare::canCompareContents(C, E) && !FolderCompare::canCompareContents(C, R + "/cmp/x.zip"));
        Window* l1 = Window::openNew(C);
        Window* l2 = Window::openNew(E);
        l1->resize(700, 420);
        l2->resize(700, 420);
        CHECK(waitFor([&] { return l1->isVisible() && l2->isVisible(); }));
        l1->runCommand("file.compareFolders", {{"left", C}, {"right", E}});
        auto* dlg2 = l1->findChild<ComparePanel*>("comparePanel");
        CHECK(dlg2 && waitFor([&] { return !dlg2->isComparing(); }, 15000));
        auto* contents = dlg2->findChild<QCheckBox*>("compareContents");
        CHECK(contents && contents->isEnabled());
        contents->setChecked(true);   // compares again, reading the files
        CHECK(waitFor([&] { return !dlg2->isComparing(); }, 15000));
        CHECK(FolderCompare::cellData(C + "/content.txt", DisplayConfig::Compare, Qt::DisplayRole).toString() == "Other content");
        CHECK(FolderCompare::cellData(C + "/bytes.txt", DisplayConfig::Compare, Qt::DisplayRole).toString() == "Same");
        dlg2->setShown(F::ShowAll);
        FilePane* p1 = l1->source();
        FilePane* p2 = l2->source();
        auto topOf = [](FilePane* pane) {   // the name of the top row (the Copy column comes first)
            return pane->view()->QTreeView::indexAt(QPoint(0, 0)).siblingAtColumn(DisplayConfig::Name).data().toString();
        };
        CHECK(waitFor([&] { return rowIn(p1, "f79.txt").isValid() && rowIn(p2, "f79.txt").isValid() && p2->compareColumnShown(); }));
        CHECK(waitFor([&] { return p1->view()->isExpanded(rowIn(p1, "zdir")) && p2->view()->isExpanded(rowIn(p2, "zdir")); }));
        QScrollBar* bar = p1->view()->verticalScrollBar();
        CHECK(waitFor([&] { return bar->maximum() > 0 && p2->view()->verticalScrollBar()->maximum() > 0; }));   // laid out
        p1->view()->scrollTo(rowIn(p1, "f10.txt"), QAbstractItemView::PositionAtTop);   // the other list follows
        CHECK(topOf(p1) == "f10.txt" && topOf(p2) == "f10.txt");   // near the top: both lists can get there
        p2->view()->verticalScrollBar()->setValue(0);   // and the other way round
        CHECK(topOf(p1) == topOf(p2) && p1->view()->verticalScrollBar()->value() == 0);
        p1->view()->collapse(rowIn(p1, "zdir"));   // a folder closed on one side is closed on the other
        CHECK(!p2->view()->isExpanded(rowIn(p2, "zdir")));
        p2->view()->expand(rowIn(p2, "zdir"));
        CHECK(p1->view()->isExpanded(rowIn(p1, "zdir")));
        l1->compareDock()->close();
        bar->setValue(bar->maximum());   // no comparison: each list on its own
        CHECK(p2->view()->verticalScrollBar()->value() == 0);
        l1->close();
        l2->close();
    }

    // ------------------------------------------------------------ tabs in several rows
    {
        Window* l = Window::openNew(R);
        CHECK(waitFor([&] { return l->isVisible(); }));
        l->resize(420, 500);
        for (int i = 0; i < 11; ++i) l->runCommand("tab.new", {});
        WindowTabBar* bar = l->tabs()->tabBar();
        CHECK(DisplayConfig::load().tabsRows && bar->multiRow());
        CHECK(waitFor([&] { return bar->rowCount() > 1; }));
        CHECK(waitFor([&] { return bar->height() >= bar->rowCount() * bar->tabRect(0).height(); }));
        const int plus = bar->plusIndex();
        CHECK(plus == bar->count() - 1 && bar->tabRect(plus).y() > 0);   // "+" at the end of the last row
        bool inside = true, apart = true, found = true;
        for (int i = 0; i < bar->count(); ++i) {
            inside = inside && bar->rect().contains(bar->tabRect(i));
            found = found && bar->tabAt(bar->tabRect(i).center()) == i;
            for (int j = i + 1; j < bar->count(); ++j) apart = apart && !bar->tabRect(i).intersects(bar->tabRect(j));
        }
        CHECK(inside && apart && found);
        const int last = plus - 1;                                      // a tab in a lower row
        CHECK(bar->tabRect(last).y() > 0);
        QWidget* close = bar->tabButton(last, QTabBar::RightSide);
        CHECK(close && bar->tabRect(last).contains(close->geometry()));   // its close button is on it
        QTest::mouseClick(bar, Qt::LeftButton, {}, bar->tabRect(last).center());
        CHECK(l->tabs()->currentIndex() == last);
        // moving the first tab into the lower row with the mouse
        QWidget* first = l->tabs()->widget(0);
        QTest::mousePress(bar, Qt::LeftButton, {}, bar->tabRect(0).center());
        QTest::mouseMove(bar, bar->tabRect(0).center() + QPoint(QApplication::startDragDistance() + 2, 0));
        QTest::mouseMove(bar, bar->tabRect(last).center());
        QTest::mouseRelease(bar, Qt::LeftButton, {}, bar->tabRect(last).center());
        CHECK(l->tabs()->indexOf(first) == last && bar->plusIndex() == bar->count() - 1);
        CHECK(l->tabs()->currentWidget() == first);
        {
            PreferencesDialog dlg;
            dlg.showPage("tabs");
            auto* rows = dlg.findChild<QCheckBox*>("tabsRows");
            CHECK(rows && rows->isChecked());
            rows->setChecked(false);
            dlg.apply();
        }
        CHECK(!DisplayConfig::load().tabsRows && !bar->multiRow() && bar->rowCount() == 1);
        CHECK(waitFor([&] { return bar->tabRect(bar->plusIndex()).y() == 0; }));
        {
            PreferencesDialog dlg;
            dlg.findChild<QCheckBox*>("tabsRows")->setChecked(true);
            dlg.apply();
        }
        CHECK(bar->multiRow() && waitFor([&] { return bar->rowCount() > 1; }));
        close = bar->tabButton(last, QTabBar::RightSide);
        CHECK(close && bar->tabRect(last).contains(close->geometry()));
        l->close();
    }

    // ------------------------------------------------------------ cut files: faded; paste in the recursive view
    {
        const QString C = R + "/cutpaste";
        QDir().mkpath(C + "/sub/inner");
        QDir().mkpath(C + "/other");
        touch(C + "/a.txt", 3);
        touch(C + "/b.txt", 4);
        touch(C + "/other/o.txt", 5);
        Window* l = Window::openNew(C);
        CHECK(waitFor([&] { return l->isVisible(); }));
        FilePane* p = l->source();
        FileView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 4; }));
        settle();
        // Cut: the items are marked until pasted; the delegate draws them faded
        p->selectPath(C + "/a.txt");
        CHECK(waitFor([&] { return p->selectedPaths() == QStringList{C + "/a.txt"}; }));
        int changes = 0;
        QObject::connect(FileClipboard::Notifier::instance(), &FileClipboard::Notifier::cutChanged, l, [&] { ++changes; });
        l->runCommand("edit.cutFiles", {});
        CHECK(FileClipboard::isCut(C + "/a.txt") && !FileClipboard::isCut(C + "/b.txt") && changes >= 1);
        CHECK(FileClipboard::isCut(QDir::toNativeSeparators(C + "/a.txt")));
        auto* del = static_cast<RenameDelegate*>(v->itemDelegate());
        CHECK(del->isCut && del->isCut(rowByName(v, v->rootIndex(), "a.txt")) && !del->isCut(rowByName(v, v->rootIndex(), "b.txt")));
        {   // drawn: the cut row's icon is fainter than the other one's
            p->clearSelection();
            v->setCurrentIndex(QModelIndex());
            settle(50);
            QImage img(v->viewport()->size(), QImage::Format_ARGB32);
            img.fill(Qt::white);
            v->viewport()->render(&img);
            auto ink = [&](const QModelIndex& i) {
                const QRect r = v->visualRect(i);
                long sum = 0;
                for (int y = r.top(); y <= r.bottom(); ++y)
                    for (int x = r.left(); x < r.left() + 22 && x <= r.right(); ++x) sum += 255 - qGray(img.pixel(x, y));
                return sum;
            };
            CHECK(ink(rowByName(v, v->rootIndex(), "a.txt")) < ink(rowByName(v, v->rootIndex(), "b.txt")));
        }
        FileClipboard::put({C + "/b.txt"}, false);            // something else on the clipboard: no longer cut
        CHECK(!FileClipboard::isCut(C + "/a.txt"));

        // recursive view: paste goes into the selected folder, or the folder of the selected file
        DisplayConfig dc = DisplayConfig::defaults();
        dc.recursiveDepth = 3;
        p->applyDisplay(dc);
        p->setRecursive(true);
        QModelIndex sub;
        CHECK(waitFor([&] { sub = rowByName(v, v->rootIndex(), "sub"); return sub.isValid() && rowByName(v, sub, "inner").isValid(); }));
        p->selectPath(C + "/a.txt");
        CHECK(waitFor([&] { return p->selectedPaths() == QStringList{C + "/a.txt"}; }));
        l->runCommand("edit.cutFiles", {});
        CHECK(p->pasteTarget() == C);                            // a file in the top folder
        v->selectionModel()->select(rowByName(v, sub, "inner"), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        CHECK(p->pasteTarget() == C + "/sub/inner");
        l->runCommand("edit.paste", {});
        CHECK(waitFor([&] { return QFileInfo::exists(C + "/sub/inner/a.txt") && !QFileInfo::exists(C + "/a.txt"); }, 8000));
        CHECK(!FileClipboard::isCut(C + "/a.txt"));               // pasted once: no longer cut
        QPersistentModelIndex other = rowByName(v, v->rootIndex(), "other");
        CHECK(waitFor([&] { other = rowByName(v, v->rootIndex(), "other"); return other.isValid() && rowByName(v, other, "o.txt").isValid(); }));
        v->selectionModel()->select(rowByName(v, other, "o.txt"), QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        CHECK(p->pasteTarget() == C + "/other");                 // a file inside a folder: that folder
        p->setRecursive(false);
        CHECK(p->pasteTarget() == C);                            // the normal view: the folder shown

        // a folder's right-click menu: Paste into Folder
        QStringList entries;
        ContextMenu::setTestHook([&](QMenu* m) {
            entries.clear();
            for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->objectName();
            for (QAction* a : m->actions()) if (a->objectName() == "edit.pasteInto") a->trigger();
        });
        FileClipboard::put({C + "/b.txt"}, true);
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 3; }));
        QTest::mouseClick(v->viewport(), Qt::RightButton, {}, onName(v, rowByName(v, v->rootIndex(), "other")));
        CHECK(entries.contains("edit.pasteInto"));
        CHECK(waitFor([&] { return QFileInfo::exists(C + "/other/b.txt") && !QFileInfo::exists(C + "/b.txt"); }, 8000));
        ContextMenu::setTestHook({});
        l->close();
    }

    // ------------------------------------------------------------ undo history: steps, trash, overwritten files
    {
        const QString U = R + "/undo";
        QDir().mkpath(U + "/dst");
        auto write = [](const QString& f, const QByteArray& data) {
            QFile o(f);
            CHECK(o.open(QIODevice::WriteOnly));
            o.write(data);
        };
        auto read = [](const QString& f) {
            QFile i(f);
            CHECK(i.open(QIODevice::ReadOnly));
            return i.readAll();
        };
        Undo::clear();
        Undo::setMaxSteps(3);
        for (int i = 0; i < 5; ++i) Undo::push(Undo::make(Undo::NewFolder, {{QString(), U + QStringLiteral("/n%1").arg(i)}}));
        CHECK(Undo::history().size() == 3 && Undo::history().last().items.first().second == U + "/n4");
        Undo::setMaxSteps(2);
        CHECK(Undo::history().size() == 2);
        Undo::setMaxSteps(0);                                       // off: nothing is kept
        CHECK(!Undo::canUndo());
        Undo::push(Undo::make(Undo::NewFolder, {{QString(), U + "/x"}}));
        CHECK(!Undo::canUndo());
        Undo::setMaxSteps(30);

        // several steps at once (Undo History: "Undo to Here"), newest first
        for (const char* n : {"f1", "f2", "f3"}) {
            QDir().mkpath(U + "/" + n);
            Undo::push(Undo::make(Undo::NewFolder, {{QString(), U + "/" + n}}));
        }
        Window* l = Window::openNew(U);
        CHECK(waitFor([&] { return l->isVisible(); }));
        {
            UndoHistoryDialog dlg(l);
            auto* list = dlg.findChild<QTreeWidget*>("undoList");
            CHECK(list && list->topLevelItemCount() == 3 && list->topLevelItem(0)->text(1).contains("f3"));
            CHECK(dlg.undoTo(1));                                    // f3 and f2
            CHECK(list->topLevelItemCount() == 1 && list->topLevelItem(0)->text(1).contains("f1"));
        }
        CHECK(!QFileInfo::exists(U + "/f3") && !QFileInfo::exists(U + "/f2") && QFileInfo::exists(U + "/f1"));
        CHECK(CommandRegistry::instance().find("edit.undo") && CommandRegistry::instance().find("edit.undoHistory"));
        l->runCommand("edit.undo", {});                             // Ctrl+Z
        CHECK(!QFileInfo::exists(U + "/f1") && !Undo::canUndo());

        // a delete to the trash comes back from the trash
        const QString trashDir = QDir::homePath() + "/.local/share/Trash";
        write(U + "/gone.txt", "keep me");
        {
            Job j(Job::Delete, {U + "/gone.txt"}, {}, /*toTrash=*/true);
            j.run([](const QString&, const QString&) { return Job::Skip; });
            CHECK(!QFileInfo::exists(U + "/gone.txt"));
            const Undo::Step st = Undo::stepFor(&j);
            CHECK(st.kind == Undo::Delete && st.items.size() == 1 && QFileInfo::exists(st.items.first().second));
            Undo::push(st);
        }
        CHECK(Undo::describe().contains("gone.txt") && Undo::describe().contains("trash"));
        const QString inTrash = Undo::history().last().items.first().second;
        QString msg;
        CHECK(Undo::undoLast(&msg));
        CHECK(read(U + "/gone.txt") == "keep me" && !QFileInfo::exists(inTrash));
#ifndef Q_OS_WIN
        CHECK(!QFileInfo::exists(trashDir + "/info/" + QFileInfo(inTrash).fileName() + ".trashinfo"));
#endif
        // a permanent delete cannot be undone: no step
        write(U + "/perm.txt", "x");
        {
            Job j(Job::Delete, {U + "/perm.txt"}, {}, /*toTrash=*/false);
            j.run([](const QString&, const QString&) { return Job::Skip; });
            CHECK(Undo::stepFor(&j).items.isEmpty());
        }

        // overwritten files: with the option they go to the trash first and come back
        Undo::setTrashOverwritten(true);
        write(U + "/new.txt", "new");
        write(U + "/dst/new.txt", "old");
        {
            Job j(Job::Copy, {U + "/new.txt"}, U + "/dst");
            j.run([](const QString&, const QString&) { return Job::Overwrite; });
            CHECK(read(U + "/dst/new.txt") == "new");
            const Undo::Step st = Undo::stepFor(&j);
            CHECK(st.kind == Undo::Copy && st.items.size() == 1 && st.trashed.size() == 1);
            Undo::push(st);
        }
        CHECK(Undo::describe().contains("overwritten"));
        CHECK(Undo::undoLast(&msg));
        CHECK(read(U + "/dst/new.txt") == "old" && read(U + "/new.txt") == "new");
        // a move that overwrote: the item goes back, the old one returns
        write(U + "/dst/new.txt", "old");
        {
            Job j(Job::Move, {U + "/new.txt"}, U + "/dst");
            j.run([](const QString&, const QString&) { return Job::Overwrite; });
            CHECK(!QFileInfo::exists(U + "/new.txt") && read(U + "/dst/new.txt") == "new");
            Undo::push(Undo::stepFor(&j));
        }
        CHECK(Undo::undoLast(&msg));
        CHECK(read(U + "/new.txt") == "new" && read(U + "/dst/new.txt") == "old");
        // without the option an overwrite is not undoable
        Undo::setTrashOverwritten(false);
        {
            Job j(Job::Copy, {U + "/new.txt"}, U + "/dst");
            j.run([](const QString&, const QString&) { return Job::Overwrite; });
            const Undo::Step st = Undo::stepFor(&j);
            CHECK(st.items.isEmpty() && st.trashed.isEmpty());
        }

        // Preferences > Windows > Undo
        {
            PreferencesDialog dlg;
            dlg.showPage("undo");
            auto* steps = dlg.findChild<QSpinBox*>("undoSteps");
            auto* trash = dlg.findChild<QCheckBox*>("undoTrashOverwritten");
            CHECK(steps && trash && steps->value() == 30 && !trash->isChecked());
            steps->setValue(7);
            trash->setChecked(true);
            dlg.apply();
        }
        DisplayConfig dc = DisplayConfig::load();
        CHECK(dc.undoSteps == 7 && dc.undoTrashOverwritten && Undo::maxSteps() == 7 && Undo::trashOverwritten());
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
        dc.undoSteps = 30;
        dc.undoTrashOverwritten = false;
        DisplayConfig::save(dc);
        dc.applyGlobal();

        // Preferences > Windows > Jobs and Log: the name of a copy, with its example
        {
            PreferencesDialog dlg;
            dlg.showPage("jobs");
            auto* name = dlg.findChild<QLineEdit*>("copyName");
            auto* preview = dlg.findChild<QLabel*>("copyNamePreview");
            CHECK(name && preview && name->text() == Job::defaultCopyPattern());
            name->setText("Copy of {name}");
            CHECK(preview->text().contains(Job::copyName("Copy of {name}", QObject::tr("Pictures"), true, 2)));
            dlg.apply();
        }
        dc = DisplayConfig::load();
        CHECK(dc.copyName == "Copy of {name}[ ({n})]" && Job::copyPattern() == dc.copyName);
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
        {
            PreferencesDialog dlg;   // the built-in pattern again: stored as ""
            dlg.findChild<QLineEdit*>("copyName")->setText(Job::defaultCopyPattern());
            dlg.apply();
        }
        CHECK(DisplayConfig::load().copyName.isEmpty() && Job::copyPattern() == Job::defaultCopyPattern());
        l->close();
    }


    // ------------------------------------------------------------ settings sets, reset configuration
    {
        struct MemSecrets : Secrets::Backend {
            QMap<QString, QString> items;
            bool store(const QString& k, const QString& s) override { items[k] = s; return true; }
            std::optional<QString> load(const QString& k) override
            { return items.contains(k) ? std::optional<QString>(items.value(k)) : std::nullopt; }
            bool remove(const QString& k) override { items.remove(k); return true; }
        };
        auto secrets = std::make_shared<MemSecrets>();
        Secrets::setBackend(secrets);
        auto readJ = [](const QString& f) { QFile x(f); CHECK(x.open(QIODevice::ReadOnly)); return QJsonDocument::fromJson(x.readAll()).object(); };
        auto writeJ = [](const QString& f, const QJsonObject& o) {
            QDir().mkpath(QFileInfo(f).absolutePath());
            QFile x(f); CHECK(x.open(QIODevice::WriteOnly)); x.write(QJsonDocument(o).toJson());
        };
        const QString cfgDir = ToolbarBuilder::configDir();

        // the zip writer: CRC-32 check value, and an archive unzip accepts
        CHECK(ZipWriter::crc32("123456789") == 0xCBF43926u);
        CHECK(ZipWriter::crc32({}) == 0u);

        // nothing chosen yet: every group uses "Default"
        for (const SettingsSets::Group& g : SettingsSets::groups()) CHECK(SettingsSets::active(g.id) == "Default");
        CHECK(SettingsSets::groups().size() == 9);

        // toolbars: switching to a new set starts as a copy, changes stay with that set
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        const QJsonArray original = cfg["toolbars"].toArray();
        CHECK(original.size() >= 2);
        QString err;
        CHECK(SettingsSets::switchTo("toolbars", "Minimal", &err));
        CHECK(SettingsSets::active("toolbars") == "Minimal");
        CHECK(QFileInfo::exists(SettingsSets::folderOf("toolbars", "Default") + "/settings.json"));   // existing setup -> Default
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == original);
        cfg = ToolbarBuilder::loadConfig();
        QJsonArray fewer = original;
        fewer.removeLast();
        cfg["toolbars"] = fewer;
        ToolbarBuilder::saveUserConfig(cfg);
        // a display setting changed meanwhile belongs to another group and must survive the switch
        DisplayConfig dc = DisplayConfig::load();
        dc.undoSteps = 12;
        DisplayConfig::save(dc);
        CHECK(SettingsSets::switchTo("toolbars", "Default", &err));
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == original);
        CHECK(DisplayConfig::load().undoSteps == 12);
        CHECK(SettingsSets::switchTo("toolbars", "Minimal", &err));
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == fewer);   // the switch saved it
        CHECK(SettingsSets::sets("toolbars") == (QStringList{"Default", "Minimal"}));

        // display groups: only their own keys change
        CHECK(SettingsSets::switchTo("windows", "Quiet", &err));
        dc = DisplayConfig::load();
        dc.undoSteps = 3;
        dc.tabsCloseButtons = false;   // "tabs" group, not "windows"
        DisplayConfig::save(dc);
        CHECK(SettingsSets::switchTo("windows", "Default", &err));
        dc = DisplayConfig::load();
        CHECK(dc.undoSteps == 12 && !dc.tabsCloseButtons);
        CHECK(Undo::maxSteps() == 12);   // applied to the running program
        CHECK(SettingsSets::switchTo("windows", "Quiet", &err));
        CHECK(DisplayConfig::load().undoSteps == 3);

        // reset one group: built-in values, others untouched
        CHECK(SettingsSets::resetToDefaults("windows"));
        dc = DisplayConfig::load();
        CHECK(dc.undoSteps == DisplayConfig::defaults().undoSteps && !dc.tabsCloseButtons);
        CHECK(readJ(SettingsSets::folderOf("windows", "Quiet") + "/settings.json")["display"].toObject().contains("undo"));
        dc.tabsCloseButtons = true;
        DisplayConfig::save(dc);

        // create from defaults, rename, delete (never the active one)
        CHECK(SettingsSets::create("toolbars", "Stock", true, &err));
        CHECK(readJ(SettingsSets::folderOf("toolbars", "Stock") + "/settings.json")["toolbars"].toArray()
              == ToolbarBuilder::defaultConfig()["toolbars"].toArray());
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == fewer);   // the active one stays in place
        CHECK(!SettingsSets::create("toolbars", "stock", false, &err) && !err.isEmpty());   // names ignore case
        CHECK(!SettingsSets::create("toolbars", "a/b", false, &err));
        CHECK(SettingsSets::rename("toolbars", "Minimal", "Lean", &err));
        CHECK(SettingsSets::active("toolbars") == "Lean" && QFileInfo(SettingsSets::folderOf("toolbars", "Lean")).isDir());
        CHECK(!SettingsSets::remove("toolbars", "Lean", &err) && !err.isEmpty());
        CHECK(SettingsSets::remove("toolbars", "Stock", &err));
        CHECK(SettingsSets::sets("toolbars") == (QStringList{"Default", "Lean"}));

        // file groups: scripts as a folder (layouts are no group: each one holds settings itself)
        for (const SettingsSets::Group& g : SettingsSets::groups()) CHECK(g.id != "layouts");
        touch(cfgDir + "/scripts/hello.js", 10);
        CHECK(SettingsSets::switchTo("scripts", "None", &err));
        CHECK(SettingsSets::resetToDefaults("scripts"));
        CHECK(!QFileInfo::exists(cfgDir + "/scripts/hello.js"));
        CHECK(SettingsSets::switchTo("scripts", "Default", &err));
        CHECK(QFileInfo::exists(cfgDir + "/scripts/hello.js"));

        // export a set as a zip
        const QString zip = R + "/toolbars-lean.zip";
        CHECK(SettingsSets::exportSet("toolbars", "Lean", zip, &err));
        QFile zf(zip);
        CHECK(zf.open(QIODevice::ReadOnly) && zf.read(4) == QByteArray("PK\x03\x04", 4));
        zf.close();
        if (!QStandardPaths::findExecutable("unzip").isEmpty()) {
            QProcess p;
            p.start("unzip", {"-t", zip});
            CHECK(p.waitForFinished(10000) && p.exitCode() == 0);
            p.start("unzip", {"-l", zip});
            p.waitForFinished(10000);
            CHECK(QString::fromUtf8(p.readAllStandardOutput()).contains("toolbars/Lean/settings.json"));
        }

        // Preferences > General > Settings Sets: a combo per group switches at once
        {
            PreferencesDialog dlg;
            dlg.showPage("sets");
            auto* table = dlg.findChild<QTableWidget*>("setsTable");
            auto* box = dlg.findChild<QComboBox*>("set_toolbars");
            CHECK(table && table->rowCount() == 9 && box && box->currentText() == "Lean" && box->count() == 2);
            box->setCurrentText("Default");
            emit box->activated(box->currentIndex());
            CHECK(SettingsSets::active("toolbars") == "Default");
            CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == original);
        }
        // the command (toolbar buttons) does the same
        Window* l = Window::openNew(R);
        l->runCommand("settings.switchSet", {{"group", "toolbars"}, {"set", "Lean"}});
        CHECK(SettingsSets::active("toolbars") == "Lean");

        // Reset Configuration: what goes depends on the parts chosen
        writeJ(cfgDir + "/servers.json", QJsonObject{{"servers", QJsonArray{QJsonObject{{"name", "box"}, {"url", "sftp://a@b"}, {"id", "s1"}}}}});
        writeJ(SettingsSets::folderOf("sftp", "Other") + "/servers.json",
               QJsonObject{{"servers", QJsonArray{QJsonObject{{"name", "x"}, {"url", "sftp://c@d"}, {"id", "s2"}}}}});
        secrets->items["sftp/s1/password"] = "pw";
        secrets->items["sftp/s2/passphrase"] = "pp";
        secrets->items["unrelated"] = "keep";
        QSettings().setValue("window/geometry", QByteArray("xyz"));
        RecentFolders::add(R);

        // what can be reset: each part with its text; the layout in use is named
        using SS = SettingsSets::ResetPart;
        CHECK(SettingsSets::resetItems().size() == 10 && SettingsSets::resetItems().first().title.contains(Layouts::current()));
        CHECK(SettingsSets::resetPartsOf("layout, session") == (SS::ResetLayout | SS::ResetSession));
        CHECK(SettingsSets::resetPartsOf("configuration") == SettingsSets::kResetConfiguration && SettingsSets::resetPartsOf("nonsense") == 0);
        CHECK(!(SettingsSets::kResetConfiguration & (SS::ResetScripts | SS::ResetSftpBookmarks | SS::ResetSftpPasswords)));
        {   // the dialog: a choice on the left checks its parts; other boxes make it an own choice
            ResetConfigDialog dlg;
            CHECK(dlg.choice() == 0 && dlg.parts() == SettingsSets::kResetConfiguration);
            CHECK(dlg.findChild<QListWidget*>("resetChoices")->item(1)->text().contains(Layouts::current()));
            dlg.choose(1);
            CHECK(dlg.parts() == SS::ResetLayout && !dlg.findChild<QLabel*>("resetAbout")->text().isEmpty());
            {   // the box under the mouse: its line below the boxes, no tooltip
                auto* box = dlg.findChild<QCheckBox*>(QString("resetPart%1").arg(int(SS::ResetSession)));
                QEvent enter(QEvent::Enter);
                QCoreApplication::sendEvent(box, &enter);
                CHECK(box->toolTip().isEmpty() && dlg.findChild<QLabel*>("resetHint")->text() == SettingsSets::resetItems().at(3).text);
            }
            dlg.findChild<QCheckBox*>(QString("resetPart%1").arg(int(SS::ResetScripts)))->setChecked(true);
            CHECK(dlg.choice() == 3 && dlg.parts() == (SS::ResetLayout | SS::ResetScripts));
            dlg.setParts(SettingsSets::kResetEverything);
            CHECK(dlg.choice() == 2);
            dlg.setParts(0);
            CHECK(dlg.choice() == 3 && !dlg.findChild<QPushButton*>("resetRestart")->isEnabled());
        }
        // the normal reset (no parts given): the configuration goes; scripts, SFTP bookmarks and passwords stay
        touch(cfgDir + "/scripts/keep.js");
        l->runCommand("settings.resetAll", {{"confirm", false}, {"stay", true}});
        CHECK(QFileInfo::exists(cfgDir + "/servers.json") && QFileInfo::exists(cfgDir + "/scripts/keep.js"));
        CHECK(QFileInfo::exists(SettingsSets::folderOf("sftp", "Other")) && !QFileInfo::exists(SettingsSets::folderOf("toolbars", "Lean")));
        CHECK(secrets->items.contains("sftp/s1/password") && secrets->items.contains("sftp/s2/passphrase"));
        CHECK(!QSettings().contains("window/geometry") && RecentFolders::all().isEmpty() && !QFileInfo::exists(Layouts::sessionFile()));
        CHECK(SettingsSets::active("toolbars") == "Default");
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == ToolbarBuilder::defaultConfig()["toolbars"].toArray());
        // only the layout in use: the other parts stay
        QSettings().setValue("window/geometry", QByteArray("xyz"));
        l->runCommand("settings.resetAll", {{"confirm", false}, {"stay", true}, {"parts", "layout"}});
        CHECK(QSettings().contains("window/geometry") && QFileInfo::exists(Layouts::sessionFile()));   // saved, not reset
        qApp->setProperty("maestroNoStateSave", QVariant());

        // everything, as at a fresh install: back up, then everything goes, saved passwords too
        l->runCommand("settings.switchSet", {{"group", "toolbars"}, {"set", "Lean"}});
        RecentFolders::add(R);
        const QString backup = R + "/backup.zip";
        l->runCommand("settings.resetAll", {{"confirm", false}, {"backup", backup}, {"stay", true}, {"parts", "everything"}});
        CHECK(QFileInfo(backup).size() > 100);
        if (!QStandardPaths::findExecutable("unzip").isEmpty()) {
            QProcess p;
            p.start("unzip", {"-l", backup});
            p.waitForFinished(10000);
            const QString list = QString::fromUtf8(p.readAllStandardOutput());
            CHECK(list.contains("Directory Maestro/servers.json") && list.contains("Directory Maestro/sets/toolbars/Lean/settings.json")
                  && list.contains("state.json"));
            p.start("unzip", {"-p", backup, "state.json"});
            p.waitForFinished(10000);
            CHECK(QJsonDocument::fromJson(p.readAllStandardOutput()).object().contains("window/geometry"));
        }
        CHECK(!QFileInfo::exists(cfgDir));
        CHECK(secrets->items.keys() == QStringList{"unrelated"});
        CHECK(!QSettings().contains("window/geometry") && RecentFolders::all().isEmpty());
        CHECK(qApp->property("maestroNoStateSave").toBool());
        CHECK(SettingsSets::active("toolbars") == "Default");
        CHECK(ToolbarBuilder::loadConfig()["toolbars"].toArray() == ToolbarBuilder::defaultConfig()["toolbars"].toArray());
        qApp->setProperty("maestroNoStateSave", QVariant());

        // the zip reader: what ZipWriter wrote comes back (stored and packed entries); damage is found
        {
            QByteArray noise(70000, Qt::Uninitialized);
            QRandomGenerator gen(7);
            for (char& ch : noise) ch = char(gen.bounded(256));
            QByteArray text;
            for (int i = 0; i < 5000; ++i) text += "line " + QByteArray::number(i % 97) + " of a settings file\n";
            const QList<QPair<QString, QByteArray>> entries{
                {"a/empty.txt", {}}, {"a/short.txt", "hello"}, {"a/fixed.txt", QByteArray(60, 'a')}, {"b/noise.bin", noise}, {"b/text.txt", text}, {"c/\u00e4.json", "{}"}};
            {
                ZipWriter w(R + "/rt.zip");
                for (const auto& [n, d] : entries) CHECK(w.addFile(n, d));
                CHECK(w.close());
            }
            ZipReader z(R + "/rt.zip");
            CHECK(z.isOpen() && z.names().size() == entries.size());
            for (const auto& [n, d] : entries) {
                bool ok = false;
                CHECK(z.read(n, &ok) == d && ok);
            }
            bool ok = true;
            CHECK(z.read("missing", &ok).isEmpty() && !ok);
            QFile f(R + "/rt.zip");
            CHECK(f.open(QIODevice::ReadWrite));
            QByteArray all = f.readAll();
            const qsizetype at = all.indexOf("b/text.txt") + 10 + 40;   // inside the packed text
            all[at] = char(all[at] ^ 0x55);
            f.seek(0);
            f.write(all);
            f.close();
            CHECK(ZipReader(R + "/rt.zip").read("b/text.txt", &ok).isEmpty() && !ok);
            CHECK(!ZipReader(R + "/nothing.zip").isOpen());
        }
        // Restore Configuration: a file that is no backup changes nothing; the backup brings everything back,
        // the remembered state too; saved passwords are not in it and stay as they are
        {
            touch(R + "/no.zip");
            QString err;
            CHECK(!SettingsSets::restoreBackup(R + "/no.zip", &err) && !err.isEmpty() && !QFileInfo::exists(cfgDir + "/servers.json"));
            QSettings().setValue("later/value", 1);
            l->runCommand("settings.restoreBackup", {{"file", backup}, {"confirm", false}, {"stay", true}});
            CHECK(QFileInfo::exists(cfgDir + "/servers.json") && QFileInfo::exists(cfgDir + "/scripts/keep.js"));
            CHECK(SettingsSets::active("toolbars") == "Lean" && QFileInfo::exists(SettingsSets::folderOf("sftp", "Other")));
            CHECK(QSettings().value("window/geometry").toByteArray() == QByteArray("xyz") && !QSettings().contains("later/value"));
            CHECK(secrets->items.keys() == QStringList{"unrelated"});
            qApp->setProperty("maestroNoStateSave", QVariant());
        }
        l->close();
        Secrets::setBackend(nullptr);
        DisplayConfig::defaults().applyGlobal();
    }



    // ------------------------------------------------------------ the default menus: every command once
    {
        auto commandsOf = [](const QJsonObject& cfg, const QString& label) {
            QStringList l;
            for (const QJsonValue& b : cfg["toolbars"].toArray())
                if (b.toObject()["id"] == "menus")
                    for (const QJsonValue& m : b.toObject()["items"].toArray()) {
                        if (label.isEmpty()) { if (m.toObject().contains("command")) l << m.toObject()["command"].toString(); continue; }
                        if (m.toObject()["label"] == label)
                            for (const QJsonValue& e : m.toObject()["items"].toArray())
                                l << (e.toObject()["type"] == "separator" ? QStringLiteral("-") : e.toObject()["command"].toString());
                    }
            return l;
        };
        // the defaults: every command once in the menus (Sort By entries differ by their arguments)
        {
            QMap<QString, int> seen;
            std::function<void(const QJsonArray&)> walk = [&](const QJsonArray& a) {
                for (const QJsonValue& v : a) {
                    const QJsonObject o = v.toObject();
                    if (o.contains("command") && o["command"] != "view.sortBy") ++seen[o["command"].toString()];
                    walk(o["items"].toArray());
                }
            };
            walk(ToolbarBuilder::defaultConfig()["toolbars"].toArray()[0].toObject()["items"].toArray());
            for (auto it = seen.cbegin(); it != seen.cend(); ++it)
                if (it.value() != 1) { std::printf("  twice in the menus: %s\n", qPrintable(it.key())); CHECK(false); }
        }
        // a toolbar set saved by a version older than the oldest supported one: the default toolbars
        {
            const QJsonArray oldBars = QJsonDocument::fromJson(R"([{"id":"menus","items":[
                {"type":"menu","label":"View","items":[{"command":"view.showHidden"}]}]}])").array();
            QJsonObject saved{{"toolbars", oldBars}, {"configVersion", 19}};
            QDir().mkpath(SettingsSets::folderOf("toolbars", "Old"));
            QFile f(SettingsSets::folderOf("toolbars", "Old") + "/settings.json");
            CHECK(f.open(QIODevice::WriteOnly));
            f.write(QJsonDocument(saved).toJson());
            f.close();
            const QString before = SettingsSets::active("toolbars");
            QString err;
            CHECK(SettingsSets::switchTo("toolbars", "Old", &err));
            const QJsonObject live = ToolbarBuilder::loadConfig();
            CHECK(live["toolbars"] == ToolbarBuilder::defaultConfig()["toolbars"]);
            CHECK(live["configVersion"].toInt() == 51);
            CHECK(SettingsSets::switchTo("toolbars", before, &err));
            CHECK(SettingsSets::remove("toolbars", "Old", &err));
            CHECK(commandsOf(ToolbarBuilder::loadConfig(), "View").contains("view.details"));
        }
    }


    // ------------------------------------------------------------ network drives apart from local drives
    {
        CHECK(classifyVolume("nfs4", "/mnt/nas", "nas:/export") == VolumeInfo::Network);
        CHECK(classifyVolume("cifs", "/mnt/share", "//server/share") == VolumeInfo::Network);
        CHECK(classifyVolume("fuse.sshfs", "/home/u/remote", "u@host:") == VolumeInfo::Network);
        CHECK(classifyVolume("ext4", "/media/u/STICK", "/dev/dirmaestro-test-none") == VolumeInfo::Removable);
        CHECK(classifyVolume("vfat", "/run/media/u/SD", "/dev/dirmaestro-test-none") == VolumeInfo::Removable);
        CHECK(classifyVolume("ext4", "/data", "/dev/dirmaestro-test-none") == VolumeInfo::Local);

        // the shipped config: a "Network Drives" bar of its own, after the drives bar
        QStringList ids;
        for (const QJsonValue& b : ToolbarBuilder::defaultConfig()["toolbars"].toArray()) ids << b.toObject()["id"].toString();
        CHECK(ids.indexOf("netdrives") == ids.indexOf("drives") + 1);

        const QString C1 = R + "/vol/c", N1 = R + "/vol/n", U1 = R + "/vol/u";
        for (const QString& d : {C1, N1, U1}) QDir().mkpath(d);
        MountWatcher::instance().setVolumesForTest({{C1, "C:", VolumeInfo::Local, {}}, {U1, "STICK", VolumeInfo::Removable, {}}});
        Window* l = Window::openNew(R);
        auto bar = [l](const QString& id) { return l->findChild<QToolBar*>(id); };
        auto driveButtons = [](QToolBar* tb) {
            QStringList out;
            for (QAction* a : tb->actions()) if (a->property("isDrive").toBool()) out << a->text();
            return out;
        };
        CHECK(bar("drives") && bar("netdrives"));
        CHECK(driveButtons(bar("drives")) == (QStringList{"C:", "STICK"}));
        CHECK(driveButtons(bar("netdrives")).isEmpty() && bar("netdrives")->isHidden());   // nothing to show
        // a network drive appears: in its own bar, with the share in the tooltip and the bar shown
        MountWatcher::instance().setVolumesForTest({{C1, "C:", VolumeInfo::Local, {}}, {U1, "STICK", VolumeInfo::Removable, {}},
                                                    {N1, "Z:", VolumeInfo::Network, "\\\\nas\\media"}});
        CHECK(driveButtons(bar("drives")) == (QStringList{"C:", "STICK"}));
        CHECK(driveButtons(bar("netdrives")) == QStringList{"Z:"});
        CHECK(!bar("netdrives")->isHidden());
        QAction* z = nullptr;
        for (QAction* a : bar("netdrives")->actions()) if (a->text() == "Z:") z = a;
        CHECK(z && z->toolTip().contains("\\\\nas\\media") && !z->icon().isNull());
        z->trigger();
        CHECK(waitFor([&] { return l->source()->path() == QDir::cleanPath(N1); }));   // a network drive: asked on a worker first
        // the drives item without removable drives
        {
            QJsonObject cfg = ToolbarBuilder::loadConfig();
            QJsonArray bars = cfg["toolbars"].toArray();
            for (int b = 0; b < bars.size(); ++b) {
                QJsonObject o = bars[b].toObject();
                if (o["id"] != "drives") continue;
                QJsonArray items = o["items"].toArray();
                for (int i = 0; i < items.size(); ++i)
                    if (items[i].toObject()["type"] == "drives") { QJsonObject it = items[i].toObject(); it["removable"] = false; items[i] = it; }
                o["items"] = items;
                bars[b] = o;
            }
            cfg["toolbars"] = bars;
            ToolbarBuilder::saveUserConfig(cfg);
            Window::reloadAllToolbars();
            CHECK(driveButtons(bar("drives")) == QStringList{"C:"});
            CHECK(driveButtons(bar("netdrives")) == QStringList{"Z:"});
            for (int b = 0; b < bars.size(); ++b) {   // back to the default
                QJsonObject o = bars[b].toObject();
                if (o["id"] != "drives") continue;
                QJsonArray items = o["items"].toArray();
                for (int i = 0; i < items.size(); ++i) { QJsonObject it = items[i].toObject(); it.remove("removable"); items[i] = it; }
                o["items"] = items;
                bars[b] = o;
            }
            cfg["toolbars"] = bars;
            ToolbarBuilder::saveUserConfig(cfg);
            Window::reloadAllToolbars();
        }
        // the network drive goes away again: the bar hides
        MountWatcher::instance().setVolumesForTest({{C1, "C:", VolumeInfo::Local, {}}});
        CHECK(driveButtons(bar("netdrives")).isEmpty() && bar("netdrives")->isHidden());
        l->close();
        MountWatcher::instance().setVolumesForTest({}, false);
    }

    // ------------------------------------------------------------ network folders: asked on a worker, never block
    {
        const QString N = R + "/netshare", L = R + "/netlocal";
        QDir().mkpath(N + "/sub");
        QDir().mkpath(L);
        MountWatcher::instance().setVolumesForTest({{N, "NAS", VolumeInfo::Network, "//nas/share"}});
        FilePane pane(L);
        CHECK(pane.path() == L);
        pane.goTo(N + "/sub");
        CHECK(pane.path() == L);   // not yet: the share is asked first
        CHECK(waitFor([&] { return pane.path() == N + "/sub"; }));
        auto* banner = pane.findChild<QLabel*>("remoteBanner");
        auto* bannerBox = pane.findChild<QFrame*>("bannerBox");   // the bar the text is in: hidden as a whole
        CHECK(banner && bannerBox && bannerBox->isHidden());
        // a folder that is not there on a share that answers: stays, says so
        pane.goTo(N + "/missing");
        CHECK(waitFor([&] { return !bannerBox->isHidden(); }) && banner->property("error").toBool()
              && banner->text().contains("not found") && pane.path() == N + "/sub");
        // a newer request wins over a late answer
        pane.goTo(N);
        pane.goTo(L);
        CHECK(pane.path() == L && bannerBox->isHidden());
        settle(300);
        CHECK(pane.path() == L);
        // a share that does not answer: the window stays where it is
        MountWatcher::instance().setVolumesForTest({{R + "/gone", "GONE", VolumeInfo::Network, "//gone/share"}});
        pane.goTo(R + "/gone/x");
        CHECK(waitFor([&] { return !bannerBox->isHidden(); }) && banner->text().contains("cannot be reached") && pane.path() == L);
        // the message can be copied: its own menu, and the right button there is not the pane's
        {
            pane.applyDisplay(DisplayConfig::defaults());   // the right button on free space: the folder's menu
            pane.resize(500, 300);
            pane.show();
            int commands = 0;
            QObject::connect(&pane, &FilePane::commandRequested, &pane, [&] { ++commands; });
            QTest::mouseClick(banner, Qt::RightButton, {}, QPoint(10, banner->height() / 2));
            CHECK(commands == 0);
            QTest::mouseClick(&pane, Qt::RightButton, {}, QPoint(10, bannerBox->geometry().bottom() + 40));
            CHECK(commands == 1);   // outside the banner it still is the pane's
            QStringList entries;
            ContextMenu::setTestHook([&](QMenu* m) {
                for (QAction* a : m->actions()) entries << a->objectName();
                for (QAction* a : m->actions()) if (a->objectName() == "bannerCopy") a->trigger();
            });
            QGuiApplication::clipboard()->clear();
            emit banner->customContextMenuRequested(QPoint(10, 5));
            ContextMenu::setTestHook({});
            CHECK(entries == QStringList{"bannerCopy"});
            CHECK(QGuiApplication::clipboard()->text() == banner->text());
            pane.hide();
        }
        MountWatcher::instance().setVolumesForTest({}, false);
    }

    // ------------------------------------------------------------ drop label "Move to <folder>"
    {
        const QString D = R + "/droplabel";
        touch(D + "/src/a.txt", 3);
        QDir().mkpath(D + "/dst/Photos");
        FilePane pane(D + "/dst");
        pane.resize(500, 300);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 1; }));
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(D + "/src/a.txt")});
        const QPoint empty(40, v->viewport()->height() - 10);
        QDragEnterEvent enter(dragPos(empty), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(v->viewport(), &enter);
        QDragMoveEvent move(dragPos(empty), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(v->viewport(), &move);
        // same drive: a move into the folder shown
        CHECK(DragImage::dropLabelText() == "Move to dst");
        // over the "Photos" folder: into it; with Ctrl: a copy
        const QModelIndex photos = v->model()->index(0, 0, v->rootIndex());
        const QPoint onPhotos = onName(v, photos);
        QDragMoveEvent move2(dragPos(onPhotos), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, Qt::ControlModifier);
        QApplication::sendEvent(v->viewport(), &move2);
        CHECK(DragImage::dropLabelText() == "Copy to Photos");
        QDragLeaveEvent leave;
        QApplication::sendEvent(v->viewport(), &leave);
        CHECK(DragImage::dropLabelText().isEmpty());
        // switched off in the preferences
        {
            PreferencesDialog dlg;
            dlg.showPage("dragdrop");
            auto* box = dlg.findChild<QCheckBox*>("dragLabel");
            CHECK(box && box->isChecked());
            box->setChecked(false);
            dlg.apply();
        }
        CHECK(!DisplayConfig::load().dragLabel && !DragImage::dropLabelEnabled());
        QDragEnterEvent enter3(dragPos(empty), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(v->viewport(), &enter3);
        QDragMoveEvent move3(dragPos(empty), Qt::CopyAction | Qt::MoveAction, &mime, Qt::LeftButton, {});
        QApplication::sendEvent(v->viewport(), &move3);
        CHECK(move3.isAccepted());
        CHECK(DragImage::dropLabelText().isEmpty());
        QApplication::sendEvent(v->viewport(), &leave);
        DisplayConfig dc = DisplayConfig::load();
        dc.dragLabel = true;
        DisplayConfig::save(dc);
        dc.applyGlobal();
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
    }


    // ------------------------------------------------------------ no stray selection after a drag
    {
        const QString D = R + "/dragsel";
        for (const char* n : {"a.txt", "b.txt", "c.txt", "d.txt", "e.txt"}) touch(D + "/" + n, 2);
        FilePane pane(D);
        pane.resize(500, 300);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 5; }));
        settle();
        const QModelIndex first = v->model()->index(0, 0, v->rootIndex());
        const QModelIndex last = v->model()->index(4, 0, v->rootIndex());
        // a drag of nothing still ends like a real one: the list gets no button release afterwards
        v->selectionModel()->clearSelection();
        DragImage::startDrag(v, Qt::CopyAction | Qt::MoveAction, Qt::MoveAction);
        // the platform's next moves still report the button as held: no rubber band from the drag's start
        for (int y : {onName(v, first).y(), onName(v, last).y()}) {
            QMouseEvent mv(QEvent::MouseMove, QPointF(onName(v, first).x(), y), QPointF(v->viewport()->mapToGlobal(QPoint(onName(v, first).x(), y))),
                           Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(v->viewport(), &mv);
        }
        CHECK(v->selectionModel()->selectedRows().isEmpty());
        // a real click afterwards works as always
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, onName(v, last));
        CHECK(pane.selectedPaths() == QStringList{QDir::cleanPath(D + "/e.txt")});
    }


    // ------------------------------------------------------------ recursive view of a big tree stays responsive
    {
        // 20 x 20 x 5 = 2000 folders, each with a file
        const QString B = R + "/bigtree";
        for (int a = 0; a < 20; ++a)
            for (int b = 0; b < 20; ++b)
                for (int c = 0; c < 5; ++c) {
                    const QString d = QStringLiteral("%1/a%2/b%3/c%4").arg(B).arg(a).arg(b).arg(c);
                    QDir().mkpath(d);
                    QFile f(d + "/f.txt");
                    CHECK(f.open(QIODevice::WriteOnly));
                }
        FilePane pane(B);
        pane.resize(600, 400);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 20; }));
        DisplayConfig c = DisplayConfig::defaults();
        c.recursiveDepth = 3;
        pane.applyDisplay(c);
        // a timer that should tick every 5 ms: the longest gap says how long the window was stuck
        QElapsedTimer clock;
        qint64 last = 0, worst = 0;
        QTimer tick;
        tick.setInterval(5);
        QObject::connect(&tick, &QTimer::timeout, [&] { const qint64 n = clock.elapsed(); worst = qMax(worst, n - last); last = n; });
        clock.start();
        tick.start();
        pane.setRecursive(true);
        CHECK(pane.isExpandingRecursive() || pane.recursiveFolderCount() > 0);
        const bool finished = waitFor([&] { return !pane.isExpandingRecursive() && pane.recursiveFolderCount() >= 20 + 400 + 2000; }, 60000);
        tick.stop();
        CHECK(finished);
        std::printf("  recursive view of 2420 folders: %lld ms, longest stall %lld ms\n", (long long)clock.elapsed(), (long long)worst);
        CHECK(worst < 400);
        // the deepest folders are open, with their files
        QStringList found;
        pane.view()->model();
        CHECK(waitFor([&] {
            const QModelIndex a0 = rowByName(v, v->rootIndex(), "a0");
            const QModelIndex b0 = a0.isValid() ? rowByName(v, a0, "b0") : QModelIndex();
            const QModelIndex c0 = b0.isValid() ? rowByName(v, b0, "c0") : QModelIndex();
            return c0.isValid() && v->isExpanded(c0) && rowByName(v, c0, "f.txt").isValid();
        }, 10000));
        // switching off stops at once
        pane.setRecursive(false);
        pane.setRecursive(true);
        CHECK(pane.isExpandingRecursive());
        pane.setRecursive(false);
        CHECK(!pane.isExpandingRecursive());
    }


    // ------------------------------------------------------------ administrator mode for a chosen time
    {
        CHECK(AdminMode::parseDurations("5, 15,x,60,15, 0, 2000,  90") == (QList<int>{5, 15, 60, 90}));
        CHECK(AdminMode::parseDurations("").isEmpty());
        CHECK(AdminMode::durationText(5) == "5 minutes" && AdminMode::durationText(60) == "1 hour" && AdminMode::durationText(90) == "1 h 30 min");
        CHECK(DisplayConfig::defaults().adminDurations == (QList<int>{5, 15, 30, 60}));
        // Preferences > General > Administrator Mode
        {
            PreferencesDialog dlg;
            dlg.showPage("admin");
            auto* edit = dlg.findChild<QLineEdit*>("adminDurations");
            CHECK(edit && edit->text() == "5, 15, 30, 60");
            edit->setText("10,2, 45");
            CHECK(dlg.findChild<QLabel*>("adminPreview")->text().contains("2 minutes"));
            dlg.apply();
        }
        DisplayConfig dc = DisplayConfig::load();
        CHECK(dc.adminDurations == (QList<int>{2, 10, 45}));
        CHECK(DisplayConfig::fromJson(dc.toJson()) == dc);
        // the command offers them (Tools menu by default)
        QStringList tools;
        for (const QJsonValue& m : ToolbarBuilder::defaultConfig()["toolbars"].toArray()[0].toObject()["items"].toArray())
            if (m.toObject()["label"] == "Tools")
                for (const QJsonValue& e : m.toObject()["items"].toArray()) tools << e.toObject()["command"].toString();
        CHECK(tools.contains("app.adminMode"));
        Window* l = Window::openNew(R);
        QStringList entries;
        InternalCommands::setMenuHook([&](QMenu* m) { for (QAction* a : m->actions()) if (!a->isSeparator()) entries << a->text(); m->deleteLater(); });
        l->runCommand("app.adminMode", {});
        if (Platform::isElevated()) {
            // already administrator (GitHub's Windows machines run so): a message instead of the menu
            bool said = false;
            for (QStatusBar* sb : l->findChildren<QStatusBar*>())
                said = said || sb->currentMessage().contains("already runs as administrator");
            CHECK(entries.isEmpty() && said);
        } else {
            CHECK(entries.size() >= 4 && entries.at(0) == "Administrator Mode for 2 minutes" && entries.contains("Change Durations..."));
        }
        // the administrator copy: a red note with the time left, in the title too, and it ends by itself
        auto* label = l->findChild<QLabel*>("adminLabel");
        CHECK(label && label->isHidden());
        AdminMode::setQuitOnEnd(false);
        QSignalSpy ended(&AdminMode::notifier(), &AdminMode::Notifier::ended);
        AdminMode::begin(1500);
        CHECK(AdminMode::active() && !label->isHidden() && label->text().startsWith("Administrator: 0:0"));
        CHECK(l->windowTitle().startsWith("[Administrator 0:0"));
        entries.clear();
        l->runCommand("app.adminMode", {});
        CHECK(entries.size() == 2 && entries.at(1) == "End Administrator Mode");
        CHECK(waitFor([&] { return ended.count() == 1; }, 5000));
        CHECK(!AdminMode::active() && label->isHidden() && !l->windowTitle().startsWith("[Administrator"));
        // "End" at once
        AdminMode::begin(60000);
        CHECK(!l->findChild<QToolButton*>("adminEnd")->isHidden());
        l->findChild<QToolButton*>("adminEnd")->click();
        CHECK(!AdminMode::active() && ended.count() == 2);
        InternalCommands::setMenuHook(nullptr);
        dc.adminDurations = DisplayConfig::defaults().adminDurations;
        DisplayConfig::save(dc);
        l->close();
    }


    // ------------------------------------------------------------ the default toolbar files
    {
        auto menuLabels = [](const QJsonObject& cfg) {
            QStringList l;
            for (const QJsonValue& m : cfg["toolbars"].toArray()[0].toObject()["items"].toArray())
                if (m.toObject()["type"] == "menu") l << m.toObject()["label"].toString();
            return l;
        };
        auto barItems = [](const QJsonObject& cfg, const QString& id) {
            QStringList l;
            for (const QJsonValue& b : cfg["toolbars"].toArray())
                if (b.toObject()["id"] == id)
                    for (const QJsonValue& e : b.toObject()["items"].toArray()) l << e.toObject()["command"].toString();
            return l;
        };
        // the shipped config
        const QJsonObject def = ToolbarBuilder::defaultConfig();
        CHECK(menuLabels(def).mid(0, 3) == (QStringList{"File", "Edit", "Network"}));
        CHECK(!barItems(def, "buttons").contains("tab.new") && !barItems(def, "buttons").contains("file.copy"));
        CHECK(barItems(def, "fileops") == (QStringList{"file.newFolder", "file.copy", "file.move", "file.delete"}));
        // a window gets the bar, titled "File Operations"
        Window* l = Window::openNew(R);
        QToolBar* fo = l->findChild<QToolBar*>("fileops");
        CHECK(fo && fo->windowTitle() == "File Operations" && fo->actions().size() == 4);
        l->close();

        // no toolbar file can be read: the default ones are written again and used
        const QString dir = ToolbarBuilder::settingsDir();
        ToolbarBuilder::ensureUserConfig();
        for (const QString& f : QDir(dir).entryList({"toolbar_*.json"}, QDir::Files)) QFile::remove(dir + '/' + f);
        const QJsonObject healed = ToolbarBuilder::loadConfig();
        CHECK(healed["toolbars"].toArray().size() == def["toolbars"].toArray().size());
        CHECK(QFile::exists(dir + "/toolbar_menus.json") && QFile::exists(dir + "/toolbar_fileops.json"));
        // nothing at all: the default files are created on the first load
        QDir(dir).removeRecursively();
        CHECK(ToolbarBuilder::loadConfig()["toolbars"] == def["toolbars"]);
        CHECK(QFile::exists(dir + "/setup.json") && QFile::exists(dir + "/toolbar_buttons.json"));
        // Window > Folder Tree (Alt+T)
        auto keyOf = [](const QJsonObject& cfg, const QString& cmd) { return ToolbarBuilder::commandShortcut(cfg, cmd); };
        CHECK(keyOf(def, "view.folderTree") == "Alt+T");
        // Space = Get Folder Size; Move to Destination has an icon; the Type column is off by default
        CHECK(keyOf(def, "file.getFolderSize") == "Space");
        CHECK(CommandRegistry::instance().find("file.move")->iconName == "builtin:move" && !Icons::get("builtin:move").isNull());
        {
            QStringList ids;
            for (const auto& c : DisplayConfig::defaults().columns) ids << c.id;
            CHECK(!ids.contains("type") && ids.contains("attr"));
            CHECK(DisplayConfig::defaults().windowTitle == QStringLiteral("{dir} \u2013 Directory Maestro"));
        }
        {   // older than 35 (before the windows were renamed from "listers"): the default toolbars, no step-by-step upgrade
            QJsonObject v34 = QJsonDocument::fromJson(R"({"configVersion":34,
                "toolbars":[{"id":"menus","items":[{"label":"File","items":[{"command":"lister.new","shortcut":"Ctrl+N"}]}]}],
                "display":{"windowTitle":"{dir} - mine"}})").object();
            CHECK(ToolbarBuilder::migrateConfig(v34) && v34.value("configVersion").toInt() == 51);
            const QString bars = QString::fromUtf8(QJsonDocument(v34.value("toolbars").toArray()).toJson(QJsonDocument::Compact));
            CHECK(!bars.contains("lister") && bars.contains(R"("command":"window.new")"));
            CHECK(v34.value("display").toObject().value("windowTitle") == "{dir} - mine");   // display settings stay
        }
        {   // 47: Back, Forward, Up, Home, Refresh move from the button bar (as shipped) to a bar of their own
            const char* v46 = R"({"configVersion":46,"toolbars":[{"id":"menus","items":[]},
                {"id":"buttons","visible":false,"items":[{"command":"nav.back","shortcut":"Alt+Left"},{"command":"nav.forward"},
                 {"command":"nav.up","shortcut":"Ctrl+Up"},{"command":"nav.home"},{"command":"nav.refresh"},{"type":"separator"},
                 {"command":"view.preview"}]},{"id":"path","area":"path","items":[]}]})";
            QJsonObject cfg = QJsonDocument::fromJson(v46).object();
            CHECK(ToolbarBuilder::migrateConfig(cfg) && cfg.value("configVersion").toInt() == 51);
            const QJsonArray bars = cfg.value("toolbars").toArray();
            CHECK(bars.size() == 4);
            const QJsonArray rest = bars.at(1).toObject().value("items").toArray();
            CHECK(rest.size() == 1 && rest.at(0).toObject().value("command") == "view.preview");
            const QJsonObject nav = bars.at(3).toObject();
            CHECK(nav.value("id") == "navigation" && nav.value("area") == "left" && !nav.contains("break") && !nav.value("visible").toBool());   // where shipped
            QStringList order;
            for (const QJsonValue& it : nav.value("items").toArray()) order << it.toObject().value("command").toString();
            CHECK(order == (QStringList{"nav.home", "nav.back", "nav.forward", "nav.up", "nav.refresh"}));
            CHECK(nav.value("items").toArray().at(3).toObject().value("shortcut") == "Ctrl+Up");   // the user's key stays
            CHECK(!ToolbarBuilder::migrateConfig(cfg));   // once only
            // a button bar the user arranged otherwise stays as it is
            QJsonObject own = QJsonDocument::fromJson(QByteArray(v46).replace(R"({"command":"nav.back","shortcut":"Alt+Left"},)", "")).object();
            CHECK(ToolbarBuilder::migrateConfig(own) && own.value("toolbars").toArray().size() == 3
                  && own.value("toolbars").toArray().at(1).toObject().value("items").toArray().size() == 6);
            // shipped: the bar of its own, on the left below the drive bars (no new row), the button bar without them
            QStringList shipped;
            for (const QJsonValue& b : ToolbarBuilder::defaultConfig().value("toolbars").toArray()) {
                const QJsonObject o = b.toObject();
                if (o.value("id") == "navigation") shipped << o.value("file").toString() << o.value("area").toString() << (o.value("break").toBool() ? "break" : "");
                if (o.value("id") == "buttons")
                    for (const QJsonValue& it : o.value("items").toArray()) if (it.toObject().value("command") == "nav.back") shipped << "back on buttons";
            }
            CHECK(shipped == (QStringList{"toolbar_navigation.json", "left", ""}));
            QStringList left;   // the left bars in their order: drives, network drives, navigation
            for (const QJsonValue& b : ToolbarBuilder::defaultConfig().value("toolbars").toArray())
                if (b.toObject().value("area") == "left") left << b.toObject().value("id").toString();
            CHECK(left.size() == 3 && left.last() == "navigation");
        }
        {   // 46: the bar beside the path fields, as shipped; not twice, and not over a path bar of the user's own
            QJsonObject v45 = QJsonDocument::fromJson(R"({"configVersion":45,"toolbars":[{"id":"menus","items":[]}]})").object();
            CHECK(ToolbarBuilder::migrateConfig(v45) && v45.value("configVersion").toInt() == 51);
            const QJsonArray bars45 = v45.value("toolbars").toArray();
            CHECK(bars45.size() == 2 && bars45.at(1).toObject().value("area") == "path" && bars45.at(1).toObject().value("id") == "path");
            CHECK(bars45.at(1).toObject().value("items").toArray().at(0).toObject().value("command") == "layout.folderToOther");
            v45["configVersion"] = 45;
            CHECK(ToolbarBuilder::migrateConfig(v45) && v45.value("toolbars").toArray().size() == 2);
            QJsonObject own = QJsonDocument::fromJson(R"({"configVersion":45,"toolbars":[{"id":"mine","area":"path","items":[]}]})").object();
            CHECK(ToolbarBuilder::migrateConfig(own) && own.value("toolbars").toArray().size() == 1);
            // the shipped configuration has it, saved in a file of its own
            bool shippedPath = false;
            for (const QJsonValue& b : ToolbarBuilder::defaultConfig().value("toolbars").toArray())
                shippedPath = shippedPath || (b.toObject().value("area") == "path" && b.toObject().value("file") == "toolbar_path.json");
            CHECK(shippedPath);
        }
        {   // 48: Settings > Stop Scripts after Reload Scripts; once
            QJsonObject v47 = QJsonDocument::fromJson(R"({"configVersion":47,"toolbars":[{"id":"menus","items":[{"type":"menu","label":"Settings","items":[
                {"command":"settings.openScripts"},{"command":"settings.reloadScripts"},{"type":"separator"},{"command":"window.loadLayout"}]}]}]})").object();
            auto settingsMenu = [](const QJsonObject& c) {
                QStringList ids;
                for (const QJsonValue& v : c.value("toolbars").toArray().at(0).toObject().value("items").toArray().at(0).toObject().value("items").toArray())
                    ids << (v.toObject().contains("command") ? v.toObject().value("command").toString() : QString("-"));
                return ids;
            };
            const QStringList want{"settings.restoreBackup",   // 51: first in a menu without Reset Configuration
                                   "settings.openScripts", "settings.reloadScripts", "script.stop", "-", "window.loadLayout"};
            CHECK(ToolbarBuilder::migrateConfig(v47) && v47.value("configVersion").toInt() == 51);
            CHECK(settingsMenu(v47) == want);
            v47["configVersion"] = 47;
            CHECK(ToolbarBuilder::migrateConfig(v47) && settingsMenu(v47) == want);
            // the shipped menus have it too
            bool shipped = false;
            for (const QJsonValue& b : ToolbarBuilder::defaultConfig().value("toolbars").toArray())
                for (const QJsonValue& m : b.toObject().value("items").toArray())
                    if (m.toObject().value("label") == "Settings")
                        for (const QJsonValue& e : m.toObject().value("items").toArray())
                            shipped = shipped || e.toObject().value("command") == "script.stop";
            CHECK(shipped);
        }
        {   // 49: Disconnect at the end of the saved menus for files, empty space and tabs; once; not into one that has it
            QJsonObject v48 = QJsonDocument::fromJson(R"({"configVersion":48,"toolbars":[{"id":"menus","items":[]}],
                "contextMenus":{"files":{"items":[{"command":"item.open"}]},
                                "background":{"items":[{"command":"nav.refresh"},{"type":"separator"}]},
                                "tab":{"items":[{"command":"tab.close"},{"command":"nav.disconnect","label":"Mine"}]}}})").object();
            auto menu = [](const QJsonObject& c, const char* id) {
                QStringList ids;
                for (const QJsonValue& v : c.value("contextMenus").toObject().value(id).toObject().value("items").toArray())
                    ids << (v.toObject().contains("command") ? v.toObject().value("command").toString() : QString("-"));
                return ids;
            };
            CHECK(ToolbarBuilder::migrateConfig(v48) && v48.value("configVersion").toInt() == 51);
            CHECK(menu(v48, "files") == QStringList({"item.open", "-", "nav.disconnect"}));
            CHECK(menu(v48, "background") == QStringList({"nav.refresh", "-", "nav.disconnect"}));
            CHECK(menu(v48, "tab") == QStringList({"tab.close", "nav.disconnect"}));
            const QJsonObject added = v48.value("contextMenus").toObject().value("files").toObject().value("items").toArray().last().toObject();
            CHECK(added.value("when").toArray() == QJsonArray({"connected"}) && added.value("args").toObject().value("path") == "{target}");
            v48["configVersion"] = 48;
            CHECK(ToolbarBuilder::migrateConfig(v48) && menu(v48, "files") == QStringList({"item.open", "-", "nav.disconnect"}));
            // 50: Tools > Compare Folders, after Find Files (once)
            QJsonObject v49 = QJsonDocument::fromJson(R"({"configVersion":49,"toolbars":[{"id":"menus","items":[
                {"type":"menu","label":"Tools","items":[{"command":"file.batchRename"},{"command":"file.find"},{"command":"view.jobs"}]}]}]})").object();
            auto tools = [](const QJsonObject& c) {
                QStringList ids;
                for (const QJsonValue& v : c.value("toolbars").toArray().first().toObject().value("items").toArray().first().toObject().value("items").toArray())
                    ids << v.toObject().value("command").toString();
                return ids;
            };
            CHECK(ToolbarBuilder::migrateConfig(v49) && tools(v49) == QStringList({"file.batchRename", "file.find", "file.compareFolders", "view.jobs"}));
            v49["configVersion"] = 49;
            CHECK(ToolbarBuilder::migrateConfig(v49) && tools(v49).count("file.compareFolders") == 1);
            // 51: Settings > Restore Configuration, after Reset Configuration (once)
            QJsonObject v50 = QJsonDocument::fromJson(R"({"configVersion":50,"toolbars":[{"id":"menus","items":[
                {"type":"menu","label":"Settings","items":[{"command":"settings.sets"},{"command":"settings.resetAll"}]}]}]})").object();
            CHECK(ToolbarBuilder::migrateConfig(v50) && tools(v50) == QStringList({"settings.sets", "settings.resetAll", "settings.restoreBackup"}));
            v50["configVersion"] = 50;
            CHECK(ToolbarBuilder::migrateConfig(v50) && tools(v50).count("settings.restoreBackup") == 1);
            // the "connected" condition: not for a local folder, nor for a server without an open connection
            QStringList entries;
            ContextMenu::setTestHook([&](QMenu* m) { for (QAction* a : m->actions()) entries << a->objectName(); });
            for (const QString& p : {R, QString("sftp://nobody@disconnect.invalid/x")}) {
                entries.clear();
                QMenu* m = ContextMenu::buildMenu(Window::all().value(0), "background", {p}, nullptr);
                ContextMenu::exec(m);
                CHECK(!entries.isEmpty() && !entries.contains("disconnect"));
            }
            ContextMenu::setTestHook({});
        }
        {   // 44: Window > Same Folder in the Other Pane, Swap Panes, Synchronized Navigation after Dual Pane; once
            QJsonObject v43 = QJsonDocument::fromJson(R"({"configVersion":43,"toolbars":[{"id":"menus","items":[{"type":"menu","label":"Window","items":[
                {"command":"layout.single"},{"command":"layout.dual"},{"command":"view.preview"}]}]}]})").object();
            CHECK(ToolbarBuilder::migrateConfig(v43) && v43.value("configVersion").toInt() == 51);
            auto windowMenu = [](const QJsonObject& c) {
                QStringList ids;
                for (const QJsonValue& v : c.value("toolbars").toArray().at(0).toObject().value("items").toArray().at(0).toObject().value("items").toArray())
                    ids << v.toObject().value("command").toString();
                return ids;
            };
            const QStringList want{"layout.single", "layout.dual", "layout.folderToOther", "layout.swapPanes", "layout.syncNavigation", "view.preview"};
            CHECK(windowMenu(v43) == want);
            v43["configVersion"] = 43;
            CHECK(ToolbarBuilder::migrateConfig(v43) && windowMenu(v43) == want);
            // 45: the button bar gets Synchronized Navigation after Toggle Dual Pane, once (also for a
            // configuration already at 44); a bar without that button is left alone
            QJsonObject bars = QJsonDocument::fromJson(R"({"configVersion":44,"toolbars":[
                {"id":"buttons","items":[{"command":"nav.back"},{"command":"layout.toggleDual"},{"command":"view.preview"}]},
                {"id":"other","items":[{"command":"nav.back"}]}]})").object();
            CHECK(ToolbarBuilder::migrateConfig(bars) && bars.value("configVersion").toInt() == 51);
            bars["configVersion"] = 44;
            CHECK(ToolbarBuilder::migrateConfig(bars));
            const QJsonArray b0 = bars.value("toolbars").toArray().at(0).toObject().value("items").toArray();
            CHECK(b0.size() == 4 && b0.at(2).toObject().value("command") == "layout.syncNavigation");
            CHECK(bars.value("toolbars").toArray().at(1).toObject().value("items").toArray().size() == 1);
        }
        {   // 43: Edit > Paste Clipboard as File after Paste Files, locked, Ctrl+Shift+V when that key is free; not twice
            const QByteArray v42json = R"({"configVersion":42,"toolbars":[{"id":"menus","items":[{"type":"menu","label":"Edit","items":[
                {"command":"edit.copyFiles"},{"command":"edit.paste","shortcut":"Ctrl+V"},{"command":"edit.undo"}]}]}]})";
            QJsonObject v42 = QJsonDocument::fromJson(v42json).object();
            CHECK(ToolbarBuilder::migrateConfig(v42) && v42.value("configVersion").toInt() == 51);
            const QJsonArray edit = v42.value("toolbars").toArray().at(0).toObject().value("items").toArray().at(0).toObject().value("items").toArray();
            CHECK(edit.size() == 4 && edit.at(2).toObject().value("command") == "edit.pasteAsFile"
                  && edit.at(2).toObject().value("locked").toBool() && edit.at(2).toObject().value("shortcut") == "Ctrl+Shift+V");
            CHECK(!ToolbarBuilder::mayDelete(edit.at(2).toObject()) || DisplayConfig::expert());   // the lock: Expert mode only
            QJsonObject again = v42;   // run once more: no second entry
            again["configVersion"] = 42;
            CHECK(ToolbarBuilder::migrateConfig(again));
            CHECK(again.value("toolbars").toArray().at(0).toObject().value("items").toArray().at(0).toObject().value("items").toArray().size() == 4);
            // Ctrl+Shift+V taken by an action of the user's own: the entry comes without a key
            QJsonObject taken = QJsonDocument::fromJson(QByteArray(v42json).replace(R"({"command":"edit.undo"})",
                                                         R"({"command":"edit.undo","shortcut":"Ctrl+Shift+V"})")).object();
            CHECK(ToolbarBuilder::migrateConfig(taken));
            const QJsonArray edit2 = taken.value("toolbars").toArray().at(0).toObject().value("items").toArray().at(0).toObject().value("items").toArray();
            CHECK(edit2.at(2).toObject().value("command") == "edit.pasteAsFile" && !edit2.at(2).toObject().contains("shortcut"));
            // the shipped Edit menu has it too, locked
            bool shipped = false;
            for (const QJsonValue& bar : ToolbarBuilder::defaultConfig().value("toolbars").toArray())
                for (const QJsonValue& m : bar.toObject().value("items").toArray())
                    for (const QJsonValue& it : m.toObject().value("items").toArray())
                        if (it.toObject().value("command") == "edit.pasteAsFile") shipped = it.toObject().value("locked").toBool();
            CHECK(shipped);
        }
        {   // 42: the built-in icon theme "Maestro" for a saved configuration without a theme; one of its own stays
            QJsonObject none = QJsonDocument::fromJson(R"({"configVersion":41,"toolbars":[],"display":{"icons":{"theme":""}}})").object();
            CHECK(ToolbarBuilder::migrateConfig(none) && none.value("configVersion").toInt() == 51);
            CHECK(none.value("display").toObject().value("icons").toObject().value("theme") == "Maestro");
            QJsonObject own = QJsonDocument::fromJson(R"({"configVersion":41,"toolbars":[],"display":{"icons":{"theme":"Mine"}}})").object();
            CHECK(ToolbarBuilder::migrateConfig(own) && own.value("display").toObject().value("icons").toObject().value("theme") == "Mine");
            QJsonObject unsaved = QJsonDocument::fromJson(R"({"configVersion":41,"toolbars":[]})").object();
            CHECK(ToolbarBuilder::migrateConfig(unsaved) && !unsaved.contains("display"));   // the defaults have it
            CHECK(DisplayConfig::defaults().iconTheme == "Maestro" && Icons::themes().contains("Maestro"));
            CHECK(DisplayConfig::fromJson(QJsonObject{{"icons", QJsonObject{{"theme", ""}}}}).iconTheme.isEmpty());   // "none" stays
            // the theme's pictures and the toolbars' grip; without the theme, the system's icons again
            const QString was = Icons::theme();
            Icons::setTheme("Maestro");
            CHECK(Icons::isBuiltIn(Icons::themeFolder("Maestro")) && !Icons::themed("go-previous").isNull()
                  && !Icons::themed("builtin:toolbar-grip").isNull() && !Icons::themed("view-preview").isNull());
            QStringList missing;   // every icon a command uses
            for (const QString& name : Icons::usedNames())
                if (Icons::themed(name).isNull()) missing << name;
            if (!missing.isEmpty()) fprintf(stderr, "no picture in the theme for: %s\n", qPrintable(missing.join(", ")));
            CHECK(missing.isEmpty());
            Icons::setTheme("");
            CHECK(Icons::themed("go-previous").isNull());
            Icons::setTheme(was);
        }
        {   // 41: Open Location in a saved files menu, after the Open entries, locked; not twice
            QJsonObject v39 = QJsonDocument::fromJson(R"({"configVersion":39,"toolbars":[],"contextMenus":{
                "files":{"items":[{"command":"item.open"},{"command":"item.openInDest"},{"command":"file.copy"}]},
                "windowsFiles":{"position":"top","items":[{"id":"openLocation","command":"nav.goto"}]}}})").object();
            CHECK(ToolbarBuilder::migrateConfig(v39) && v39.value("configVersion").toInt() == 51);
            const QJsonObject menus = v39.value("contextMenus").toObject();
            const QJsonArray files = menus.value("files").toObject().value("items").toArray();
            CHECK(files.size() == 6 && files.at(2).toObject().value("id") == "openLocation"   // + separator, Disconnect (49)
                  && files.at(2).toObject().value("args").toObject().value("path") == "{targetDir}"
                  && files.at(2).toObject().value("locked").toBool());
            const QJsonArray win = menus.value("windowsFiles").toObject().value("items").toArray();
            CHECK(win.size() == 1 && win.at(0).toObject().value("locked").toBool());   // the one there, locked now
            CHECK(!menus.contains("background"));   // not saved: stays the default
        }
        {   // 40 (Open Location without the lock, the Explorer one deleted): locked, and back
            QJsonObject v40 = QJsonDocument::fromJson(R"({"configVersion":40,"toolbars":[],"contextMenus":{
                "files":{"items":[{"command":"item.open"},{"id":"openLocation","command":"nav.goto","label":"Mine"}]},
                "windowsFiles":{"position":"top","items":[]}}})").object();
            CHECK(ToolbarBuilder::migrateConfig(v40) && v40.value("configVersion").toInt() == 51);
            const QJsonObject menus = v40.value("contextMenus").toObject();
            const QJsonArray files = menus.value("files").toObject().value("items").toArray();
            CHECK(files.size() == 4 && files.at(1).toObject().value("locked").toBool() && files.at(1).toObject().value("label") == "Mine");   // + separator, Disconnect (49)
            const QJsonArray win = menus.value("windowsFiles").toObject().value("items").toArray();
            CHECK(win.size() == 1 && win.at(0).toObject().value("id") == "openLocation" && win.at(0).toObject().value("locked").toBool());
        }
        {   // 38: Ctrl+N = new folder (F7 stays, as a key of its own), Ctrl+Shift+N = new window
            const QByteArray v37json = R"({"configVersion":37,"toolbars":[{"id":"menus","items":[{"type":"menu","label":"File","items":[
                {"command":"window.new","shortcut":"Ctrl+N"},{"command":"file.newFolder","shortcut":"F7"}]}]}],"hotkeys":[]})";
            QJsonObject v37 = QJsonDocument::fromJson(v37json).object();
            CHECK(ToolbarBuilder::migrateConfig(v37) && v37.value("configVersion").toInt() == 51);
            CHECK(ToolbarBuilder::commandShortcut(v37, "window.new") == "Ctrl+Shift+N");
            CHECK(ToolbarBuilder::commandShortcut(v37, "file.newFolder") == "Ctrl+N");
            const QJsonArray hk = v37.value("hotkeys").toArray();
            CHECK(hk.size() == 1 && hk.at(0).toObject().value("shortcut") == "F7" && hk.at(0).toObject().value("command") == "file.newFolder");
            // the shipped configuration has the same keys
            const QJsonObject def = ToolbarBuilder::defaultConfig();
            CHECK(ToolbarBuilder::commandShortcut(def, "window.new") == "Ctrl+Shift+N" && ToolbarBuilder::commandShortcut(def, "file.newFolder") == "Ctrl+N");
            CHECK(def.value("hotkeys").toArray().first() == hk.first());   // F7 first (more keys may follow)
            // keys the user chose stay: New Window on another key, or Ctrl+Shift+N taken
            QJsonObject own = QJsonDocument::fromJson(QByteArray(v37json).replace(R"("window.new","shortcut":"Ctrl+N")", R"("window.new","shortcut":"Ctrl+Alt+W")")).object();
            const QJsonArray ownBars = own.value("toolbars").toArray();
            CHECK(ToolbarBuilder::migrateConfig(own) && own.value("hotkeys").toArray().isEmpty());
            {   // the user's bars as they were; a later step adds the bar beside the path (46) at the end
                const QJsonArray after = own.value("toolbars").toArray();
                CHECK(after.size() == ownBars.size() + 1 && after.last().toObject().value("area") == "path");
                for (int i = 0; i < ownBars.size(); ++i) CHECK(after.at(i) == ownBars.at(i));
            }
            QJsonObject taken = QJsonDocument::fromJson(QByteArray(v37json).replace(R"("hotkeys":[])", R"("hotkeys":[{"command":"tab.new","shortcut":"Ctrl+Shift+N"}])")).object();
            CHECK(ToolbarBuilder::migrateConfig(taken) && ToolbarBuilder::commandShortcut(taken, "window.new") == "Ctrl+N"
                  && ToolbarBuilder::commandShortcut(taken, "file.newFolder") == "F7");
        }
        {   // 39: right-click on the empty space opens the folder's menu; "nothing" was the old default, a choice stays
            const char* v38 = R"({"configVersion":38,"toolbars":[],"display":{"mouse":{"empty":{"right":{"command":""},"double":{"command":"nav.up"}}}}})";
            QJsonObject old = QJsonDocument::fromJson(v38).object();
            CHECK(ToolbarBuilder::migrateConfig(old));
            const QJsonObject empty = old["display"].toObject()["mouse"].toObject()["empty"].toObject();
            CHECK(empty["right"].toObject()["command"] == "folder.contextMenu" && empty["double"].toObject()["command"] == "nav.up");
            QJsonObject chosen = QJsonDocument::fromJson(QByteArray(v38).replace(R"("right":{"command":""})", R"("right":{"command":"nav.up"})")).object();
            CHECK(ToolbarBuilder::migrateConfig(chosen)
                  && chosen["display"].toObject()["mouse"].toObject()["empty"].toObject()["right"].toObject()["command"] == "nav.up");
            CHECK(DisplayConfig::defaults().mouseAction("empty", "right").command == "folder.contextMenu");
        }
        {   // 36: a Help menu with About at the end of the menu bar; F1 = Help where free; not twice
            QJsonObject v35 = QJsonDocument::fromJson(R"({"configVersion":35,"toolbars":[{"id":"menus","items":[
                {"type":"menu","label":"File","items":[{"command":"window.new"}]}]}]})").object();
            CHECK(ToolbarBuilder::migrateConfig(v35));
            const QJsonArray menus = v35.value("toolbars").toArray().at(0).toObject().value("items").toArray();
            CHECK(menus.size() == 2 && menus.at(1).toObject().value("label") == "Help");
            const QJsonArray help = menus.at(1).toObject().value("items").toArray();
            CHECK(help.size() == 3 && help.at(0).toObject().value("command") == "Help" && help.at(0).toObject().value("shortcut") == "F1"
                  && help.at(2).toObject().value("command") == "help.about");
            QJsonObject has = QJsonDocument::fromJson(R"({"configVersion":35,"toolbars":[{"id":"menus","items":[
                {"type":"menu","label":"Mine","items":[{"command":"help.about"}]}]}]})").object();
            ToolbarBuilder::migrateConfig(has);
            CHECK(has.value("toolbars").toArray().at(0).toObject().value("items").toArray().size() == 1);
        }
        {   // 37: the default path aliases become "shell:" folders where they still lead there; new ones added
            const QString dl = Platform::knownFolder("Downloads");
            QJsonObject v36 = QJsonDocument::fromJson(QStringLiteral(R"({"configVersion":36,"display":{"aliases":[
                {"name":"home","path":"~"},{"name":"downloads","path":"%1"},{"name":"documents","path":"D://Elsewhere"},
                {"name":"photos","path":"D://MyPhotos"}]}})").arg(dl).toUtf8()).object();
            CHECK(ToolbarBuilder::migrateConfig(v36));
            QMap<QString, QString> got;
            for (const QJsonValue& v : v36.value("display").toObject().value("aliases").toArray())
                got.insert(v.toObject().value("name").toString(), v.toObject().value("path").toString());
            CHECK(got.value("home") == "~" && got.value("downloads") == "shell:Downloads");
            CHECK(got.value("documents") == "D://Elsewhere" && got.value("photos") == "D://MyPhotos");   // own targets stay
            CHECK(got.value("music") == "shell:Music" && got.value("temp") == "shell:Temp");                 // added
            QJsonObject none = QJsonDocument::fromJson(R"({"configVersion":36,"display":{}})").object();
            ToolbarBuilder::migrateConfig(none);
            CHECK(!none.value("display").toObject().contains("aliases"));   // no list: the defaults apply anyway
        }
        // the default files: F5 is Refresh, Copy has no key
        QFile mf(":/defaults/toolbar_menus.json");
        CHECK(mf.open(QIODevice::ReadOnly));
        {
            const QJsonObject menus{{"toolbars", QJsonArray{QJsonDocument::fromJson(mf.readAll()).object()}}};
            CHECK(keyOf(menus, "nav.refresh") == "F5" && keyOf(menus, "file.copy").isEmpty());
        }
    }


    // ------------------------------------------------------------ SVN columns (a small repository made here)
    {
        const QString svn = SvnStatus::program();
#ifdef Q_OS_WIN
        const QString svnadmin = svn.isEmpty() ? QString() : QFileInfo(svn).absoluteDir().filePath("svnadmin.exe");
#else
        const QString svnadmin = svn.isEmpty() ? QString() : QFileInfo(svn).absoluteDir().filePath("svnadmin");
#endif
        if (svn.isEmpty() || !QFileInfo::exists(svnadmin)) {
            std::printf("  (no svn / svnadmin: the SVN columns are not tested)\n");
        } else {
            auto exec = [](const QString& prog, const QStringList& args) {
                QProcess p;
                p.start(prog, args);
                return p.waitForFinished(60000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
            };
            const QString repo = R + "/svnrepo", wc = R + "/svnwc";
            CHECK(exec(svnadmin, {"create", QDir::toNativeSeparators(repo)}));
            CHECK(exec(svn, {"checkout", QUrl::fromLocalFile(repo).toString(), QDir::toNativeSeparators(wc), "--non-interactive"}));
            const auto write = [](const QString& f, const QByteArray& b) { QFile o(f); return o.open(QIODevice::WriteOnly) && o.write(b) == b.size(); };
            CHECK(write(wc + "/kept.txt", "kept\n") && write(wc + "/changed.txt", "one\n"));
            QDir().mkpath(wc + "/sub");
            CHECK(exec(svn, {"add", QDir::toNativeSeparators(wc + "/kept.txt"), QDir::toNativeSeparators(wc + "/changed.txt"),
                             QDir::toNativeSeparators(wc + "/sub")}));
            CHECK(exec(svn, {"commit", "-m", "first", "--username", "tester", "--non-interactive", QDir::toNativeSeparators(wc)}));
            CHECK(exec(svn, {"update", "--non-interactive", QDir::toNativeSeparators(wc)}));
            CHECK(write(wc + "/changed.txt", "two\n") && write(wc + "/new.txt", "new\n"));

            SvnStatus::setShellAllowed(false);   // first from svn itself (Linux and macOS always)
            Window* l = Window::openNew(wc);
            FilePane* p = l->source();
            QTreeView* v = p->view();
            CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 4; }));
            const auto cell = [&](const QString& name, int col) { return rowByName(v, v->rootIndex(), name).siblingAtColumn(col).data().toString(); };
            // asked in the background; the rows fill in when svn answered
            CHECK(waitFor([&] { return cell("kept.txt", DisplayConfig::SvnStatus) == "Normal"; }, 20000));
            CHECK(cell("changed.txt", DisplayConfig::SvnStatus) == "Modified");
            CHECK(cell("new.txt", DisplayConfig::SvnStatus) == "Unversioned" && cell("new.txt", DisplayConfig::SvnRevision).isEmpty());
            CHECK(cell("sub", DisplayConfig::SvnStatus) == "Normal");
            CHECK(cell("kept.txt", DisplayConfig::SvnRevision) == "1" && cell("kept.txt", DisplayConfig::SvnLastRev) == "1");
            CHECK(cell("kept.txt", DisplayConfig::SvnAuthor) == "tester" && !cell("kept.txt", DisplayConfig::SvnDate).isEmpty());
            CHECK(DisplayConfig::columnIndex("svnAuthor") == DisplayConfig::SvnAuthor);
            // outside a working copy: empty, and svn is not asked
            CHECK(svnText(R + "/svnrepo/format", DisplayConfig::SvnStatus).isEmpty());
            CHECK(SvnStatus::source() == "svn");
#ifdef Q_OS_WIN
            // Windows: from TortoiseSVN's column provider, where it is installed and allowed outside Explorer
            SvnStatus::setShellAllowed(true);
            CHECK(waitFor([&] { cell("kept.txt", DisplayConfig::SvnStatus); return SvnStatus::source() == "TortoiseSVN" || !cell("kept.txt", DisplayConfig::SvnStatus).isEmpty(); }, 20000));
            if (SvnStatus::source() != "TortoiseSVN") {
                std::printf("  (TortoiseSVN's columns are not available here: svn is used)\n");
            } else {   // its cache may need a moment for a new working copy
                CHECK(waitFor([&] { return cell("changed.txt", DisplayConfig::SvnStatus) == "Modified"; }, 30000));
                if (cell("changed.txt", DisplayConfig::SvnStatus) != "Modified")   // what TortoiseSVN said, for the log
                    for (const char* n : {"kept.txt", "changed.txt", "new.txt", "sub"})
                        std::printf("  TortoiseSVN: %s: status \"%s\", last rev \"%s\", author \"%s\", date \"%s\"\n", n,
                                    qPrintable(cell(n, DisplayConfig::SvnStatus)), qPrintable(cell(n, DisplayConfig::SvnLastRev)),
                                    qPrintable(cell(n, DisplayConfig::SvnAuthor)), qPrintable(cell(n, DisplayConfig::SvnDate)));
                CHECK(cell("kept.txt", DisplayConfig::SvnStatus) == "Normal" && cell("new.txt", DisplayConfig::SvnStatus) == "Unversioned");
                CHECK(cell("kept.txt", DisplayConfig::SvnLastRev) == "1" && cell("kept.txt", DisplayConfig::SvnAuthor) == "tester");
                // TortoiseSVN gives no date; svn does, when TortoiseSVN's status cache knew nothing (it is off, or
                // does not run, as in a build service) and svn answered for the folder instead
                if (!cell("kept.txt", DisplayConfig::SvnDate).isEmpty())
                    std::printf("  (TortoiseSVN's status cache gave nothing here: svn answered)\n");
            }
#endif
            l->close();
            settle();
        }
    }

    // ------------------------------------------------------------ About window: version + git commit
    {
        const QString hash = AboutDialog::gitHash();
        static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{7,}$"));
        CHECK(hash.isEmpty() || hex.match(hash).hasMatch());
        CHECK(!AboutDialog::version().isEmpty()
              && (hash.isEmpty() || AboutDialog::version().contains(hash)));
        CHECK(CommandRegistry::instance().find("help.about"));
        Window* l = Window::openNew(R);
        l->runCommand("help.about", {});
        AboutDialog* d = nullptr;
        CHECK(waitFor([&] { d = l->findChild<AboutDialog*>(); return d && d->isVisible(); }));
        // the conductor picture on top (Qt SVG plugin): the dark stage, 16:9, not an empty (window coloured) banner
        auto* banner = d->findChild<QWidget*>("aboutBanner");
        CHECK(banner && banner->isVisible() && banner->width() == 560 && banner->height() == 315);
        if (banner) {
            const QImage img = banner->grab().toImage();
            CHECK(img.pixelColor(img.width() / 2 - img.height() * 7 / 10, 4).lightness() < 80);   // left of the spotlight
            if (qEnvironmentVariableIsSet("DIRMAESTRO_SAVE_ABOUT")) d->grab().save(qEnvironmentVariable("DIRMAESTRO_SAVE_ABOUT"));
        }
        auto* ver = d->findChild<QLabel*>("aboutVersion");
        CHECK(ver && ver->text().contains(AboutDialog::version().toHtmlEscaped()));
        auto* details = d->findChild<QLabel*>("aboutDetails");
        CHECK(details && details->text().contains(hash.isEmpty() ? QStringLiteral("not built from a git checkout") : hash));
        QApplication::clipboard()->clear();
        d->findChild<QPushButton*>("aboutCopy")->click();
        CHECK(QApplication::clipboard()->text().startsWith("Directory Maestro " + AboutDialog::version())
              && QApplication::clipboard()->text().contains("Qt: "));
        // the licence: a notice, and Licences shows the built-in texts (the notices and the whole GPL-3.0)
        auto* licence = d->findChild<QLabel*>("aboutLicence");
        CHECK(licence && licence->text().contains("GPL-3.0-only") && licence->text().contains("NO WARRANTY"));
        d->findChild<QPushButton*>("aboutLicences")->click();
        QDialog* lic = nullptr;
        CHECK(waitFor([&] { lic = d->findChild<QDialog*>("licencesDialog"); return lic && lic->isVisible(); }));
        if (lic) {
            auto* notices = lic->findChild<QTextBrowser*>("licencesNotices");
            auto* gpl = lic->findChild<QPlainTextEdit*>("licencesGpl");
            CHECK(notices && notices->toPlainText().contains("GPL-3.0-only") && notices->toPlainText().contains("libssh")
                  && notices->toPlainText().contains("UnRAR"));
            CHECK(gpl && gpl->toPlainText().contains("GNU GENERAL PUBLIC LICENSE") && gpl->toPlainText().contains("Version 3, 29 June 2007"));
            lic->close();
        }
        // every licence text THIRD-PARTY-NOTICES.md names is in the repository
        {
            QFile nf(":/legal/THIRD-PARTY-NOTICES.md");
            CHECK(nf.open(QIODevice::ReadOnly));
            static const QRegularExpression named(QStringLiteral("`(licenses/[^`]+)`"));
            int n = 0;
            for (auto it = named.globalMatch(QString::fromUtf8(nf.readAll())); it.hasNext(); ++n) {
                const QString f = it.next().captured(1);
                CHECK(QFile::exists(QStringLiteral(DIRMAESTRO_SOURCE_DIR "/") + f) || (qWarning() << "missing:" << f, false));
            }
            CHECK(n >= 5);
        }
        d->close();
        l->close();
        settle();
        // the shipped menu bar has it under Help
        QFile mf(":/defaults/toolbar_menus.json");
        CHECK(mf.open(QIODevice::ReadOnly) && QString::fromUtf8(mf.readAll()).contains("\"help.about\""));
    }

#ifdef Q_OS_WIN
    // ------------------------------------------------------------ Windows property columns (ShellProps)
    {
        const auto& cat = ShellProps::catalogue();
        CHECK(cat.size() > 100);
        const int dimIdx = DisplayConfig::columnIndex("prop:System.Image.Dimensions");
        CHECK(dimIdx >= DisplayConfig::ColumnCount && DisplayConfig::columnId(dimIdx) == "prop:System.Image.Dimensions");
        CHECK(DisplayConfig::totalColumns() == DisplayConfig::ColumnCount + int(cat.size()));
        CHECK(DisplayConfig::categories().contains(DisplayConfig::propCategory("Image")));
        CHECK(DisplayConfig::columnCategory(dimIdx) == DisplayConfig::propCategory("Image"));
        CHECK(DisplayConfig::columnIndex("prop:No.Such.Thing") < 0 && DisplayConfig::columnIndex("prop:System.Size") < 0);   // ours already
        const QString D = R + "/props";
        QDir().mkpath(D);
        QImage img(300, 200, QImage::Format_RGB32);
        img.fill(Qt::darkCyan);
        CHECK(img.save(D + "/pic.png"));
        CHECK(img.scaled(40, 30).save(D + "/small.png"));
        Window* l = Window::openNew(D);
        QTreeView* v = l->source()->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 2; }));
        // not read on the GUI thread: the first answer is empty, the value follows
        const int before = ShellProps::readsDone();
        const QModelIndex pic = rowByName(v, v->rootIndex(), "pic.png");
        CHECK(pic.siblingAtColumn(dimIdx).data().toString().isEmpty());
        CHECK(waitFor([&] { return pic.siblingAtColumn(dimIdx).data().toString().contains("300"); }, 15000));
        CHECK(pic.siblingAtColumn(dimIdx).data().toString().contains("200") && ShellProps::readsDone() > before);
        // the column as configured, and sorting by it (a number for the width: 40 before 300)
        const int widthIdx = DisplayConfig::columnIndex("prop:System.Image.HorizontalSize");
        CHECK(widthIdx > 0);
        {
            DisplayConfig dc = l->source()->display();
            dc.columns = {{"name", 200}, {"prop:System.Image.HorizontalSize", 80}};
            l->source()->applyDisplay(dc);
        }
        CHECK(!v->header()->isSectionHidden(widthIdx) && l->source()->display().columns.size() == 2
              && l->source()->display().columns.at(1).id == "prop:System.Image.HorizontalSize");
        v->sortByColumn(widthIdx, Qt::AscendingOrder);
        CHECK(waitFor([&] { return v->model()->index(0, widthIdx, v->rootIndex()).data().toString().contains("40")
                                   && v->model()->index(1, widthIdx, v->rootIndex()).data().toString().contains("300"); }, 15000));
        // switched off: nothing is read, the cells stay empty
        ShellProps::setOptions({false, false, false});
        const int reads = ShellProps::readsDone();
        CHECK(v->model()->index(0, widthIdx, v->rootIndex()).data().toString().isEmpty());
        settle(300);
        CHECK(ShellProps::readsDone() == reads);
        ShellProps::setOptions({true, false, false});
        l->close();
        settle();
    }
#endif

    // ------------------------------------------------------------ Ctrl+wheel: the font size of a file display
    {
        const QString D = R + "/fontwheel";
        touch(D + "/a.txt", 1);
        Window* l = Window::openNew(D);
        settle();
        FilePane* p = l->source();
        const int normal = p->font().pointSize() > 0 ? p->font().pointSize() : 9;
        const int rowH = p->view()->sizeHintForRow(0);
        auto wheel = [](QWidget* vp, int delta) {
            QWheelEvent e(QPointF(10, 10), vp->mapToGlobal(QPointF(10, 10)), QPoint(), QPoint(0, delta),
                          Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(vp, &e);
        };
        wheel(p->view()->viewport(), 120);
        wheel(p->view()->viewport(), 120);
        CHECK(p->fontSize() == normal + 2 && p->view()->font().pointSize() == normal + 2);
        CHECK(p->view()->sizeHintForRow(0) > rowH);
        CHECK(p->view()->header()->font() == QApplication::font(p->view()->header()));   // column titles stay
        CHECK(p->display().fontSize == normal + 2);
        // it becomes the default a moment later, for new windows too
        CHECK(waitFor([&] { return DisplayConfig::load().fontSize == normal + 2; }, 3000));
        // the icons view too, and smaller
        l->runCommand("view.icons", {});
        wheel(p->iconView()->viewport(), -120);
        CHECK(p->fontSize() == normal + 1 && p->iconView()->font().pointSize() == normal + 1);
        CHECK(waitFor([&] { return DisplayConfig::load().fontSize == normal + 1; }, 3000));
        CHECK(DisplayConfig::fromJson(DisplayConfig::load().toJson()).fontSize == normal + 1);
        l->runCommand("view.details", {});
        // back to the normal font for the tests that follow
        DisplayConfig dc = DisplayConfig::load();
        dc.fontSize = 0;
        DisplayConfig::save(dc);
        p->setFontSize(0);
        CHECK(p->view()->font().pointSize() == normal && p->fontSize() == 0);
        l->close();
        settle();
    }


    // ------------------------------------------------------------ Window > Folder Tree follows the SOURCE
    {
        const QString T = QDir::cleanPath(R + "/tree");
        QDir().mkpath(T + "/left/inner");
        QDir().mkpath(T + "/right");
        QDir().mkpath(T + "/other");
        Window* l = Window::openNew(T + "/left");
        l->setDual(true);
        l->tabs(1)->setCurrentIndex(0);
        settle();
        if (FolderTab* rt = l->currentTab(1)) rt->pane()->goTo(T + "/right");
        CHECK(waitFor([&] { return l->currentTab(1) && QDir::cleanPath(l->currentTab(1)->pane()->path()) == T + "/right"; }));
        l->setActiveSide(0);
        l->markActive();
        l->runCommand("view.folderTree", {});
        FolderTreeWindow* tree = FolderTreeWindow::instance();
        CHECK(tree && tree->isVisible());
        // a dock at the left of the window it was opened in
        CHECK(tree->parentWidget() == l && l->dockWidgetArea(tree) == Qt::LeftDockWidgetArea && !tree->isFloating());
        CHECK(tree->features() & QDockWidget::DockWidgetFloatable && tree->features() & QDockWidget::DockWidgetMovable);
        l->runCommand("view.folderTree", {});
        CHECK(FolderTreeWindow::instance() == tree);   // once only
        auto same = [](const QString& a, const QString& b) { return QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive) == 0; };
        CHECK(waitFor([&] { return same(tree->currentPath(), T + "/left"); }, 8000));
        // the other side of the dual window
        l->setActiveSide(1);
        CHECK(waitFor([&] { return same(tree->currentPath(), T + "/right"); }, 8000));
        // a folder opened in the SOURCE pane
        l->source()->goTo(T + "/other");
        CHECK(waitFor([&] { return same(tree->currentPath(), T + "/other"); }, 8000));
        // another window activated
        Window* l2 = Window::openNew(T + "/left/inner");
        settle();
        l2->markActive();
        CHECK(waitFor([&] { return same(tree->currentPath(), T + "/left/inner"); }, 8000));
        // a folder chosen in the tree opens in the SOURCE pane
        auto* model = static_cast<QFileSystemModel*>(tree->view()->model());
        tree->view()->setCurrentIndex(model->index(T + "/right"));
        CHECK(waitFor([&] { return same(l2->source()->path(), T + "/right"); }));
        CHECK(same(l->currentTab(1)->pane()->path(), T + "/other"));   // the other window stays where it was
        // right-click on a folder in the tree: its menu (our own here: the test hook), for that
        // folder; the tree and the list stay where they are until an entry is chosen
        {
            QMenu* got = nullptr;
            QStringList names;
            ContextMenu::setTestHook([&](QMenu* m) {
                got = m;
                names.clear();
                for (QAction* a : m->actions()) if (!a->isSeparator()) names << a->objectName();
            });
            const QModelIndex other = model->index(T + "/other");
            tree->view()->scrollTo(other);
            emit tree->view()->customContextMenuRequested(tree->view()->visualRect(other).center());
            CHECK(got && names.contains("folderTree.open") && names.contains("folderTree.openInNewTab") && names.contains("copyPath"));
            CHECK(same(tree->currentPath(), T + "/right"));
            Window* src = Window::sourceWindow();
            const int tabs = src->tabs()->count();
            if (got) got->findChild<QAction*>("folderTree.openInNewTab")->trigger();
            CHECK(src->tabs()->count() == tabs + 1 && same(src->source()->path(), T + "/other"));
            src->runCommand("tab.close", {});   // back to the tab before, for the checks further down
            CHECK(waitFor([&] { return src->tabs()->count() == tabs && same(src->source()->path(), T + "/right"); }));
            ContextMenu::setTestHook({});
            settle();
        }
        // closing it and opening it again: it starts at the SOURCE folder
        tree->close();
        settle();
        CHECK(!FolderTreeWindow::instance());
        l->markActive();
        tree = FolderTreeWindow::showWindow();
        CHECK(tree->parentWidget() == l);
        CHECK(waitFor([&] { return same(tree->currentPath(), T + "/other"); }, 8000));
        // floating it still follows the SOURCE
        tree->setFloating(true);
        settle();
        CHECK(tree->isFloating() && tree->isVisible());
        l->setActiveSide(0);
        CHECK(waitFor([&] { return same(tree->currentPath(), T + "/left"); }, 8000));
        tree->setFloating(false);
#ifdef Q_OS_WIN
        // a network drive not known to answer is greyed and can't be opened until the drive scan finds
        // it (the first access to an unreachable share froze the window). Needs a mapped network drive:
        // not on every machine (GitHub has none).
        {
            QAbstractItemModel* tm = tree->view()->model();
            QModelIndex net;
            for (int r = 0; r < tm->rowCount() && !net.isValid(); ++r)
                if (Platform::isNetworkPath(tm->index(r, 0).data(QFileSystemModel::FilePathRole).toString())) net = tm->index(r, 0);
            if (net.isValid()) {
                const QString root = net.data(QFileSystemModel::FilePathRole).toString();
                MountWatcher::instance().setVolumesForTest({});   // nothing answers
                CHECK(!(tm->flags(net) & Qt::ItemIsEnabled) && !tm->hasChildren(net) && !tm->canFetchMore(net));
                CHECK(net.data(Qt::ToolTipRole).toString().contains("not reachable"));
                MountWatcher::instance().setVolumesForTest({{root, root.left(2), VolumeInfo::Network, {}}});   // it answers
                CHECK((tm->flags(net) & Qt::ItemIsEnabled) && tm->hasChildren(net) && !net.data(Qt::ToolTipRole).toString().contains("not reachable"));
                MountWatcher::instance().setVolumesForTest({}, false);
            } else {
                std::printf("  folder tree: no network drive here, waiting drives not checked\n");
            }
        }
#endif
        // the window it is docked in closes: it moves to another one
        QPointer<FolderTreeWindow> moved = tree;
        l->close();
        settle();
        CHECK(moved && moved->parentWidget() == l2 && !moved->isHidden());
        CHECK(l2->dockWidgetArea(moved) == Qt::LeftDockWidgetArea);
        l2->markActive();
        CHECK(waitFor([&] { return same(moved->currentPath(), T + "/right"); }, 8000));
        // closing it removes it
        moved->close();
        settle();
        CHECK(!FolderTreeWindow::instance());

        // a layout keeps the tree: open or not, the side, floating
        FolderTreeWindow::showWindow(l2);
        FolderTreeWindow* lt = FolderTreeWindow::instance();
        l2->addDockWidget(Qt::RightDockWidgetArea, lt);
        settle();
        const QJsonObject right = Layouts::capture(l2, false);
        CHECK(right["folderTree"] == true);
        lt->close();
        settle();
        CHECK(!FolderTreeWindow::instance());
        Layouts::apply(l2, right);
        settle();
        lt = FolderTreeWindow::instance();
        CHECK(lt && lt->parentWidget() == l2 && lt->isVisible() && l2->dockWidgetArea(lt) == Qt::RightDockWidgetArea);
        CHECK(waitFor([&] { return same(lt->currentPath(), T + "/right"); }, 8000));   // and follows the SOURCE
        lt->setFloating(true);
        settle();
        const QJsonObject floating = Layouts::capture(l2, false);
        lt->close();
        settle();
        Layouts::apply(l2, floating);
        settle();
        lt = FolderTreeWindow::instance();
        CHECK(lt && lt->isFloating() && lt->isVisible());
        // a layout without the tree closes it; an older layout (no entry) leaves it as it is
        QJsonObject old = floating;
        old.remove("folderTree");
        Layouts::apply(l2, old);
        settle();
        CHECK(FolderTreeWindow::instance() == lt);
        QJsonObject none = floating;
        none["folderTree"] = false;
        Layouts::apply(l2, none);
        settle();
        CHECK(!FolderTreeWindow::instance());

        // restart: open when the windows closed -> back in the first window of the next run
        FolderTreeWindow::showWindow(l2);
        l2->addDockWidget(Qt::RightDockWidgetArea, FolderTreeWindow::instance());
        l2->close();
        settle();
        CHECK(QSettings().value("window/folderTree").toBool());
        if (FolderTreeWindow::instance()) FolderTreeWindow::instance()->close();   // other windows still open here
        settle();
        FolderTreeWindow::resetStartForTests();   // as if the program started again
        Window* first = Window::openNew(T + "/left");
        settle();
        FolderTreeWindow* back = FolderTreeWindow::instance();
        CHECK(back && back->parentWidget() == first && back->isVisible());
        CHECK(first->dockWidgetArea(back) == Qt::RightDockWidgetArea);   // where it was, from the window state
        CHECK(waitFor([&] { return same(back->currentPath(), T + "/left"); }, 8000));
        // later windows do not bring it back once it was closed
        back->close();
        settle();
        Window* second = Window::openNew(T);
        settle();
        CHECK(!FolderTreeWindow::instance());
        // closed when the windows closed -> not there after a restart
        second->close();
        settle();
        CHECK(!QSettings().value("window/folderTree").toBool());
        first->close();
        settle();
        FolderTreeWindow::resetStartForTests();
        Window* again = Window::openNew(T);
        settle();
        CHECK(!FolderTreeWindow::instance());
        again->close();
        settle();
    }


    // ------------------------------------------------------------ space around file names
    {
        CHECK(DisplayConfig::defaults().nameMargin == 0);
        const QString D = R + "/margin";
        touch(D + "/a.txt", 1);
        FilePane pane(D);
        pane.resize(500, 300);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 1; }));
        settle();
        const QPersistentModelIndex a = v->model()->index(0, 0, v->rootIndex());
        DisplayConfig c = DisplayConfig::defaults();
        c.nameMargin = 0;
        pane.applyDisplay(c);
        settle();
        const int h0 = v->visualRect(a).height();
        const int w0 = static_cast<FileView*>(v)->nameRect(a).width();
        c.nameMargin = 6;
        pane.applyDisplay(c);
        settle();
        CHECK(v->visualRect(a).height() == h0 + 12);
        CHECK(static_cast<FileView*>(v)->nameRect(a).width() == w0 + 6);
        // row spacing: -1 = the style's rows; a number = text (or icon) height + that above and below
        {
            CHECK(DisplayConfig::defaults().rowSpacing == -1);
            const int content = qMax(v->fontMetrics().height(), v->iconSize().isValid() ? v->iconSize().height() : 16);
            DisplayConfig r = DisplayConfig::defaults();
            r.nameMargin = 0;
            r.rowSpacing = 0;
            pane.applyDisplay(r);
            settle();
            const int tight = v->visualRect(a).height();
            CHECK(tight >= v->fontMetrics().height() && tight <= content + 1);
            r.rowSpacing = 5;
            pane.applyDisplay(r);
            settle();
            CHECK(v->visualRect(a).height() == tight + 10);
            r.nameMargin = 2;   // the name margin still adds to it
            pane.applyDisplay(r);
            settle();
            CHECK(v->visualRect(a).height() == tight + 14);
            r.nameMargin = 0;
            r.rowSpacing = -1;   // back to the style's height
            pane.applyDisplay(r);
            settle();
            CHECK(v->visualRect(a).height() == h0);
            CHECK(DisplayConfig::fromJson(QJsonObject{{"view", QJsonObject{{"rowSpacing", 99}}}}).rowSpacing == 16);
            r.rowSpacing = 2;
            CHECK(DisplayConfig::fromJson(r.toJson()).rowSpacing == 2);
            pane.applyDisplay(c);   // as before for the checks below
            settle();
        }
        // clicking the name still selects it
        QTest::mouseClick(v->viewport(), Qt::LeftButton, {}, onName(v, a));
        CHECK(pane.selectedPaths() == QStringList{QDir::cleanPath(D + "/a.txt")});
        // the row paints (selected) without trouble
        QImage img(v->viewport()->size(), QImage::Format_ARGB32);
        v->viewport()->render(&img);
        CHECK(!img.isNull());
        CHECK(DisplayConfig::fromJson(c.toJson()).nameMargin == 6);
        {
            PreferencesDialog dlg;
            dlg.showPage("views");
            auto* spin = dlg.findChild<QSpinBox*>("nameMargin");
            CHECK(spin && spin->value() == DisplayConfig::load().nameMargin);
            auto* rows = dlg.findChild<QSpinBox*>("rowSpacing");
            CHECK(rows && rows->value() == DisplayConfig::load().rowSpacing && rows->text() == "As the style draws them");
        }
    }

    // ------------------------------------------------------------ alternating row colours (Details)
    {
        const DisplayConfig d = DisplayConfig::defaults();
        CHECK(d.alternateRows && d.alternateColor.isEmpty());
        DisplayConfig c = d;
        c.alternateRows = false;
        c.alternateColor = "#ff0000";
        CHECK(DisplayConfig::fromJson(c.toJson()).alternateRows == false && DisplayConfig::fromJson(c.toJson()).alternateColor == "#ff0000");
        QJsonObject bad = c.toJson();
        QJsonObject view = bad.value("view").toObject();
        view["alternateColor"] = "no colour";
        bad["view"] = view;
        CHECK(DisplayConfig::fromJson(bad).alternateColor.isEmpty());   // automatic then

        const QString D = R + "/stripes";
        for (const char* n : {"a.txt", "b.txt", "c.txt"}) touch(D + "/" + n, 1);
        FilePane pane(D);
        pane.resize(500, 300);
        pane.show();
        QTreeView* v = pane.view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) == 3; }));
        settle();
        v->clearSelection();
        v->setCurrentIndex(QModelIndex());
        // the colour of a row at the right edge, where no text is
        auto rowPixel = [&](int row) {
            settle();
            QImage img(v->viewport()->size(), QImage::Format_ARGB32);
            img.fill(Qt::transparent);
            v->viewport()->render(&img);
            const QRect r = v->visualRect(v->model()->index(row, 0, v->rootIndex()));
            return img.pixelColor(img.width() - 4, r.center().y());
        };
        const QColor base = v->palette().color(QPalette::Base);
        FileView::setRowColors(true, "#ff0000");
        CHECK(v->alternatingRowColors() && rowPixel(1) == QColor(Qt::red) && rowPixel(0) == base && rowPixel(2) == base);
        FileView::setRowColors(true, QString());   // automatic: a faint shade, not the background itself
        const QColor autoColor = FileView::rowColor(QApplication::palette(v));
        CHECK(rowPixel(1).rgba() == autoColor.rgba() && autoColor != base && qAbs(autoColor.lightness() - base.lightness()) < 30);
        // an own colour that suits only the other mode gives way to the automatic one (light stripes under
        // light text); one that suits the palette, or a strong colour in between, stays
        {
            QPalette dark = QApplication::palette(v);
            dark.setColor(QPalette::Base, QColor("#1e1e1e"));
            dark.setColor(QPalette::Text, QColor("#f0f0f0"));
            QPalette light = dark;
            light.setColor(QPalette::Base, Qt::white);
            light.setColor(QPalette::Text, Qt::black);
            FileView::setRowColors(true, "#f8f8f8");
            CHECK(FileView::rowColor(light) == QColor("#f8f8f8"));
            const QColor d = FileView::rowColor(dark);
            CHECK(d != QColor("#f8f8f8") && d.lightness() < 60);
            FileView::setRowColors(true, "#2a2d2e");
            CHECK(FileView::rowColor(dark) == QColor("#2a2d2e") && FileView::rowColor(light) != QColor("#2a2d2e"));
            FileView::setRowColors(true, "#ff0000");
            CHECK(FileView::rowColor(dark) == QColor(Qt::red) && FileView::rowColor(light) == QColor(Qt::red));
        }
        FileView::setRowColors(false, "#ff0000");
        CHECK(!v->alternatingRowColors() && rowPixel(1) == base);
        // a new view gets the setting too
        {
            FileView fresh;
            CHECK(!fresh.alternatingRowColors());
        }
        // Preferences > View Modes shows and saves it
        {
            DisplayConfig saved = DisplayConfig::load();
            saved.alternateColor = "#123456";
            DisplayConfig::save(saved);
            PreferencesDialog dlg;
            dlg.showPage("views");
            auto* box = dlg.findChild<QCheckBox*>("alternateRows");
            auto* btn = dlg.findChild<QToolButton*>("alternateColor");
            CHECK(box && btn && box->isChecked() == saved.alternateRows && btn->text() == "#123456");
            box->setChecked(false);
            CHECK(!btn->isEnabled());
            box->setChecked(true);
            dlg.findChild<QToolButton*>("alternateColorAuto")->click();
            CHECK(btn->text().startsWith("Automatic"));
            CHECK(dlg.apply());
            CHECK(DisplayConfig::load().alternateRows && DisplayConfig::load().alternateColor.isEmpty());
        }
        FileView::setRowColors(true, QString());
    }


    // ------------------------------------------------------------ layouts are folders with their own settings
    {
        Window* l = Window::openNew(R);
        settle();
        CHECK(Layouts::current() == "Default");
        const QJsonObject before = ToolbarBuilder::loadConfig();
        DisplayConfig dc = DisplayConfig::load();
        const int margin = dc.nameMargin;
        l->runCommand("window.saveLayout", {{"name", "Everything"}});
        CHECK(Layouts::current() == "Everything" && Layouts::hasSettings("Everything"));
        CHECK(QFileInfo::exists(Layouts::folderOf("Everything") + "/toolbar_fileops.json"));
        CHECK(ToolbarBuilder::settingsDir() == Layouts::folderOf("Everything"));
        // changes now go into Everything: one button less and a file display setting
        QJsonObject cfg = ToolbarBuilder::loadConfig();
        QJsonArray bars = cfg["toolbars"].toArray();
        for (int b = 0; b < bars.size(); ++b) {
            QJsonObject o = bars[b].toObject();
            if (o["id"] != "fileops") continue;
            QJsonArray items = o["items"].toArray();
            items.removeLast();
            o["items"] = items;
            bars[b] = o;
        }
        cfg["toolbars"] = bars;
        ToolbarBuilder::saveUserConfig(cfg);
        Window::reloadAllToolbars();
        CHECK(l->findChild<QToolBar*>("fileops")->actions().size() == 3);
        dc.nameMargin = margin + 4;
        DisplayConfig::save(dc);
        // Default still has them as they were
        l->runCommand("window.loadLayout", {{"name", "Default"}});
        CHECK(Layouts::current() == "Default");
        CHECK(ToolbarBuilder::loadConfig()["toolbars"] == before["toolbars"]);
        CHECK(l->findChild<QToolBar*>("fileops") && l->findChild<QToolBar*>("fileops")->actions().size() == 4);
        CHECK(DisplayConfig::load().nameMargin == margin);
        // and Everything brings its own back, in every window
        l->runCommand("window.loadLayout", {{"name", "Everything"}});
        CHECK(l->findChild<QToolBar*>("fileops")->actions().size() == 3 && DisplayConfig::load().nameMargin == margin + 4);
        // a toolbar file the layout lacks comes from Default
        QFile::remove(Layouts::folderOf("Everything") + "/toolbar_fileops.json");
        l->runCommand("window.loadLayout", {{"name", "Everything"}});
        CHECK(l->findChild<QToolBar*>("fileops")->actions().size() == 4);
        // the Save Layout dialog says what it does
        {
            SaveLayoutDialog dlg(l);
            CHECK(dlg.findChild<QLabel*>("layoutNote") && !dlg.findChild<QCheckBox*>("layoutConfig"));
        }
        // the layout in use is shown in bold and cannot be deleted
        {
            LayoutsDialog dlg(l);
            QListWidget* list = dlg.list();
            for (int i = 0; i < list->count(); ++i)
                CHECK(list->item(i)->font().bold() == (list->item(i)->text() == "Everything"));
            list->setCurrentRow(list->row(list->findItems("Everything", Qt::MatchExactly).first()));
            CHECK(!dlg.findChild<QPushButton*>("layoutDelete")->isEnabled());
            list->setCurrentRow(list->row(list->findItems("Default", Qt::MatchExactly).first()));
            CHECK(!dlg.findChild<QPushButton*>("layoutDelete")->isEnabled() && !dlg.findChild<QPushButton*>("layoutRename")->isEnabled());
        }
        l->runCommand("window.loadLayout", {{"name", "Default"}});
        CHECK(Layouts::remove("Everything"));
        l->close();
    }

    // ------------------------------------------------------------ drive buttons: the longest name
    {
        CHECK(DisplayConfig::defaults().driveLabelChars == 16);
        const QString ell(QChar(0x2026));
        CHECK(ToolbarBuilder::driveLabel("linux-headers-6.18", 8) == "linux-h" + ell);
        CHECK(ToolbarBuilder::driveLabel("C:", 8) == "C:" && ToolbarBuilder::driveLabel("abcdefghij", 0) == "abcdefghij"
              && ToolbarBuilder::driveLabel("abc", 1) == ell);
        const DisplayConfig before = DisplayConfig::load();
        DisplayConfig c = before;
        c.driveLabelChars = 5;
        CHECK(DisplayConfig::fromJson(c.toJson()).driveLabelChars == 5 && !(c == before));
        CHECK(DisplayConfig::fromJson(QJsonObject{{"driveLabelChars", -3}}).driveLabelChars == 0);
        Window* l = Window::openNew(R);
        auto driveButtons = [l] {
            QList<QAction*> out;
            for (QToolBar* tb : l->findChildren<QToolBar*>())   // on the bars (replaced ones are deleted later)
                for (QAction* a : tb->actions())
                    if (a->property("isDrive").toBool()) out << a;
            return out;
        };
        CHECK(!driveButtons().isEmpty());
        {   // Preferences > Toolbars: 1 character; the drive buttons follow, their whole name in the tool tip
            PreferencesDialog dlg(l);
            dlg.showPage("toolbars");
            auto* box = dlg.findChild<QSpinBox*>("driveLabelChars");
            CHECK(box && box->value() == 16);
            if (box) box->setValue(1);
            dlg.apply();
        }
        CHECK(DisplayConfig::load().driveLabelChars == 1);
        for (QAction* a : driveButtons()) CHECK(a->text() == ell && a->toolTip().contains('\n'));
        CHECK(DisplayConfig::save(before));
        before.applyGlobal();
        for (QAction* a : driveButtons()) CHECK(a->text() != ell && !a->toolTip().contains('\n'));
        l->close();
    }

    // ------------------------------------------------------------ lock toolbars
    {
        CHECK(DisplayConfig::defaults().lockToolbars);
        Window* l = Window::openNew(R);
        auto bars = [l] {
            QList<QToolBar*> out;
            for (QToolBar* tb : l->findChildren<QToolBar*>())
                if (tb->property("cfgVisible").isValid() && tb->parentWidget() == l) out << tb;   // the window's own
            return out;
        };
        CHECK(bars().size() >= 2);
        auto pathBarsLocked = [l] {   // the bars beside the path are never moved
            for (QToolBar* tb : l->findChildren<QToolBar*>())
                if (tb->parentWidget() != l && (tb->isMovable() || tb->isFloatable())) return false;
            return true;
        };
        for (QToolBar* tb : bars()) CHECK(!tb->isMovable() && !tb->isFloatable());
        // the toolbars' right-click menu has the switch
        {
            std::unique_ptr<QMenu> m(l->createPopupMenu());
            auto* lock = m->findChild<QAction*>("lockToolbars");
            CHECK(lock && lock->isCheckable() && lock->isChecked());
            lock->trigger();   // unlock
        }
        CHECK(!DisplayConfig::load().lockToolbars);
        for (QToolBar* tb : bars()) CHECK(tb->isMovable() && tb->isFloatable());
        CHECK(pathBarsLocked());
        // a rebuilt toolbar set and a new window follow the setting
        Window::reloadAllToolbars();
        for (QToolBar* tb : bars()) CHECK(tb->isMovable());
        CHECK(pathBarsLocked());
        l->runCommand("view.lockToolbars", {{"checked", true}});
        CHECK(DisplayConfig::load().lockToolbars);
        for (QToolBar* tb : bars()) CHECK(!tb->isMovable() && !tb->isFloatable());
        Window::reloadAllToolbars();
        for (QToolBar* tb : bars()) CHECK(!tb->isMovable());
        // the menu entry shows the state
        bool seen = false;
        for (QAction* a : l->findChildren<QAction*>())
            if (a->property("commandId").toString() == "view.lockToolbars") { seen = true; CHECK(a->isCheckable() && a->isChecked()); }
        CHECK(seen);
        // Preferences > Toolbars
        {
            PreferencesDialog dlg;
            dlg.showPage("toolbars");
            auto* box = dlg.findChild<QCheckBox*>("lockToolbars");
            CHECK(box && box->isChecked());
            box->setChecked(false);
            dlg.apply();
        }
        CHECK(!DisplayConfig::load().lockToolbars);
        for (QToolBar* tb : bars()) CHECK(tb->isMovable());
        l->runCommand("view.lockToolbars", {});   // no argument: toggles
        CHECK(DisplayConfig::load().lockToolbars);
        l->close();
    }

    return testResult(failures, "all display / tab / recursive tests passed");
}
