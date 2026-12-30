// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Archives as folders: 7-Zip (7z.so / 7z.dll) and UnRAR (libunrar.so / UnRAR64.dll), chosen per extension.
// Test archives are made with the 7z program; the RAR ones come from tests/data/rar (RAR cannot be
// written with free tools). Parts whose library is missing are skipped.
#include "TestResult.h"
#include "../src/FolderSize.h"
#include "../src/Archive.h"
#include "../src/ArchiveMime.h"
#include "../src/JobQueue.h"
#include "../src/CommandRegistry.h"
#include "../src/DisplayConfig.h"
#include "../src/FilePane.h"
#include "../src/FileModel.h"
#include "../src/FileView.h"
#include "../src/Job.h"
#include "../src/PathBar.h"
#include "../src/PreviewPane.h"
#include "../src/PreferencesDialog.h"
#include "../src/RemoteModel.h"
#include "../src/Sftp.h"
#include "../src/Window.h"

#include <QTimeZone>
#include <QApplication>
#include <QComboBox>
#include <QTreeView>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QElapsedTimer>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <cstdio>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

static bool writeFile(const QString& path, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

static QByteArray readFile(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

static bool run(const QString& program, const QStringList& args, const QString& dir)
{
    QProcess p;
    p.setWorkingDirectory(dir);
    p.start(program, args);
    return p.waitForFinished(60000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

struct TestPrompter : Remote::Prompter {
    QString answer;
    int asked = 0;
    std::optional<QString> ask(const QString&, const QString&, bool) override
    {
        ++asked;
        if (answer.isNull()) return std::nullopt;
        return answer;
    }
    bool confirmHost(const QString&, const QString&, bool) override { return false; }
};

static QStringList names(const QList<Remote::Entry>& l)
{
    QStringList out;
    for (const auto& e : l) out << (e.isDir ? e.name + '/' : e.name);
    out.sort();
    return out;
}

static void settle(int ms = 50)
{
    QTest::qWait(ms);
    QCoreApplication::processEvents();
}

static bool waitFor(const std::function<bool()>& cond, int ms = 10000)
{
    QElapsedTimer t;
    t.start();
    while (!cond()) {
        if (t.elapsed() > ms) return false;
        QTest::qWait(20);
    }
    return true;
}

static void runJob(Job* job)
{
    job->run([](const QString&, const QString&) { return Job::Overwrite; });
}

int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    QApplication app(argc, argv);
    QApplication::setApplicationName("dirmaestro-archivetest");
    QStandardPaths::setTestModeEnabled(true);
    // Linux: the trash lives in the data folder, and moving to the trash fails while that folder is missing
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    auto prompter = std::make_shared<TestPrompter>();
    Remote::setPrompter(prompter);
    QTemporaryDir tmp;
    const QString root = tmp.path();
    QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/archives").removeRecursively();
    const QString dataDir = QStringLiteral(DIRMAESTRO_TEST_DATA) + "/rar";

    const Archive::Library sz = Archive::library("7zip");
    const Archive::Library ur = Archive::library("unrar");
    std::printf("7-Zip: %s %s %s\n", sz.available ? "yes" : "no", qPrintable(sz.version), qPrintable(sz.available ? sz.path : sz.error));
    std::printf("UnRAR: %s %s %s\n", ur.available ? "yes" : "no", qPrintable(ur.version), qPrintable(ur.available ? ur.path : ur.error));
    const QString sevenZip = QStandardPaths::findExecutable("7z").isEmpty() ? QStandardPaths::findExecutable("7zz")
                                                                            : QStandardPaths::findExecutable("7z");

    // the first item's index, -1 when there is none (a failed CHECK before it, not a crash)
    auto firstIndex = [](const QList<Archive::Item>& items) { return items.isEmpty() ? -1 : items.first().index; };

    // ------------------------------------------------------------ 1. paths and the extension map
    {
        CHECK(Vfs::parentOf("/a/b.zip/c") == "/a/b.zip");
        CHECK(Vfs::parentOf("/a") == "/");
        CHECK(Vfs::parentOf("C:/a") == "C:/");
        CHECK(Vfs::parentOf("/").isEmpty());
        CHECK(Vfs::fileName("/a/b.zip/c/") == "c");
        CHECK(Vfs::join("/a/b.zip", "x") == "/a/b.zip/x");
        CHECK(Archive::libraryIds() == QStringList({"7zip", "unrar"}));
        const auto def = Archive::defaultHandlers();
        CHECK(def.value("zip") == "7zip");
        CHECK(def.value("rar") == "unrar");
        CHECK(def.value("txt").isEmpty());
        CHECK(Archive::handlers() == def);
        CHECK(Archive::handlerFor("/x/readme.txt").isEmpty());
        // the map is cleaned up: case, dots and "*." go, unknown libraries are dropped
        Archive::setHandlers({{".ZIP", "7zip"}, {"*.Rar", "unrar"}, {"foo", "nonsense"}});
        const auto h = Archive::handlers();
        CHECK(h.size() == 2 && h.value("zip") == "7zip" && h.value("rar") == "unrar");
        Archive::setHandlers(def);
        CHECK(!Archive::split("/definitely/not/here.zip/x", nullptr, nullptr));
        CHECK(!Archive::split(root, nullptr, nullptr));
        std::printf("paths: ok\n");
    }

    // ------------------------------------------------------------ 2. 7-Zip: list, folders, extract
    const bool have7z = sz.available && !sevenZip.isEmpty();
    QString zip, sevenZ, tgz, pw7z;
    if (have7z) {
        const QString src = root + "/src";
        writeFile(src + "/top.txt", "top level\n");
        writeFile(src + "/docs/a.txt", QByteArray(5000, 'a'));
        writeFile(src + "/docs/deep/b.txt", "bee\n");
        writeFile(src + "/Ünïcode name.txt", "unicode\n");
        QDir().mkpath(src + "/empty");
        zip = root + "/test.zip";
        sevenZ = root + "/test.7z";
        tgz = root + "/test.tar.gz";
        pw7z = root + "/secret.7z";
        CHECK(run(sevenZip, {"a", "-tzip", zip, "."}, src));
        CHECK(run(sevenZip, {"a", "-t7z", sevenZ, "."}, src));
        CHECK(run(sevenZip, {"a", "-ttar", root + "/test.tar", "."}, src));
        CHECK(run(sevenZip, {"a", "-tgzip", tgz, root + "/test.tar"}, root));
        CHECK(run(sevenZip, {"a", "-t7z", "-psecretpw", "-mhe=on", pw7z, "."}, src));

        CHECK(Archive::handlerFor(zip) == "7zip");
        QString a, inner;
        CHECK(Archive::split(zip, &a, &inner) && a == zip && inner.isEmpty());
        CHECK(Archive::split(zip + "/docs/deep", &a, &inner) && a == zip && inner == "docs/deep");
        CHECK(Archive::isInside(zip + "/docs"));
        CHECK(Vfs::isVirtual(zip + "/docs"));

        for (const QString& arc : {zip, sevenZ, tgz}) {
            QList<Remote::Entry> l;
            QString err;
            CHECK(Archive::list(arc, "", &l, &err));
            CHECK(names(l) == QStringList({"docs/", "empty/", "top.txt", "Ünïcode name.txt"}));
            if (names(l) != QStringList({"docs/", "empty/", "top.txt", "Ünïcode name.txt"}))
                std::printf("  %s: %s (%s)\n", qPrintable(arc), qPrintable(names(l).join(", ")), qPrintable(err));
            CHECK(Archive::list(arc, "docs", &l, &err));
            CHECK(names(l) == QStringList({"a.txt", "deep/"}));
            for (const auto& e : l) if (e.name == "a.txt") { CHECK(e.size == 5000); CHECK(e.modified.isValid()); }
            CHECK(Archive::list(arc, "docs/deep/", &l, &err) && names(l) == QStringList({"b.txt"}));
            CHECK(!Archive::list(arc, "docs/a.txt", &l, &err) && !err.isEmpty());
            CHECK(!Archive::list(arc, "nope", &l, &err));

            QList<Archive::Item> items;
            CHECK(Archive::items(arc, "docs", &items, &err));
            QStringList paths;
            for (const auto& it : items) paths << it.path;
            CHECK(paths == QStringList({"docs", "docs/a.txt", "docs/deep", "docs/deep/b.txt"}));
            // Get Folder Size inside the archive: a.txt (5000) + b.txt (4), one folder below docs
            const FolderSize::Result fsz = FolderSize::compute(arc + "/docs");
            CHECK(fsz.ok() && fsz.bytes == 5004 && fsz.files == 2 && fsz.dirs == 1);
            CHECK(!FolderSize::compute(arc + "/nope").ok());
            QHash<int, QString> targets;
            const QString out = root + "/out-" + QFileInfo(arc).fileName();
            for (const auto& it : items) targets.insert(it.index < 0 ? -1 - int(targets.size()) : it.index, out + '/' + it.path);
            qint64 bytes = 0;
            const QStringList errors = Archive::extract(arc, targets, [&](qint64 n) { bytes += n; return true; });
            CHECK(errors.isEmpty());
            if (!errors.isEmpty()) std::printf("  %s\n", qPrintable(errors.join("; ")));
            CHECK(readFile(out + "/docs/a.txt") == QByteArray(5000, 'a'));
            CHECK(readFile(out + "/docs/deep/b.txt") == "bee\n");
            CHECK(bytes >= 5004);
            CHECK(QFileInfo(out + "/docs/a.txt").lastModified().secsTo(QFileInfo(src + "/docs/a.txt").lastModified()) < 3);
        }
        // the gzip'd tar is shown as the tar's content, and unpacked once into the cache
        const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/archives";
        CHECK(QDir(cacheDir).entryList({"*.tar"}).size() == 1);
        Archive::forget(tgz);   // and removed with the index
        CHECK(QDir(cacheDir).entryList({"*.tar"}).isEmpty());

        // cancelling leaves no half file
        {
            QList<Archive::Item> items;
            QString err;
            Archive::items(zip, "docs/a.txt", &items, &err);
            CHECK(items.size() == 1);
            const QString target = root + "/cancel/a.txt";
            const QStringList errors = Archive::extract(zip, {{firstIndex(items), target}}, [](qint64) { return false; });
            CHECK(!errors.isEmpty());
            CHECK(!QFile::exists(target));
        }

        // password: asked once, cached; wrong password and cancel give errors
        {
            QList<Remote::Entry> l;
            QString err;
            prompter->answer = QString();   // cancel
            prompter->asked = 0;
            CHECK(!Archive::list(pw7z, "", &l, &err));
            CHECK(prompter->asked == 1);
            prompter->answer = "wrong";
            CHECK(!Archive::list(pw7z, "", &l, &err));
            CHECK(err.contains("password", Qt::CaseInsensitive));
            prompter->answer = "secretpw";
            prompter->asked = 0;
            CHECK(Archive::list(pw7z, "", &l, &err));
            CHECK(names(l).contains("top.txt"));
            QList<Archive::Item> items;
            Archive::items(pw7z, "top.txt", &items, &err);
            CHECK(items.size() == 1);
            const QStringList errors = Archive::extract(pw7z, {{firstIndex(items), root + "/pw/top.txt"}}, {});
            CHECK(errors.isEmpty());
            CHECK(readFile(root + "/pw/top.txt") == "top level\n");
            CHECK(prompter->asked == 1);   // listing and extracting share it
        }

        // a changed archive is read again
        {
            QList<Remote::Entry> l;
            QString err;
            writeFile(src + "/added.txt", "new\n");
            QTest::qWait(1100);
            CHECK(run(sevenZip, {"a", "-tzip", zip, "added.txt"}, src));
            CHECK(Archive::list(zip, "", &l, &err) && names(l).contains("added.txt"));
        }
        // extensions not in the map are ordinary files
        {
            Archive::setHandlers({{"7z", "7zip"}});
            CHECK(Archive::handlerFor(zip).isEmpty());
            CHECK(!Archive::isInside(zip + "/docs"));
            QList<Remote::Entry> l;
            QString err;
            CHECK(!Archive::list(zip, "", &l, &err) && err.contains("Preferences"));
            Archive::setHandlers(Archive::defaultHandlers());
            CHECK(Archive::isInside(zip + "/docs"));
        }
        std::printf("7-Zip: ok\n");
    } else {
        std::printf("7-Zip: skipped (%s)\n", sevenZip.isEmpty() ? "no 7z program" : qPrintable(sz.error));
    }

    // ------------------------------------------------------------ 3. RAR through UnRAR, through 7-Zip, per extension
    const QString rarDir = root + "/rar";
    QDir().mkpath(rarDir);
    for (const QString& f : QDir(dataDir).entryList({"*.rar"})) QFile::copy(dataDir + '/' + f, rarDir + '/' + f);
    // the test archives are files in tests/data/rar: missing ones (not committed) fail here, by name
    for (const char* f : {"rar5-crc.rar", "rar3-subdirs.rar", "rar5-psw.rar", "rar5-hpsw.rar"})
        if (!QFile::exists(rarDir + '/' + QLatin1String(f))) { std::printf("missing test archive: tests/data/rar/%s\n", f); ++failures; }
    auto checkRar = [&](const QString& library) {
        Archive::setHandlers({{"rar", library}});
        Archive::forgetPasswords();
        CHECK(Archive::handlerFor(rarDir + "/rar5-crc.rar") == library);
        QList<Remote::Entry> l;
        QString err;
        CHECK(Archive::list(rarDir + "/rar5-crc.rar", "", &l, &err));
        CHECK(names(l) == QStringList({"stest1.txt", "stest2.txt"}));
        for (const auto& e : l) {
            CHECK(e.size == 2048);
            CHECK(e.modified == QDateTime(QDate(2011, 6, 12), QTime(9, 53, 33), QTimeZone::UTC));
        }
        CHECK(Archive::list(rarDir + "/rar3-subdirs.rar", "sub", &l, &err));
        CHECK(names(l) == QStringList({"dir1/", "dir2/", "empty/", "with space/", QString::fromUtf8("üȵĩöḋè/")}));
        QList<Archive::Item> items;
        CHECK(Archive::items(rarDir + "/rar3-subdirs.rar", "sub", &items, &err));
        QHash<int, QString> targets;
        const QString out = root + "/rar-out-" + library;
        for (const auto& it : items) targets.insert(it.index, out + '/' + it.path);
        qint64 bytes = 0;
        QStringList errors = Archive::extract(rarDir + "/rar3-subdirs.rar", targets, [&](qint64 n) { bytes += n; return true; });
        CHECK(errors.isEmpty());
        if (!errors.isEmpty()) std::printf("  %s\n", qPrintable(errors.join("; ")));
        CHECK(QFileInfo(out + "/sub/with space/long fn.txt").isFile());
        CHECK(QFileInfo(out + QString::fromUtf8("/sub/üȵĩöḋè/file.txt")).isFile());
        CHECK(QFileInfo(out + "/sub/empty").isDir());
        CHECK(readFile(out + "/sub/dir1/file1.txt").size() == 6);
        CHECK(bytes >= 6 + 8 + 5 + 6);

        // only one file out of the middle
        CHECK(Archive::items(rarDir + "/rar5-crc.rar", "stest2.txt", &items, &err) && items.size() == 1);
        errors = Archive::extract(rarDir + "/rar5-crc.rar", {{firstIndex(items), out + "/only2.txt"}}, {});
        CHECK(errors.isEmpty());
        CHECK(readFile(out + "/only2.txt").size() == 2048);
        CHECK(!QFile::exists(out + "/stest1.txt"));

        // encrypted data: listing needs no password, extracting asks once
        Archive::forget(rarDir + "/rar5-psw.rar");
        prompter->asked = 0;
        prompter->answer = "password";
        CHECK(Archive::list(rarDir + "/rar5-psw.rar", "", &l, &err) && names(l) == QStringList({"stest1.txt", "stest2.txt"}));
        CHECK(prompter->asked == 0);
        CHECK(Archive::items(rarDir + "/rar5-psw.rar", "stest1.txt", &items, &err) && items.size() == 1);
        errors = Archive::extract(rarDir + "/rar5-psw.rar", {{firstIndex(items), out + "/psw1.txt"}}, {});
        if (library == "7zip" && errors.join(' ').contains("unsupported compression method")) {
            // Linux distributions ship RAR decompression for 7-Zip separately (7zip-rar)
            std::printf("  7-Zip here has no RAR codec, skipping compressed RAR data\n");
        } else {
            CHECK(errors.isEmpty());
            if (!errors.isEmpty()) std::printf("  %s\n", qPrintable(errors.join("; ")));
            CHECK(readFile(out + "/psw1.txt").size() == 2048);
            CHECK(prompter->asked == 1);
        }

        // encrypted names: listing asks; a wrong password fails and is forgotten
        prompter->answer = "nope";
        prompter->asked = 0;
        CHECK(!Archive::list(rarDir + "/rar5-hpsw.rar", "", &l, &err));
        CHECK(prompter->asked >= 1);
        prompter->answer = "password";
        CHECK(Archive::list(rarDir + "/rar5-hpsw.rar", "", &l, &err));
        CHECK(names(l) == QStringList({"stest1.txt", "stest2.txt"}));
        Archive::forget(rarDir + "/rar5-hpsw.rar");
    };
    if (ur.available) {
        checkRar("unrar");
        std::printf("RAR via UnRAR: ok\n");
    } else {
        std::printf("RAR via UnRAR: skipped (%s)\n", qPrintable(ur.error));
    }
    if (sz.available) {
        checkRar("7zip");
        std::printf("RAR via 7-Zip: ok\n");
    }
    // a missing UnRAR falls back to 7-Zip; a missing 7-Zip has no fallback
    {
        Archive::setHandlers({{"rar", "unrar"}, {"zip", "7zip"}});
        Archive::setLibraryPath("unrar", root + "/no-such-unrar.so");
        CHECK(!Archive::library("unrar").available);
        CHECK(Archive::library("unrar").error.contains("no-such-unrar"));
        CHECK(Archive::handlerFor(rarDir + "/rar5-crc.rar") == (sz.available ? "7zip" : ""));
        Archive::setLibraryPath("7zip", root + "/no-such-7z.so");
        CHECK(!Archive::library("7zip").available);
        CHECK(Archive::handlerFor(rarDir + "/rar5-crc.rar").isEmpty());
        CHECK(!Archive::available());
        Archive::setLibraryPath("7zip", "");
        Archive::setLibraryPath("unrar", "");
        CHECK(Archive::library("7zip").available == sz.available);
        CHECK(Archive::library("unrar").available == ur.available);
        Archive::setHandlers(Archive::defaultHandlers());
        std::printf("fallback: ok\n");
    }


    // ------------------------------------------------------------ 4. a pane inside an archive
    if (have7z) {
        Archive::setHandlers(Archive::defaultHandlers());
        FilePane pane(root);
        pane.resize(700, 400);
        pane.show();
        QSignalSpy loaded(&pane, &FilePane::remoteLoaded);
        pane.goTo(zip);
        CHECK(pane.isRemote() && pane.isArchive() && !pane.isServer());
        CHECK(pane.path() == zip);
        CHECK(loaded.wait(10000));
        CHECK(pane.remoteError().isEmpty());
        const auto* proxy = pane.view()->model();
        const QModelIndex rootIdx = pane.view()->rootIndex();
        CHECK(proxy->rowCount(rootIdx) == 5);   // docs, empty, top.txt, Ünïcode name.txt, added.txt
        CHECK(pane.isFolder(zip + "/docs") && !pane.isFolder(zip + "/top.txt"));
        CHECK(pane.pathBar()->segments(pane.path()).last().label == "test.zip");
        // stats
        const FilePane::Stats st = pane.stats();
        CHECK(st.totDirs == 2 && st.totFiles == 3);
        {   // read again (F5): the focused item stays; nothing changed, so no readAgain
            QSignalSpy again(&pane, &FilePane::readAgain);
            pane.selectPath(zip + "/top.txt");
            CHECK(pane.currentItemPath() == zip + "/top.txt");
            pane.refresh();
            CHECK(loaded.wait(10000) && again.isEmpty());
            CHECK(pane.currentItemPath() == zip + "/top.txt" && pane.selectedPaths() == QStringList{zip + "/top.txt"});
            // up and into the folder again: read anew (the preview reads its file again)
            pane.goTo(zip + "/docs");
            CHECK(loaded.wait(10000) && again.size() == 1);
            pane.goUp();
            CHECK(loaded.wait(10000) && again.size() == 2 && pane.path() == zip);
        }
        // into a folder of the archive, and back up
        int docsRow = -1;
        for (int r = 0; r < proxy->rowCount(rootIdx); ++r)
            if (proxy->index(r, 0, rootIdx).data().toString() == "docs") docsRow = r;
        CHECK(docsRow >= 0);
        pane.view()->setCurrentIndex(proxy->index(docsRow, 0, rootIdx));
        CHECK(pane.currentIsDir());
        pane.openCurrent();
        CHECK(pane.path() == zip + "/docs");
        CHECK(loaded.wait(10000));
        CHECK(pane.view()->model()->rowCount(pane.view()->rootIndex()) == 2);
        // the path field takes paths inside archives
        pane.editPath();
        auto* edit = pane.findChild<QLineEdit*>("pathEdit");
        edit->setText(QDir::toNativeSeparators(zip + "/docs/deep"));
        QTest::keyClick(edit, Qt::Key_Return);
        CHECK(pane.path() == zip + "/docs/deep");
        CHECK(loaded.wait(10000));
        CHECK(pane.view()->model()->rowCount(pane.view()->rootIndex()) == 1);
        // up inside the archive (read like a server folder): the folder left is the selected item
        pane.goUp();
        CHECK(pane.path() == zip + "/docs");
        CHECK(loaded.wait(10000));
        CHECK(waitFor([&] { return pane.currentItemPath() == zip + "/docs/deep"; }));
        CHECK(pane.view()->selectionModel()->selectedRows().size() == 1);
        pane.goUp();
        CHECK(pane.path() == zip);
        CHECK(loaded.wait(10000));
        CHECK(waitFor([&] { return pane.currentItemPath() == zip + "/docs"; }));
        // out of the archive: the local folder, with the archive as current item
        pane.goUp();
        CHECK(!pane.isRemote() && pane.path() == root);
        CHECK(waitFor([&] { return pane.currentItemPath() == zip; }));
        // a double-click / Enter on an archive file opens it like a folder
        pane.openCurrent();
        CHECK(pane.isArchive() && pane.path() == zip);
        CHECK(loaded.wait(10000));
        // a folder that is not in the archive: error banner
        pane.goTo(zip + "/nope");
        CHECK(!pane.isArchive() || loaded.wait(10000));
        // a password-protected archive in a pane asks once
        Archive::forgetPasswords();
        prompter->answer = "secretpw";
        prompter->asked = 0;
        pane.goTo(pw7z);
        CHECK(loaded.wait(10000));
        CHECK(pane.remoteError().isEmpty());
        CHECK(prompter->asked == 1);
        // the folder menu of the path bar lists folders inside the archive
        QSignalSpy menus(pane.pathBar(), &PathBar::menuShown);
        pane.pathBar()->openFolderMenu(zip, pane.pathBar());
        CHECK(menus.wait(5000));
        if (!menus.isEmpty()) {
            auto* m = menus.first().first().value<QMenu*>();
            QStringList texts;
            for (QAction* a : m->actions()) texts << a->text();
            CHECK(texts == QStringList({"docs", "empty"}));
            for (QAction* a : m->actions()) if (a->text() == "docs") CHECK(a->data().toString() == zip + "/docs");
            m->close();
        }
        // RAR in a pane (by the library its extension names)
        if (ur.available) {
            Archive::setHandlers({{"rar", "unrar"}});
            pane.goTo(rarDir + "/rar3-subdirs.rar/sub");
            CHECK(loaded.wait(10000));
            CHECK(pane.remoteError().isEmpty());
            CHECK(pane.view()->model()->rowCount(pane.view()->rootIndex()) == 5);
            Archive::setHandlers(Archive::defaultHandlers());
        }
        std::printf("pane: ok\n");
    }

    // ------------------------------------------------------------ 4b. dragging items out of an archive
    if (have7z) {
        Archive::setHandlers(Archive::defaultHandlers());
        const QString dropDir = root + "/dragged";
        QDir().mkpath(dropDir);
        FilePane from(root);
        from.resize(600, 400);
        from.show();
        QSignalSpy loaded(&from, &FilePane::remoteLoaded);
        from.goTo(zip);
        CHECK(loaded.wait(10000));
        QAbstractItemModel* m = from.view()->model();
        const QModelIndex r = from.view()->rootIndex();
        QModelIndexList pick;
        for (int i = 0; i < m->rowCount(r); ++i) {
            const QString n = m->index(i, 0, r).data().toString();
            if (n == "docs" || n == "top.txt") pick << m->index(i, 0, r);
        }
        CHECK(pick.size() == 2);
        CHECK(m->supportedDragActions() == Qt::CopyAction);   // never "move" out of an archive
        {   // what a drag carries: the paths for our panes, files only when another program asks
            std::unique_ptr<QMimeData> mime(m->mimeData(pick));
            auto* am = qobject_cast<ArchiveMimeData*>(mime.get());
            CHECK(am != nullptr);
            CHECK(mime->hasFormat(ArchiveMimeData::kFormat) && mime->hasUrls());
            QStringList want = {zip + "/docs", zip + "/top.txt"};
            QStringList got = FileView::localPaths(mime.get());
            got.sort();
            CHECK(got == want);
            CHECK(am && !am->extracted());   // our own panes never unpack to a temp folder
            // the paths also reach another Directory Maestro process (raw bytes only)
            QMimeData copy;
            copy.setData(ArchiveMimeData::kFormat, mime->data(ArchiveMimeData::kFormat));
            got = FileView::localPaths(&copy);
            got.sort();
            CHECK(got == want);
            QMimeData bogus;   // a path outside any archive is not accepted through that format
            bogus.setData(ArchiveMimeData::kFormat, QFile::encodeName(root + "/x.txt"));
            CHECK(ArchiveMimeData::pathsIn(&bogus).isEmpty());
            // Explorer / the desktop: real files, unpacked once
            const QList<QUrl> urls = mime->urls();
            CHECK(am && am->extracted() && am->errors().isEmpty());
            CHECK(urls.size() == 2);
            QStringList files;
            for (const QUrl& u : urls) {
                CHECK(u.isLocalFile());
                CHECK(u.toLocalFile().startsWith(Archive::tempRoot() + '/'));
                files << QFileInfo(u.toLocalFile()).fileName();
            }
            files.sort();
            CHECK(files == QStringList({"docs", "top.txt"}));
            for (const QUrl& u : urls) {
                const QString f = u.toLocalFile();
                if (f.endsWith("top.txt")) CHECK(readFile(f) == "top level\n");
                else CHECK(QFileInfo(f).isDir() && QFileInfo::exists(f + "/deep"));
            }
            const QByteArray raw = mime->data("text/uri-list");   // what a native drop target reads
            CHECK(raw.count("file://") == 2);
            CHECK(mime->urls() == urls);   // no second extraction
        }
        {   // dropped onto another pane: a copy job out of the archive
            FilePane to(dropDir);
            to.resize(600, 400);
            to.show();
            settle(200);
            std::unique_ptr<QMimeData> mime(m->mimeData(pick));
            QWidget* vp = to.view()->viewport();
            const QPoint pos(40, vp->height() - 8);
            const Qt::DropActions acts = m->supportedDragActions();
            QDragEnterEvent enter(dragPos(pos), acts, mime.get(), Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &enter);
            CHECK(enter.isAccepted());
            QDragMoveEvent move(dragPos(pos), acts, mime.get(), Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(vp, &move);
            CHECK(move.isAccepted() && move.dropAction() == Qt::CopyAction);
            QDropEvent d(QPointF(pos), acts, mime.get(), Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &d);
            CHECK(d.isAccepted());
            CHECK(waitFor([] { return !JobQueue::instance().hasActiveJobs(); }, 20000));
            settle(100);
            CHECK(readFile(dropDir + "/top.txt") == "top level\n");
            CHECK(QFileInfo(dropDir + "/docs/deep").isDir());
            CHECK(!qobject_cast<ArchiveMimeData*>(mime.get())->extracted());
            CHECK(QFileInfo::exists(zip));   // nothing was taken out of the archive
        }
        QDir(Archive::tempRoot()).removeRecursively();
        std::printf("drag out: ok\n");
    }

    // ------------------------------------------------------------ 4c. programs on items inside an archive
    if (have7z) {
        // the helper: files and folders, two items with the same name, a path outside any archive
        QString folder;
        QStringList errors;
        const QStringList got = Archive::unpack({zip + "/top.txt", zip + "/docs", sevenZ + "/top.txt", root + "/x.txt"},
                                                &folder, &errors);
        CHECK(got.size() == 4 && folder.startsWith(Archive::tempRoot() + '/'));
        CHECK(got.value(0) == folder + "/top.txt" && readFile(got.value(0)) == "top level\n");
        CHECK(got.value(1) == folder + "/docs" && readFile(got.value(1) + "/deep/b.txt") == "bee\n");
        CHECK(got.value(2) == folder + "/2/top.txt" && readFile(got.value(2)) == "top level\n");
        CHECK(got.value(3).isEmpty() && errors.size() == 1);

        // the preview: a file is unpacked, read and its copy removed again; a folder is counted from the listing
        QDir(Archive::tempRoot()).removeRecursively();
        PreviewPane::Content pc = PreviewPane::load(zip + "/top.txt");
        CHECK(pc.kind == "text" && pc.text == "top level\n");
        CHECK(QDir(Archive::tempRoot()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).isEmpty());
        pc = PreviewPane::load(zip + "/docs");
        CHECK(pc.kind == "folder" && pc.text.startsWith("1 folder") && pc.text.contains(", 1 file"));
        pc = PreviewPane::load(zip + "/nothing.txt");
        CHECK(pc.kind == "error");

        // a program line run on a selection inside an archive gets unpacked copies, and runs in their folder
        CommandRegistry::instance().registerBuiltins();
        Window* l = Window::openNew(zip);
        FilePane* p = l->source();
        CHECK(p && p->isArchive());
        QTreeView* v = p->view();
        CHECK(waitFor([&] { return v->model()->rowCount(v->rootIndex()) >= 4; }));
        settle();
        v->selectionModel()->clearSelection();
        for (int i = 0; i < v->model()->rowCount(v->rootIndex()); ++i) {
            const QModelIndex ix = v->model()->index(i, 0, v->rootIndex());
            if (ix.data().toString() == "top.txt" || ix.data().toString() == "docs")
                v->selectionModel()->select(ix, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        }
#ifdef Q_OS_WIN
        const QString prog = "cmd";
#else
        const QString prog = "sh";
#endif
        QStringList gotArgs;
        QString gotDir;
        int runs = 0;
        CommandRegistry::setExternalHook([&](const QString&, const QStringList& a, const QString& d) { gotArgs = a; gotDir = d; ++runs; });
        l->runCommand(prog + " {F!} {D!}", {});
        CHECK(runs == 1 && gotArgs.size() == 2);
        const QString file = QDir::fromNativeSeparators(gotArgs.value(0)), dir = QDir::fromNativeSeparators(gotArgs.value(1));
        CHECK(file.startsWith(Archive::tempRoot() + '/') && file.endsWith("/top.txt") && readFile(file) == "top level\n");
        CHECK(dir == QFileInfo(file).path() + "/docs" && readFile(dir + "/a.txt").size() == 5000);
        CHECK(QDir(gotDir) == QDir(QFileInfo(file).path()));
        CHECK(QFileInfo::exists(zip));   // the archive itself is untouched
        // only what the codes stand for is unpacked
        l->runCommand(prog + " {f!}", {});
        CHECK(runs == 2 && gotArgs.size() == 1 && !QFileInfo::exists(QFileInfo(QDir::fromNativeSeparators(gotArgs.value(0))).path() + "/docs"));
        // commands of Directory Maestro itself get the paths in the archive (a copy job reads them from there)
        QApplication::clipboard()->clear();
        l->runCommand("edit.copyPath", {{"paths", "{f!}"}});
        CHECK(QDir::fromNativeSeparators(QApplication::clipboard()->text().trimmed()) == zip + "/top.txt");
        CommandRegistry::setExternalHook({});
        l->close();
        settle();
        QDir(Archive::tempRoot()).removeRecursively();
        std::printf("programs on archive items: ok\n");
    }

    // ------------------------------------------------------------ 5. copying out (jobs)
    if (have7z) {
        const QString dest = root + "/dest";
        QDir().mkpath(dest);
        // a folder and a file out of a zip
        Job copy(Job::Copy, {zip + "/docs", zip + "/top.txt"}, dest);
        runJob(&copy);
        CHECK(copy.state() == Job::Done);
        if (!copy.errors().isEmpty()) std::printf("  %s\n", qPrintable(copy.errors().join("; ")));
        CHECK(readFile(dest + "/docs/a.txt") == QByteArray(5000, 'a'));
        CHECK(readFile(dest + "/docs/deep/b.txt") == "bee\n");
        CHECK(readFile(dest + "/top.txt") == "top level\n");
        CHECK(copy.total() == 5000 + 4 + 10);
        CHECK(copy.done() == copy.total());
        // again: conflicts are asked per file; Skip leaves the old file
        writeFile(dest + "/top.txt", "changed");
        Job skip(Job::Copy, {zip + "/top.txt"}, dest);
        int asked = 0;
        skip.run([&](const QString& src, const QString& dst) {
            ++asked;
            CHECK(src == zip + "/top.txt" && dst == dest + "/top.txt");
            return Job::Skip;
        });
        CHECK(asked == 1 && readFile(dest + "/top.txt") == "changed");
        // keep both: the copy gets another name
        Job both(Job::Copy, {zip + "/top.txt"}, dest);
        both.run([](const QString&, const QString&) { return Job::KeepBoth; });
        CHECK(readFile(dest + "/top (copy).txt") == "top level\n");
        // "move" out of an archive copies; the archive keeps it
        Job move(Job::Move, {zip + "/empty"}, dest);
        runJob(&move);
        CHECK(move.state() == Job::Done && QFileInfo(dest + "/empty").isDir());
        QList<Remote::Entry> l;
        QString err;
        CHECK(Archive::list(zip, "", &l, &err) && names(l).contains("empty/"));
        // read-only: nothing goes in, nothing is deleted
        Job in(Job::Copy, {dest + "/top.txt"}, zip + "/docs");
        runJob(&in);
        CHECK(in.state() == Job::Failed && in.errors().join(' ').contains("read-only"));
        Job del(Job::Delete, {zip + "/top.txt"}, {}, false);
        runJob(&del);
        CHECK(del.state() == Job::Failed);
        CHECK(Archive::list(zip, "", &l, &err) && names(l).contains("top.txt"));
        // the archive file itself is an ordinary file for jobs
        Job whole(Job::Copy, {zip}, dest);
        runJob(&whole);
        CHECK(whole.state() == Job::Done && QFileInfo(dest + "/test.zip").size() == QFileInfo(zip).size());
        std::printf("jobs: ok\n");
    }
    if (ur.available) {
        Archive::setHandlers({{"rar", "unrar"}});
        const QString dest = root + "/dest-rar";
        QDir().mkpath(dest);
        Job copy(Job::Copy, {rarDir + "/rar3-subdirs.rar/sub"}, dest);
        runJob(&copy);
        CHECK(copy.state() == Job::Done);
        if (!copy.errors().isEmpty()) std::printf("  %s\n", qPrintable(copy.errors().join("; ")));
        CHECK(QFileInfo(dest + "/sub/with space/long fn.txt").isFile());
        CHECK(QFileInfo(dest + "/sub/empty").isDir());
        CHECK(copy.done() == copy.total() && copy.total() == 6 + 8 + 5 + 6);
        Archive::setHandlers(Archive::defaultHandlers());
        std::printf("jobs (RAR): ok\n");
    }

    // ------------------------------------------------------------ 6. Preferences > Archives and the config
    {
        DisplayConfig c = DisplayConfig::defaults();
        CHECK(c.archiveHandlers == Archive::defaultHandlers());
        c.archiveHandlers = {{"zip", "7zip"}, {"rar", "7zip"}, {"cbz", "7zip"}};
        c.unrarLibrary = "/opt/x/libunrar.so";
        const DisplayConfig back = DisplayConfig::fromJson(c.toJson());
        CHECK(back == c);
        CHECK(back.archiveHandlers.size() == 3 && back.unrarLibrary == "/opt/x/libunrar.so");
        CHECK(DisplayConfig::fromJson(QJsonObject()).archiveHandlers == Archive::defaultHandlers());

        PreferencesDialog dlg;
        dlg.showPage("archives");
        CHECK(dlg.currentPage() == "archives");
        auto* table = dlg.findChild<QTableWidget*>("archiveTable");
        CHECK(table && table->rowCount() == Archive::defaultHandlers().size());
        // rar -> 7-Zip, a new extension, one removed
        for (int r = 0; r < table->rowCount(); ++r) {
            if (table->item(r, 0)->text() == "rar")
                qobject_cast<QComboBox*>(table->cellWidget(r, 1))->setCurrentIndex(0);   // 7-Zip
        }
        dlg.findChild<QPushButton*>("archiveAdd")->click();
        table->item(table->rowCount() - 1, 0)->setText(".CBZ");
        for (int r = 0; r < table->rowCount(); ++r)
            if (table->item(r, 0)->text() == "iso") { table->selectRow(r); break; }
        dlg.findChild<QPushButton*>("archiveRemove")->click();
        const DisplayConfig d = dlg.currentDisplay();
        CHECK(d.archiveHandlers.value("rar") == "7zip");
        CHECK(d.archiveHandlers.value("cbz") == "7zip");
        CHECK(!d.archiveHandlers.contains("iso"));
        CHECK(d.archiveHandlers.value("zip") == "7zip");
        // status of the libraries
        auto* st = dlg.findChild<QLabel*>("archiveStatus7zip");
        CHECK(st && st->text().contains(sz.available ? "Loaded" : "Not available"));
        // the search finds the page
        auto* search = dlg.findChild<QLineEdit*>("prefSearch");
        if (search) {
            search->setText("unrar");
            CHECK(dlg.currentPage() == "archives");
        }
        // applying hands the map to the archive layer
        dlg.findChild<QLineEdit*>("archiveLibunrar")->setText(QString());
        CHECK(dlg.apply());
        CHECK(Archive::handlers().value("rar") == "7zip");
        CHECK(!Archive::handlers().contains("iso"));
        CHECK(DisplayConfig::load().archiveHandlers.value("cbz") == "7zip");
        dlg.findChild<QPushButton*>("archiveDefaults")->click();
        CHECK(dlg.apply());
        CHECK(Archive::handlers() == Archive::defaultHandlers());
        std::printf("preferences: ok\n");
    }

    return testResult(failures, "all archive checks passed");
}
