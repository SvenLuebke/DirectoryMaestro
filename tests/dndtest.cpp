// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Headless tests for: drag & drop of files into a pane, drag & drop in the toolbar editor,
// SOURCE/DEST roles across windows, and "the mount watcher does not spin the CPU".
#include "TestResult.h"
#include "../src/CommandRegistry.h"
#include "../src/DisplayConfig.h"
#include "../src/InlineRename.h"
#include "../src/FileClipboard.h"
#include "../src/ArchiveMime.h"
#include <QClipboard>
#include <QAction>
#include <QtEndian>
#include "../src/FilePane.h"
#include "../src/FileView.h"
#include "../src/FileIconView.h"
#include "../src/FolderTab.h"
#include "../src/JobQueue.h"
#include "../src/Window.h"
#include "../src/MountWatcher.h"
#include "../src/ToolbarEditor.h"

#include <QApplication>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QDateTime>
#include <QTest>
#include <QDir>
#include <QImage>
#include "../src/FileLog.h"
#include "../src/Undo.h"
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QStandardItemModel>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QJsonArray>
#include <QMimeData>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <memory>
#include <QTimer>
#include <ctime>
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#endif
#include <functional>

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

static QByteArray readAll(const QString& p)
{
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static void touch(const QString& p, const QByteArray& d = "x")
{
    QDir().mkpath(QFileInfo(p).absolutePath());
    QFile f(p);
    CHECK(f.open(QIODevice::WriteOnly));
    f.write(d);
}

// Sends the same sequence a real drag produces: enter, move, drop. Returns whether the drop was accepted.
// (Qt delivers a drop only to the widget that accepted the preceding enter, so all three are needed.)
// cursorAction: what the user sees while hovering; finalAction: what the drag source is told afterwards.
static bool drop(QWidget* viewport, const QPoint& pos, const QMimeData& mime, Qt::KeyboardModifiers mods,
                 Qt::DropAction* cursorAction = nullptr, Qt::DropAction* finalAction = nullptr)
{
    const Qt::DropActions acts = Qt::CopyAction | Qt::MoveAction;
    QDragEnterEvent enter(dragPos(pos), acts, &mime, Qt::LeftButton, mods);
    QApplication::sendEvent(viewport, &enter);
    QDragMoveEvent move(dragPos(pos), acts, &mime, Qt::LeftButton, mods);
    QApplication::sendEvent(viewport, &move);
    if (cursorAction) *cursorAction = move.dropAction();
    QDropEvent d(QPointF(pos), acts, &mime, Qt::LeftButton, mods);
    QApplication::sendEvent(viewport, &d);
    if (finalAction) *finalAction = d.dropAction();
    return d.isAccepted();
}

static QMimeData* urlMime(const QStringList& paths)
{
    auto* m = new QMimeData;
    QList<QUrl> urls;
    for (const QString& p : paths) urls << QUrl::fromLocalFile(p);
    m->setUrls(urls);
    return m;
}

static void waitJobs() { waitFor([] { return !JobQueue::instance().hasActiveJobs(); }); }

// CPU time this process has used, in seconds. (On Windows clock() is wall-clock time, not CPU time.)
static double cpuSeconds()
{
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0;
    auto secs = [](const FILETIME& f) { return double((quint64(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
    return secs(kernel) + secs(user);
#else
    return double(clock()) / CLOCKS_PER_SEC;
#endif
}

int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // failure lines survive a crash or a hang
    QTemporaryDir tmp;
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QApplication::setOrganizationName("dirmaestro-test");
    QApplication::setApplicationName("dirmaestro-dnd-test");
    QStandardPaths::setTestModeEnabled(true);   // never touch the real user's config or settings
    // Linux: the trash lives in the data folder, and moving to the trash fails while that folder is missing
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).removeRecursively();
    QSettings().clear();
    CommandRegistry::instance().registerBuiltins();
    const QString R = tmp.path();

    // ------------------------------------------------------------ 1. the mount watcher is idle when nothing is mounted
    {
        const double c0 = cpuSeconds();
        QEventLoop l;
        QTimer::singleShot(1000, &l, &QEventLoop::quit);
        MountWatcher::instance();
        l.exec();
        const double cpu = cpuSeconds() - c0;
        CHECK(cpu < 0.3);   // a spinning notifier would burn ~1.0 here
    }

    // ------------------------------------------------------------ 2. dropping files into a pane
    touch(R + "/a/f1.txt", "one");
    touch(R + "/a/f2.txt", "two");
    touch(R + "/a/f3.txt", "three");
    touch(R + "/a/f4.txt", "four");
    QDir().mkpath(R + "/b/sub");
    touch(R + "/b/existing.txt");
    {
        FilePane pane(R + "/b");
        pane.resize(500, 400);
        pane.show();
        CHECK(waitFor([&] { const auto s = pane.stats(); return s.totDirs + s.totFiles == 2; }));
        auto* view = pane.findChild<FileView*>();
        CHECK(view != nullptr);
        QWidget* vp = view->viewport();
        const QPoint empty(40, vp->height() - 8);   // below the rows = the pane's own folder

        // Ctrl = copy
        std::unique_ptr<QMimeData> m1(urlMime({R + "/a/f1.txt"}));
        CHECK(drop(vp, empty, *m1, Qt::ControlModifier));
        waitJobs();
        CHECK(QFile::exists(R + "/b/f1.txt") && QFile::exists(R + "/a/f1.txt"));

        // no modifier, same filesystem = move
        std::unique_ptr<QMimeData> m2(urlMime({R + "/a/f2.txt"}));
        CHECK(drop(vp, empty, *m2, Qt::NoModifier));
        waitJobs();
        CHECK(QFile::exists(R + "/b/f2.txt") && !QFile::exists(R + "/a/f2.txt"));

        // Shift = move even though Ctrl would copy; drop on the "sub" folder row = into that folder
        QAbstractItemModel* model = view->model();   // a sort proxy over the QFileSystemModel
        QModelIndex subIdx;
        CHECK(waitFor([&] {
            for (int i = 0; i < model->rowCount(view->rootIndex()); ++i)
                if (model->index(i, 0, view->rootIndex()).data().toString() == "sub") { subIdx = model->index(i, 0, view->rootIndex()); return true; }
            return false;
        }));
        const QPoint onSub = view->nameRect(subIdx).center();   // only the name counts with "select by name" (the default)
        std::unique_ptr<QMimeData> m3(urlMime({R + "/a/f3.txt"}));
        CHECK(drop(vp, onSub, *m3, Qt::ShiftModifier));
        waitJobs();
        CHECK(QFile::exists(R + "/b/sub/f3.txt") && !QFile::exists(R + "/a/f3.txt"));

        // several files at once, and the drag source is told "copied" so it never deletes anything itself
        touch(R + "/a/g1"); touch(R + "/a/g2");
        std::unique_ptr<QMimeData> m4(urlMime({R + "/a/g1", R + "/a/g2"}));
        Qt::DropAction cursor = Qt::IgnoreAction, finalAct = Qt::IgnoreAction;
        CHECK(drop(vp, empty, *m4, Qt::NoModifier, &cursor, &finalAct));
        CHECK(cursor == Qt::MoveAction);      // same filesystem: the user sees "move" ...
        CHECK(finalAct == Qt::CopyAction);    // ... but the source is told "copied" so it never deletes anything itself
        waitJobs();
        CHECK(QFile::exists(R + "/b/g1") && QFile::exists(R + "/b/g2"));
        CHECK(!QFile::exists(R + "/a/g1") && !QFile::exists(R + "/a/g2"));   // the job did the move

        // moving a file into the folder it is already in is a no-op, not an error or a duplicate
        const int jobsBefore = JobQueue::instance().jobs().size();
        std::unique_ptr<QMimeData> m5(urlMime({R + "/b/existing.txt"}));
        drop(vp, empty, *m5, Qt::NoModifier);
        CHECK(JobQueue::instance().jobs().size() == jobsBefore);
        CHECK(QFile::exists(R + "/b/existing.txt"));

        // non-file drops (plain text, web URLs) are rejected
        QMimeData text;
        text.setText("hello");
        CHECK(!drop(vp, empty, text, Qt::NoModifier));
        QMimeData web;
        web.setUrls({QUrl("https://example.org/x")});
        CHECK(!drop(vp, empty, web, Qt::NoModifier));

        // the icon view drops by the same rule: onto a folder = into it; a folder onto itself (even written
        // "sub/") = into the pane's folder, where it already is: nothing happens
        pane.setViewMode("icons");
        auto* icons = pane.findChild<FileIconView*>();
        CHECK(icons && icons->isVisible());
        if (icons) {
            QModelIndex sub;
            for (int i = 0; i < icons->model()->rowCount(icons->rootIndex()); ++i)
                if (icons->model()->index(i, 0, icons->rootIndex()).data().toString() == "sub") sub = icons->model()->index(i, 0, icons->rootIndex());
            CHECK(sub.isValid());
            const QPoint onSubIcon = icons->visualRect(sub).center();
            std::unique_ptr<QMimeData> m6(urlMime({R + "/a/f4.txt"}));
            CHECK(drop(icons->viewport(), onSubIcon, *m6, Qt::ShiftModifier));
            waitJobs();
            CHECK(QFile::exists(R + "/b/sub/f4.txt") && !QFile::exists(R + "/a/f4.txt"));
            const int jobsNow = JobQueue::instance().jobs().size();
            QMimeData self;
            self.setUrls({QUrl::fromLocalFile(R + "/b/sub/")});
            drop(icons->viewport(), onSubIcon, self, Qt::NoModifier);
            waitJobs();
            CHECK(JobQueue::instance().jobs().size() == jobsNow);
            CHECK(!QFileInfo::exists(R + "/b/sub/sub"));
            CHECK(QFileInfo(R + "/b/sub").isDir());
        }
        pane.setViewMode("details");
    }

    // the rule itself: a file in an opened subfolder (recursive view) = that folder; sftp:// paths kept as they are
    {
        QStandardItemModel m;
        auto* folder = new QStandardItem("dir");
        folder->setData("C:/x/dir", Qt::UserRole);
        folder->setData(true, Qt::UserRole + 1);
        auto* inner = new QStandardItem("inner.txt");
        inner->setData("C:/x/dir/inner.txt", Qt::UserRole);
        folder->appendRow(inner);
        auto* remote = new QStandardItem("srv");
        remote->setData("sftp://host//srv", Qt::UserRole);
        remote->setData(true, Qt::UserRole + 1);
        m.appendRow(folder);
        m.appendRow(remote);
        const FileView::PathOf pathOf = [](const QModelIndex& i) { return i.data(Qt::UserRole).toString(); };
        const FileView::IsDir isDir = [](const QModelIndex& i) { return i.data(Qt::UserRole + 1).toBool(); };
        QModelIndex hit;
        const QModelIndex dirIdx = m.indexFromItem(folder), innerIdx = m.indexFromItem(inner);
        CHECK(FileView::dropTargetAt(innerIdx, {}, {}, "C:/x", pathOf, isDir, &hit) == "C:/x/dir" && hit == dirIdx);
        CHECK(FileView::dropTargetAt(dirIdx, {}, {"C:/x/dir/"}, "C:/x", pathOf, isDir, &hit) == "C:/x" && !hit.isValid());
        CHECK(FileView::dropTargetAt(m.indexFromItem(remote), {}, {}, "C:/x", pathOf, isDir, &hit) == "sftp://host//srv");
        CHECK(FileView::dropTargetAt({}, {}, {}, "C:/x", pathOf, isDir, &hit) == "C:/x" && !hit.isValid());
    }

    // ------------------------------------------------------------ 3. SOURCE / DEST across windows
    touch(R + "/l1/one.txt", "1");
    touch(R + "/l2/two.txt", "2");
    {
        Window* l1 = Window::openNew(R + "/l1");
        Window* l2 = Window::openNew(R + "/l2");   // opened last = SOURCE, the one before = DEST
        CHECK(l2->role() == Window::SourceRole && l1->role() == Window::DestRole);
        CHECK(l2->dest() == l1->source());

        l1->markActive();                          // click on the first window: roles swap
        CHECK(l1->role() == Window::SourceRole && l2->role() == Window::DestRole);
        CHECK(l1->dest() == l2->source());

        // Copy in the SOURCE window puts the marked file into the DEST window's folder
        CHECK(waitFor([&] { return l1->source()->stats().totFiles == 1; }));
        l1->source()->selectAll();
        CommandRegistry::instance().find("file.copy")->run(l1, {});
        waitJobs();
        CHECK(QFile::exists(R + "/l2/one.txt") && QFile::exists(R + "/l1/one.txt"));

        // ... and the other way round after clicking the second window (clean up first: a leftover
        // one.txt would make the move ask about a conflict, and nobody is there to answer)
        QFile::remove(R + "/l2/one.txt");
        l2->markActive();
        CHECK(waitFor([&] { return l2->source()->stats().totFiles == 1; }));
        l2->source()->selectAll();
        CommandRegistry::instance().find("file.move")->run(l2, {});
        waitJobs();
        CHECK(QFile::exists(R + "/l1/two.txt") && !QFile::exists(R + "/l2/two.txt"));

        // a third window: only the one used right before it is DEST
        Window* l3 = Window::openNew(R + "/b");
        CHECK(l3->role() == Window::SourceRole && l2->role() == Window::DestRole && l1->role() == Window::NoRole);

        // a dual-pane window keeps its destination inside its own window; other windows show no DEST
        l3->setDual(true);
        CHECK(l3->dest() == l3->currentTab(1)->source() && l3->dest() != nullptr && l3->dest() != l3->source());
        CHECK(l2->role() == Window::NoRole);
        l3->setDual(false);
        CHECK(l2->role() == Window::DestRole);

        // closing the SOURCE window hands the role to another open window (which one depends on what the
        // window system activates next); there is never zero or two sources, and the closed one is gone
        l3->close();
        // (the test has no outer event loop, so deferred deletes must be flushed by hand; the app does this itself)
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        CHECK(waitFor([&] { return (l1->role() == Window::SourceRole) != (l2->role() == Window::SourceRole); }));
        CHECK((l1->role() == Window::DestRole) != (l2->role() == Window::DestRole));
        l1->close();
        l2->close();
    }

    // ------------------------------------------------------------ 4. drag & drop in the toolbar editor
    {
        Window* host = Window::openNew(R);
        ToolbarEditor ed(host);
        ed.show();
        auto* bars = ed.findChild<QListWidget*>("barList");
        auto* tree = ed.findChild<ItemTree*>("itemTree");
        auto* cmds = ed.findChild<CommandList*>("commandList");
        CHECK(bars && tree && cmds);

        // the list hands out the command id as mime data
        QTreeWidgetItem* rename = nullptr;
        for (int i = 0; i < cmds->topLevelItemCount(); ++i)
            if (cmds->topLevelItem(i)->data(0, Qt::UserRole).toString() == "file.rename") rename = cmds->topLevelItem(i);
        CHECK(rename != nullptr);
        QMimeData mime;
        mime.setData(CommandList::mimeFormat(), "file.rename");

        // drop onto the lower edge of the first button in "Buttons" -> inserted right after it
        bars->setCurrentRow(1);
        const int before = tree->topLevelItemCount();
        QTreeWidgetItem* first = tree->topLevelItem(0);
        QRect r = tree->visualItemRect(first);
        CHECK(drop(tree->viewport(), QPoint(r.center().x(), r.bottom() - 1), mime, Qt::NoModifier));
        CHECK(tree->topLevelItemCount() == before + 1);
        CHECK(tree->topLevelItem(1)->data(0, Qt::UserRole).toMap().value("command") == "file.rename");

        // drop onto a menu item -> becomes the last child of that menu
        bars->setCurrentRow(0);   // "Menus": first top-level item is the File menu
        QTreeWidgetItem* fileMenu = tree->topLevelItem(0);
        const int children = fileMenu->childCount();
        r = tree->visualItemRect(fileMenu);
        CHECK(drop(tree->viewport(), r.center(), mime, Qt::NoModifier));
        CHECK(fileMenu->childCount() == children + 1);
        CHECK(fileMenu->child(children)->data(0, Qt::UserRole).toMap().value("command") == "file.rename");

        // the dragged-in item is part of what would be saved
        const QJsonArray menuItems = ed.currentConfig()["toolbars"].toArray()[0].toObject()["items"].toArray();
        const QJsonArray fileItems = menuItems[0].toObject()["items"].toArray();
        CHECK(fileItems.last().toObject()["command"] == "file.rename");
        host->close();
    }

    // ------------------------------------------------------------ 5. renaming in place (F2)
    {
        CHECK(InlineRename::selection("report.final.pdf", false, "name") == qMakePair(0, 12));
        CHECK(InlineRename::selection("report.final.pdf", false, "all") == qMakePair(0, 16));
        CHECK(InlineRename::selection(".bashrc", false, "name") == qMakePair(0, 7));
        CHECK(InlineRename::selection("noext", false, "name") == qMakePair(0, 5));
        CHECK(InlineRename::selection("my.folder", true, "name") == qMakePair(0, 9));
        DisplayConfig dc;
        CHECK(dc.renameInPlace && dc.renameSelect == "name");
        dc.renameInPlace = false;
        dc.renameSelect = "all";
        const DisplayConfig back = DisplayConfig::fromJson(dc.toJson());
        CHECK(!back.renameInPlace);
        CHECK(back.renameSelect == "all");
        CHECK(DisplayConfig::fromJson(back.toJson()) == back);
        CHECK(DisplayConfig::fromJson(QJsonObject{{"rename", QJsonObject{{"select", "bogus"}}}}).renameSelect == "name");

        touch(R + "/ren/report.final.pdf", "pdf");
        touch(R + "/ren/other.txt", "x");
        QDir().mkpath(R + "/ren/my.folder");
        Window* l = Window::openNew(R + "/ren");
        FilePane* p = l->source();
        CHECK(waitFor([&] { return p->stats().totFiles == 2; }));
        auto editor = [&]() -> QLineEdit* {
            for (QLineEdit* e : p->findChildren<QLineEdit*>("renameEditor")) if (e->isVisible()) return e;
            return nullptr;
        };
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
        auto click = [](QWidget* w, const char* button) {
            if (auto* b = w->findChild<QPushButton*>(button)) b->click();
        };
        auto renameVia = [&](const QString& path) {
            p->selectPath(path);
            CHECK(waitFor([&] { return p->currentItemPath() == path; }));
            CommandRegistry::instance().find("file.rename")->run(l, {});
            QTest::qWait(50);
            return editor();
        };
        // F2: an editor over the name, "report.final" selected, Enter renames
        QLineEdit* e = renameVia(R + "/ren/report.final.pdf");
        CHECK(e != nullptr);
        CHECK(p->isRenaming());
        if (e) {
            CHECK(e->text() == "report.final.pdf");
            CHECK(e->selectedText() == "report.final");
            QTest::keyClicks(e, "summary");   // typing replaces the selection, the extension stays
            CHECK(e->text() == "summary.pdf");
            // the Enter that ends renaming does not open the file as well (it goes on to the list)
            QStringList ran;
            const QMetaObject::Connection spy = QObject::connect(p, &FilePane::commandRequested, p,
                [&](const QString& cmd, const QVariantMap&) { ran << cmd; });
            QTest::keyClick(e, Qt::Key_Return);
            QTest::qWait(100);
            QObject::disconnect(spy);
            CHECK(ran.filter("item.").isEmpty());
            CHECK(waitFor([&] { return QFile::exists(R + "/ren/summary.pdf"); }));
            CHECK(!QFile::exists(R + "/ren/report.final.pdf"));
            CHECK(readAll(R + "/ren/summary.pdf") == "pdf");
            CHECK(waitFor([&] { return p->currentItemPath() == R + "/ren/summary.pdf"; }));   // still the current item
        }
        // Esc cancels
        e = renameVia(R + "/ren/other.txt");
        CHECK(e != nullptr);
        if (e) {
            e->setText("changed.txt");
            QTest::keyClick(e, Qt::Key_Escape);
            QTest::qWait(100);
            CHECK(QFile::exists(R + "/ren/other.txt") && !QFile::exists(R + "/ren/changed.txt"));
            CHECK(!p->isRenaming());
        }
        // a name that is taken: the conflict dialog (more below); Cancel changes nothing
        e = renameVia(R + "/ren/other.txt");
        if (e) {
            bool asked = false;
            onDialog("renameConflictDialog", [&](QWidget* d) { asked = true; click(d, "renameCancel"); });
            e->setText("summary.pdf");
            QTest::keyClick(e, Qt::Key_Return);
            CHECK(waitFor([&] { return asked; }));
            QTest::qWait(100);
            CHECK(QFile::exists(R + "/ren/other.txt") && readAll(R + "/ren/summary.pdf") == "pdf");
            l->activateWindow();   // offscreen: the window is not made active again after the dialog by itself
            QTest::qWait(50);
        }
        // folders: the whole name
        e = renameVia(R + "/ren/my.folder");
        CHECK(e && e->selectedText() == "my.folder");
        if (e) QTest::keyClick(e, Qt::Key_Escape);
        // "whole name" from Preferences
        InlineRename::setSelectMode("all");
        e = renameVia(R + "/ren/other.txt");
        CHECK(e && e->selectedText() == "other.txt");
        if (e) QTest::keyClick(e, Qt::Key_Escape);
        InlineRename::setSelectMode("name");
        // the icon views edit in place too
        p->setViewMode("icons");
        QTest::qWait(50);
        e = renameVia(R + "/ren/other.txt");
        CHECK(e && e->selectedText() == "other");
        if (e) {
            e->setText("icon.txt");
            QTest::keyClick(e, Qt::Key_Return);
            CHECK(waitFor([&] { return QFile::exists(R + "/ren/icon.txt"); }));
        }
        p->setViewMode("details");
        // double-click still opens, it never starts the editor
        CHECK(p->view()->editTriggers() == QAbstractItemView::NoEditTriggers);
        // click, pause, click: a click on the name of the item that is already selected renames it
        {
            FileView* v = p->view();
            QWidget* vp = v->viewport();
            auto nameAt = [&](const QString& path) {
                p->selectPath(path);
                waitFor([&] { return p->currentItemPath() == path; });
                v->setFocus();
                QApplication::processEvents();
                return v->nameRect(v->currentIndex().siblingAtColumn(0)).center();
            };
            const int wait = QApplication::doubleClickInterval() + 250;
            QPoint pt = nameAt(R + "/ren/summary.pdf");
            QTest::mouseClick(vp, Qt::LeftButton, Qt::NoModifier, pt);
            CHECK(p->slowRenamePending());
            CHECK(!editor());                       // not at once: a double-click could still follow
            QTest::qWait(wait);
            QLineEdit* se = editor();
            CHECK(se && se->selectedText() == "summary");
            if (se) QTest::keyClick(se, Qt::Key_Escape);
            QTest::qWait(50);
            // a click on an item that was not selected only selects it
            pt = nameAt(R + "/ren/summary.pdf");
            const QPersistentModelIndex sumIdx = v->currentIndex();
            p->selectPath(R + "/ren/icon.txt");
            waitFor([&] { return p->currentItemPath() == R + "/ren/icon.txt"; });
            QTest::mouseClick(vp, Qt::LeftButton, Qt::NoModifier, v->nameRect(QModelIndex(sumIdx).siblingAtColumn(0)).center());
            CHECK(!p->slowRenamePending());
            QTest::qWait(wait);
            CHECK(!editor());
            // with Ctrl (adding to the selection) it never renames
            pt = nameAt(R + "/ren/summary.pdf");
            QTest::mouseClick(vp, Qt::LeftButton, Qt::ControlModifier, pt);
            CHECK(!p->slowRenamePending());
            // a drag that starts on it is no rename either
            pt = nameAt(R + "/ren/summary.pdf");
            QTest::mousePress(vp, Qt::LeftButton, Qt::NoModifier, pt);
            QMouseEvent mv(QEvent::MouseMove, QPointF(pt + QPoint(0, 1) * (QApplication::startDragDistance() + 5)),
                           vp->mapToGlobal(QPointF(pt)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &mv);
            QTest::mouseRelease(vp, Qt::LeftButton, Qt::NoModifier, pt);
            CHECK(!p->slowRenamePending());
            QTest::qWait(wait);
            CHECK(!editor());
            // a double-click opens (here: the folder) and never renames
            pt = nameAt(R + "/ren/my.folder");
            QTest::mouseClick(vp, Qt::LeftButton, Qt::NoModifier, pt);
            QTest::mouseDClick(vp, Qt::LeftButton, Qt::NoModifier, pt);
            CHECK(!p->slowRenamePending());
            QTest::qWait(wait);
            CHECK(!editor());
            CHECK(waitFor([&] { return p->path() == R + "/ren/my.folder"; }));
            p->goUp();
            CHECK(waitFor([&] { return p->path() == R + "/ren" && p->stats().totFiles >= 2; }));
            // switched off in Preferences
            DisplayConfig off = DisplayConfig::load();
            off.renameOnClick = false;
            CHECK(DisplayConfig::save(off));
            pt = nameAt(R + "/ren/summary.pdf");
            QTest::mouseClick(vp, Qt::LeftButton, Qt::NoModifier, pt);
            QTest::qWait(wait);
            CHECK(!editor());
            off.renameOnClick = true;
            CHECK(DisplayConfig::save(off));
            CHECK(DisplayConfig::fromJson(off.toJson()).renameOnClick);
        }
        // with a name the command renames straight away (scripts)
        CommandRegistry::instance().find("file.rename")->run(l, {{"path", R + "/ren/icon.txt"}, {"name", "script.txt"}});
        CHECK(QFile::exists(R + "/ren/script.txt"));

        // a name that is taken: the old and the new file in a dialog; overwriting is asked twice
        {
            touch(R + "/ren/a.txt", "A-old");
            touch(R + "/ren/b.txt", "B-new");
            { QFile old(R + "/ren/a.txt"); if (old.open(QIODevice::ReadWrite)) old.setFileTime(QDateTime::currentDateTime().addDays(-3), QFileDevice::FileModificationTime); }
            // 1. in place: Enter on a taken name -> the dialog; Change Name -> the editor again, with the typed name
            bool shown = false, framesOk = false, datesOk = false;
            onDialog("renameConflictDialog", [&](QWidget* d) {
                shown = true;
                auto lbl = [d](const char* n) { return d->findChild<QLabel*>(n); };
                // a table: each value of the old file (left) beside the same value of the new file
                bool table = true;
                for (const char* row : {"Name", "Size", "Modified"}) {
                    QLabel* o = lbl(qPrintable(QStringLiteral("old") + row));
                    QLabel* n = lbl(qPrintable(QStringLiteral("new") + row));
                    table = table && o && n && o->geometry().center().y() == n->geometry().center().y()
                         && o->geometry().right() < n->x();
                }
                framesOk = table && lbl("oldName")->text() == "a.txt" && lbl("newName")->text() == "b.txt";
                framesOk = framesOk && !lbl("oldType") && !lbl("newType");   // no type row
                datesOk = lbl("oldModified") && lbl("newModified") && lbl("oldModified")->text().contains("older")
                       && lbl("newModified")->text().contains("newer");
                click(d, "renameChange");
            });
            QLineEdit* e = renameVia(R + "/ren/b.txt");
            CHECK(e != nullptr);
            if (e) {
                QTest::keyClicks(e, "a");
                QTest::keyClick(e, Qt::Key_Return);
            }
            CHECK(waitFor([&] { return shown; }));
            CHECK(framesOk && datesOk);
            CHECK(waitFor([&] { return editor() && editor()->text() == "a.txt"; }));   // nothing typed is lost
            if (QLineEdit* again = editor()) QTest::keyClick(again, Qt::Key_Escape);
            CHECK(waitFor([&] { return !editor(); }));
            CHECK(readAll(R + "/ren/a.txt") == "A-old" && readAll(R + "/ren/b.txt") == "B-new");
            // 2. Cancel keeps both
            onDialog("renameConflictDialog", [&](QWidget* d) { click(d, "renameCancel"); });
            CommandRegistry::instance().find("file.rename")->run(l, {{"path", R + "/ren/b.txt"}, {"name", "a.txt"}});
            CHECK(readAll(R + "/ren/a.txt") == "A-old" && QFile::exists(R + "/ren/b.txt"));
            // 3. Overwrite, then No at "Really overwrite?": nothing happens, the dialog stays
            bool asked = false, defaultNo = false;
            onDialog("renameConflictDialog", [&](QWidget* d) {
                onDialog("confirmOverwrite", [&, d](QWidget* box) {
                    auto* mb = qobject_cast<QMessageBox*>(box);
                    asked = mb && mb->text().contains("Really overwrite") && mb->text().contains("a.txt");
                    defaultNo = mb && mb->defaultButton() == mb->button(QMessageBox::No);
                    if (mb) mb->button(QMessageBox::No)->click();
                    QTimer::singleShot(50, d, [&, d] { click(d, "renameCancel"); });
                });
                click(d, "renameOverwrite");
            });
            CommandRegistry::instance().find("file.rename")->run(l, {{"path", R + "/ren/b.txt"}, {"name", "a.txt"}});
            CHECK(asked && defaultNo);
            CHECK(readAll(R + "/ren/a.txt") == "A-old" && QFile::exists(R + "/ren/b.txt"));
            // 4. Overwrite, Yes: b.txt is a.txt now, the old a.txt went to the trash
            onDialog("renameConflictDialog", [&](QWidget* d) {
                onDialog("confirmOverwrite", [](QWidget* box) {
                    if (auto* mb = qobject_cast<QMessageBox*>(box)) mb->button(QMessageBox::Yes)->click();
                });
                click(d, "renameOverwrite");
            });
            CommandRegistry::instance().find("file.rename")->run(l, {{"path", R + "/ren/b.txt"}, {"name", "a.txt"}});
            CHECK(readAll(R + "/ren/a.txt") == "B-new" && !QFile::exists(R + "/ren/b.txt"));
            // 5. a folder: no overwriting
            bool disabled = false;
            onDialog("renameConflictDialog", [&](QWidget* d) {
                auto* b = d->findChild<QPushButton*>("renameOverwrite");
                disabled = b && !b->isEnabled();
                click(d, "renameCancel");
            });
            CommandRegistry::instance().find("file.rename")->run(l, {{"path", R + "/ren/my.folder"}, {"name", "a.txt"}});
            CHECK(disabled && QFileInfo(R + "/ren/my.folder").isDir());
        }
        l->close();
    }

    // ------------------------------------------------------------ 6. Ctrl+C / Ctrl+X / Ctrl+V with files
    {
        touch(R + "/clip/src/c1.txt", "c1");
        touch(R + "/clip/src/c2.txt", "c2");
        touch(R + "/clip/src/sub/deep.txt", "deep");
        QDir().mkpath(R + "/clip/dst");
        Window* l = Window::openNew(R + "/clip/src");
        FilePane* p = l->source();
        CHECK(waitFor([&] { return p->stats().totFiles == 2; }));
        // the default keys
        auto keyOf = [&](const QString& key) {
            for (QAction* a : l->findChildren<QAction*>()) if (a->shortcut() == QKeySequence(key)) return a->text();
            return QString();
        };
        CHECK(keyOf("Ctrl+C") == "Copy Files" && keyOf("Ctrl+X") == "Cut Files" && keyOf("Ctrl+V") == "Paste Files");
        auto run = [&](const char* id, const QVariantMap& a = {}) { CommandRegistry::instance().find(id)->run(l, a); };

        // copy: file URLs, the paths as text, "copy" for Explorer / GNOME
        p->selectPath(R + "/clip/src/c1.txt");
        CHECK(waitFor([&] { return p->currentItemPath() == R + "/clip/src/c1.txt"; }));
        run("edit.copyFiles");
        const QMimeData* cm = QApplication::clipboard()->mimeData();
        CHECK(cm && cm->urls() == QList<QUrl>({QUrl::fromLocalFile(R + "/clip/src/c1.txt")}));
        CHECK(cm && cm->text() == QDir::toNativeSeparators(R + "/clip/src/c1.txt"));
        CHECK(cm && cm->data("x-special/gnome-copied-files").startsWith("copy\nfile://"));
        const QByteArray eff = cm ? cm->data("application/x-qt-windows-mime;value=\"Preferred DropEffect\"") : QByteArray();
        CHECK(eff.size() == 4 && qFromLittleEndian<quint32>(eff.constData()) == 1);
        FileClipboard::Content c = FileClipboard::current();
        CHECK(c.paths == QStringList({R + "/clip/src/c1.txt"}) && !c.cut);
        // paste twice into another folder: the second asks... here into the same folder = "c1 (2).txt"-style copy
        run("edit.paste", {{"dir", R + "/clip/dst"}});
        waitJobs();
        CHECK(readAll(R + "/clip/dst/c1.txt") == "c1" && QFile::exists(R + "/clip/src/c1.txt"));
        run("edit.paste");   // into the SOURCE folder it came from: a second copy beside it
        waitJobs();
        CHECK(QDir(R + "/clip/src").entryList({"c1*"}, QDir::Files).size() == 2);

        // cut: moved on paste, and the clipboard is emptied
        p->selectPath(R + "/clip/src/sub");
        CHECK(waitFor([&] { return p->currentItemPath() == R + "/clip/src/sub"; }));
        run("edit.cutFiles");
        c = FileClipboard::current();
        CHECK(c.cut && c.paths == QStringList({R + "/clip/src/sub"}));
        CHECK(QApplication::clipboard()->mimeData()->data("application/x-kde-cutselection") == "1");
        const int jobsBefore = int(JobQueue::instance().jobs().size());
        run("edit.paste");   // cut and pasted where it is: nothing happens
        CHECK(int(JobQueue::instance().jobs().size()) == jobsBefore);
        run("edit.paste", {{"dir", R + "/clip/dst"}});
        waitJobs();
        CHECK(readAll(R + "/clip/dst/sub/deep.txt") == "deep" && !QFile::exists(R + "/clip/src/sub"));
        CHECK(FileClipboard::current().paths.isEmpty());

        // what other programs put there
        {
            QMimeData explorer;   // Explorer: Ctrl+X
            explorer.setUrls({QUrl::fromLocalFile(R + "/clip/src/c2.txt")});
            QByteArray two(4, '\0');
            qToLittleEndian<quint32>(2, two.data());
            explorer.setData("application/x-qt-windows-mime;value=\"Preferred DropEffect\"", two);
            CHECK(FileClipboard::read(&explorer).cut);
            QMimeData gnome;      // Nautilus: Ctrl+X
            gnome.setUrls({QUrl::fromLocalFile(R + "/clip/src/c2.txt")});
            gnome.setData("x-special/gnome-copied-files", "cut\n" + QUrl::fromLocalFile(R + "/clip/src/c2.txt").toEncoded());
            CHECK(FileClipboard::read(&gnome).cut);
            QMimeData text;       // only a path as text
            text.setText(QDir::toNativeSeparators(R + "/clip/src/c2.txt"));
            CHECK(FileClipboard::read(&text).paths == QStringList({R + "/clip/src/c2.txt"}));
            QMimeData words;      // ordinary text is not a file
            words.setText("hello world");
            CHECK(FileClipboard::read(&words).paths.isEmpty());
            // our own archive drag data is never "cut"
            ArchiveMimeData arch({R + "/x.zip/a.txt"});
            QMimeData fake;
            fake.setData(ArchiveMimeData::kFormat, arch.data(ArchiveMimeData::kFormat));
            fake.setData("x-special/gnome-copied-files", "cut\nfile:///x");
            CHECK(!FileClipboard::read(&fake).cut);
        }
        // no files, but text or a picture: Paste writes it as a file (edit.pasteAsFile, Ctrl+Shift+V), no job;
        // a name in use gets " (2)"; FORMAT= and NAME=; selected, logged, undoable
        CHECK(keyOf("Ctrl+Shift+V") == "Paste Clipboard as File");
        QApplication::clipboard()->setText("just text");
        const int before = int(JobQueue::instance().jobs().size());
        const QString here = p->path();
        run("edit.paste");
        CHECK(int(JobQueue::instance().jobs().size()) == before);
        CHECK(readAll(here + "/Clipboard Text.txt") == "just text");
        CHECK(waitFor([&] { return p->currentItemPath() == here + "/Clipboard Text.txt"; }));
        CHECK(!FileLog::entries().isEmpty() && FileLog::entries().last().action == "pasteAsFile");
        CHECK(Undo::describe().contains("Clipboard Text.txt"));
        QImage shot(40, 30, QImage::Format_RGB32);
        shot.fill(Qt::red);
        QApplication::clipboard()->setImage(shot);
        run("edit.paste", {{"dir", R + "/clip/dst"}});
        run("edit.pasteAsFile", {{"dir", R + "/clip/dst"}});
        CHECK(QImage(R + "/clip/dst/Clipboard Image.png").size() == QSize(40, 30));
        CHECK(QImage(R + "/clip/dst/Clipboard Image (2).png").pixelColor(5, 5) == QColor(Qt::red));   // PNG: exact
        run("edit.pasteAsFile", {{"dir", R + "/clip/dst"}, {"format", "jpg"}, {"name", "Shot"}});
        CHECK(QImage(R + "/clip/dst/Shot.jpg").size() == QSize(40, 30));
        {   // the same through a command line: Clipboard PASTE passes TO=, FORMAT= and NAME= on
            QString id;
            QVariantMap args;
            CHECK(CommandRegistry::parseLine("Clipboard PASTE TO=\"" + R + "/clip/dst\" FORMAT=bmp NAME=Line", &id, &args));
            l->runCommand(id, args);
        }
        CHECK(QImage(R + "/clip/dst/Line.bmp").size() == QSize(40, 30));
        // nothing usable: a message, nothing written
        QApplication::clipboard()->clear();
        const int files = int(QDir(R + "/clip/dst").entryList(QDir::Files).size());
        run("edit.paste", {{"dir", R + "/clip/dst"}});
        run("edit.pasteAsFile", {{"dir", R + "/clip/dst"}});
        CHECK(int(QDir(R + "/clip/dst").entryList(QDir::Files).size()) == files);
        l->close();
    }

    return testResult(failures, "all drag&drop / role tests passed");
}
