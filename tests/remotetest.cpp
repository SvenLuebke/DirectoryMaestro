// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Remote folders (sftp://) against a private OpenSSH server on 127.0.0.1 with its own host key,
// user keys and known_hosts. Skipped (passes) when sshd / ssh-keygen / libssh are not there.
#include "TestResult.h"
#include "../src/FolderSize.h"
#include "../src/CommandRegistry.h"
#include "../src/FilePane.h"
#include "../src/FileView.h"
#include "../src/FileModel.h"
#include "../src/Job.h"
#include "../src/JobQueue.h"
#include "../src/PathBar.h"
#include "../src/PreviewPane.h"
#include "../src/DisplayConfig.h"
#include "../src/RemoteModel.h"
#include "../src/Sftp.h"
#include "../src/SftpUi.h"
#include "../src/Secrets.h"
#include <QCheckBox>
#include <QComboBox>
#include <QMenu>
#include <QMap>
#include "../src/ToolbarBuilder.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSpinBox>
#include <QMimeData>
#include <QProcess>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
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

static bool run(const QString& program, const QStringList& args)
{
    QProcess p;
    p.start(program, args);
    return p.waitForFinished(30000) && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// Answers like a person would; counts what it was asked.
struct MemorySecrets : Secrets::Backend {
    QMap<QString, QString> items;
    bool store(const QString& k, const QString& s) override { items[k] = s; return true; }
    std::optional<QString> load(const QString& k) override
    { return items.contains(k) ? std::optional<QString>(items.value(k)) : std::nullopt; }
    bool remove(const QString& k) override { items.remove(k); return true; }
};

struct TestPrompter : Remote::Prompter {
    bool trust = true;
    QString answer;               // password / passphrase
    int asked = 0, hostAsked = 0, changedSeen = 0;
    std::optional<QString> ask(const QString&, const QString&, bool) override
    {
        ++asked;
        if (answer.isNull()) return std::nullopt;
        return answer;
    }
    bool confirmHost(const QString&, const QString& fp, bool changed) override
    {
        ++hostAsked;
        if (changed) ++changedSeen;
        return trust && fp.startsWith(QLatin1String("SHA256:"));
    }
};

static void runJob(Job* job, Job::Conflict answer = Job::Skip)
{
    job->run([answer](const QString&, const QString&) { return answer; });
}

int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    qputenv("QT_QPA_PLATFORM", "offscreen");
    qunsetenv("SSH_AUTH_SOCK");   // only the test keys count
    QApplication app(argc, argv);
    QApplication::setOrganizationName("dirmaestro-test");
    QApplication::setApplicationName("dirmaestro-remote-test");
    QStandardPaths::setTestModeEnabled(true);
    // Linux: the trash lives in the data folder, and moving to the trash fails while that folder is missing
    QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    QDir(QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation)).removeRecursively();
    QSettings().clear();
    CommandRegistry::instance().registerBuiltins();

    // ---------------------------------------------------------------- 1. URLs (no server needed)
    {
        const Remote::Location l = Remote::Location::parse("sftp://sven@nas.local:2200/home/sven/Bilder");
        CHECK(l.isValid() && l.user == "sven" && l.host == "nas.local" && l.port == 2200 && l.path == "/home/sven/Bilder");
        CHECK(l.url() == "sftp://sven@nas.local:2200/home/sven/Bilder");
        CHECK(l.key() == "sven@nas.local:2200");
        CHECK(Remote::Location::parse("sftp://nas").path.isEmpty());                 // home folder
        CHECK(Remote::Location::parse("sftp://nas/~").path.isEmpty());
        CHECK(Remote::Location::parse("sftp://nas/a//b/../c/").path == "/a/c");
        CHECK(Remote::Location::parse("SFTP://nas:22/x").url() == "sftp://nas/x");   // port 22 is not written
        // the preview never connects by itself (that may ask for a password)
        CHECK(PreviewPane::load("sftp://nobody@preview.invalid/a.txt").kind == "none");
        CHECK(Remote::Location::parse("sftp://[fe80::1]:2222/x").host == "fe80::1");
        CHECK(Remote::Location::parse("sftp://[fe80::1]:2222/x").port == 2222);
        CHECK(!Remote::Location::parse("/home/x").isValid());
        CHECK(Remote::isRemote("sftp://h/x") && !Remote::isRemote("/sftp/x"));
        CHECK(Remote::parentOf("sftp://h/a/b") == "sftp://h/a");
        CHECK(Remote::parentOf("sftp://h/a") == "sftp://h/");
        CHECK(Remote::parentOf("sftp://h/").isEmpty());
        CHECK(Remote::join("sftp://h/a", "f.txt") == "sftp://h/a/f.txt");
        CHECK(Remote::join("sftp://h/", "f.txt") == "sftp://h/f.txt");
        CHECK(Remote::fileName("sftp://h/a/f.txt") == "f.txt" && Remote::fileName("sftp://h/") == "h");
        CHECK(Remote::sameServer("sftp://u@h/a", "sftp://u@h:0/b") && !Remote::sameServer("sftp://u@h/a", "sftp://h2/a"));
        Remote::Entry e;
        e.isDir = true;
        e.perms = 0755;
        CHECK(Remote::permString(e) == "drwxr-xr-x");
        // the path bar: the server is the first step
        const QList<PathBar::Segment> segs = PathBar::segments("sftp://sven@nas/home/sven");
        CHECK(segs.size() == 3);
        CHECK(segs.value(0).label == "sven@nas" && segs.value(0).path == "sftp://sven@nas/");
        CHECK(segs.value(2).label == "sven" && segs.value(2).path == "sftp://sven@nas/home/sven");
        // the connect dialog builds the URL from its fields, and bookmarks are kept
        ConnectDialog dlg;
        dlg.findChild<QLineEdit*>("serverHost")->setText("nas");
        dlg.findChild<QLineEdit*>("serverUser")->setText("sven");
        dlg.findChild<QSpinBox*>("serverPort")->setValue(2200);
        dlg.findChild<QLineEdit*>("serverFolder")->setText("data");
        CHECK(dlg.url() == "sftp://sven@nas:2200/data");
        dlg.findChild<QLineEdit*>("serverName")->setText("NAS");
        dlg.findChild<QPushButton*>("serverSave")->click();
        CHECK(RemoteUi::bookmarks().size() == 1 && RemoteUi::bookmarks().value(0).url == "sftp://sven@nas:2200/data");
        ConnectDialog dlg2;
        auto* list = dlg2.findChild<QListWidget*>("serverList");
        CHECK(list->count() == 1);
        list->setCurrentRow(0);
        CHECK(dlg2.url() == "sftp://sven@nas:2200/data");
        dlg2.findChild<QPushButton*>("serverDelete")->click();
        CHECK(RemoteUi::bookmarks().isEmpty());
        CHECK(CommandRegistry::instance().find("nav.connect") != nullptr);

        // bookmarks with login details: secrets go to the credential store, never into servers.json
        auto secrets = std::make_shared<MemorySecrets>();
        Secrets::setBackend(secrets);
        {
            ConnectDialog d;
            d.findChild<QPushButton*>("serverNew")->click();
            d.findChild<QLineEdit*>("serverName")->setText("Box");
            d.findChild<QLineEdit*>("serverHost")->setText("box.example");
            d.findChild<QLineEdit*>("serverUser")->setText("me");
            auto* auth = d.findChild<QComboBox*>("serverAuth");
            auth->setCurrentIndex(auth->findData("password"));
            CHECK(!d.findChild<QLineEdit*>("serverKeyFile")->isEnabled() || !d.findChild<QWidget*>("serverKeyFile")->parentWidget()->isEnabled());
            d.findChild<QLineEdit*>("serverPassword")->setText("pa55");
            d.findChild<QCheckBox*>("serverSavePassword")->setChecked(true);
            d.findChild<QPushButton*>("serverSave")->click();
            CHECK(d.findChild<QLineEdit*>("serverPassword")->text().isEmpty());   // not shown again
        }
        auto box = RemoteUi::bookmarkFor("sftp://me@box.example/anywhere");
        CHECK(box && box->auth == "password" && box->savePassword && !box->id.isEmpty());
        if (box) CHECK(secrets->items.value(RemoteUi::secretKey(*box, "password")) == "pa55");
        {
            QFile f(ToolbarBuilder::configDir() + "/servers.json");
            CHECK(f.open(QIODevice::ReadOnly) && !f.readAll().contains("pa55"));
        }
        {   // a key file bookmark; reopening shows the saved state without the secret
            ConnectDialog d;
            CHECK(d.selectBookmark("Box"));
            CHECK(d.findChild<QLineEdit*>("serverPassword")->text().isEmpty()
                  && d.findChild<QLineEdit*>("serverPassword")->placeholderText().contains("saved"));
            CHECK(d.findChild<QCheckBox*>("serverSavePassword")->isChecked());
            d.findChild<QPushButton*>("serverNew")->click();
            d.findChild<QLineEdit*>("serverName")->setText("Keyed");
            d.findChild<QLineEdit*>("serverHost")->setText("k.example");
            auto* auth = d.findChild<QComboBox*>("serverAuth");
            auth->setCurrentIndex(auth->findData("key"));
            d.findChild<QLineEdit*>("serverKeyFile")->setText("/keys/id_ed25519");
            d.findChild<QLineEdit*>("serverPassphrase")->setText("pp");   // not saved: this run only
            d.findChild<QPushButton*>("serverSave")->click();
        }
        auto keyed = RemoteUi::bookmarkFor("sftp://k.example");
        CHECK(keyed && keyed->auth == "key" && keyed->keyFile == "/keys/id_ed25519" && !keyed->savePassphrase);
        if (keyed) CHECK(!secrets->items.contains(RemoteUi::secretKey(*keyed, "passphrase")));
        CHECK(RemoteUi::bookmarks().size() == 2);
        // the bookmark menu: one entry each, then the editor
        {
            QMenu* m = RemoteUi::bookmarkMenu(nullptr, nullptr);
            QStringList names;
            for (QAction* a : m->actions()) if (!a->isSeparator()) names << a->text();
            CHECK(names.size() == 3 && names.at(0) == "Box" && names.at(1) == "Keyed" && names.at(2).contains("Edit"));
            delete m;
        }
        // deleting forgets the saved password too
        {
            ConnectDialog d;
            CHECK(d.selectBookmark("Box"));
            d.findChild<QPushButton*>("serverDelete")->click();
            CHECK(d.selectBookmark("Keyed"));
            d.findChild<QPushButton*>("serverDelete")->click();
        }
        CHECK(RemoteUi::bookmarks().isEmpty() && secrets->items.isEmpty());
        CHECK(CommandRegistry::instance().find("nav.serverBookmarks") != nullptr);
    }

    const QString sshd = QStandardPaths::findExecutable("sshd", {"/usr/sbin", "/usr/local/sbin", "/usr/bin"});
    const QString keygen = QStandardPaths::findExecutable("ssh-keygen");
    if (!Remote::available() || sshd.isEmpty() || keygen.isEmpty()) {
        std::printf("remote tests skipped (libssh: %d, sshd: %s, ssh-keygen: %s)\n", int(Remote::available()),
                    qPrintable(sshd), qPrintable(keygen));
        return testResult(failures, "all remote checks passed");
    }

    // ---------------------------------------------------------------- server setup
    QTemporaryDir tmp;
    const QString T = QFileInfo(tmp.path()).canonicalFilePath();
    QFile::setPermissions(T, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    CHECK(run(keygen, {"-q", "-t", "ed25519", "-N", "", "-f", T + "/hostkey"}));
    CHECK(run(keygen, {"-q", "-t", "ed25519", "-N", "", "-f", T + "/userkey"}));
    CHECK(run(keygen, {"-q", "-t", "ed25519", "-N", "secret", "-f", T + "/lockedkey"}));
    writeFile(T + "/authorized_keys", readFile(T + "/userkey.pub") + readFile(T + "/lockedkey.pub"));
    int port = 0;
    {
        QTcpServer probe;
        probe.listen(QHostAddress::LocalHost, 0);
        port = probe.serverPort();
    }
    const QString user = qEnvironmentVariable("USER", qEnvironmentVariable("USERNAME", "root"));
    writeFile(T + "/sshd_config", QStringLiteral(
        "Port %1\nListenAddress 127.0.0.1\nHostKey %2/hostkey\nAuthorizedKeysFile %2/authorized_keys\n"
        "PidFile %2/sshd.pid\nStrictModes no\nUsePAM no\nPasswordAuthentication no\nKbdInteractiveAuthentication no\n"
        "PubkeyAuthentication yes\nPermitRootLogin yes\nSubsystem sftp internal-sftp\nLogLevel ERROR\n").arg(port).arg(T).toUtf8());
    if (QFileInfo(QStringLiteral("/run")).isWritable()) QDir().mkpath("/run/sshd");   // privilege separation folder
    QProcess server;
    server.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    server.start(sshd, {"-D", "-e", "-f", T + "/sshd_config"});
    bool up = false;
    for (int i = 0; i < 100 && !up; ++i) {
        QTest::qWait(50);
        QTcpSocket s;
        s.connectToHost(QHostAddress::LocalHost, quint16(port));
        up = s.waitForConnected(200);
    }
    if (!up) {
        std::printf("remote tests skipped: sshd did not start\n");
        return testResult(failures, "all remote checks passed");
    }

    writeFile(T + "/ssh_config", QStringLiteral("IdentityFile %1/userkey\n").arg(T).toUtf8());
    Remote::setSshConfigFile(T + "/ssh_config");
    Remote::setKnownHostsFile(T + "/known_hosts");
    auto prompter = std::make_shared<TestPrompter>();
    Remote::setPrompter(prompter);

    const QString base = QStringLiteral("sftp://%1@127.0.0.1:%2").arg(user).arg(port);
    const QString R = T + "/remote";     // what the "server" shows: the same machine, so we can look
    const QString L = T + "/local";
    QDir().mkpath(R);
    QDir().mkpath(L);
    Remote::Location loc = Remote::Location::parse(base + R);

    // ---------------------------------------------------------------- 2. host key
    {
        prompter->trust = false;
        QString err;
        CHECK(!Remote::Connection::open(loc, &err));
        CHECK(prompter->hostAsked == 1 && err.contains("not accepted"));
        CHECK(!QFile::exists(T + "/known_hosts"));
        prompter->trust = true;
        err.clear();
        auto c = Remote::Connection::open(loc, &err);
        CHECK(c && err.isEmpty());
        CHECK(prompter->hostAsked == 2 && QFile::exists(T + "/known_hosts"));
        auto c2 = Remote::Connection::open(loc, &err);   // known now: no question
        CHECK(c2 && prompter->hostAsked == 2);
        CHECK(prompter->asked == 0);                    // the key without passphrase needs no question
        if (c) CHECK(!c->home().isEmpty());
    }

    // ---------------------------------------------------------------- 3. operations
    {
        QString err;
        auto c = Remote::Connection::shared(loc, &err);
        CHECK(c);
        if (!c) { std::printf("cannot connect: %s\n", qPrintable(err)); return 1; }
        CHECK(Remote::Connection::shared(loc, &err) == c);   // pooled
        CHECK(c->mkdir(R + "/sub", &err));
        CHECK(QFileInfo(R + "/sub").isDir());
        CHECK(!c->mkdir(R + "/sub", &err) && !err.isEmpty());
        {
            auto f = c->openFile(R + "/sub/hello.txt", true, &err);
            CHECK(f && f->write("hello remote", 12) == 12 && f->close());
        }
        CHECK(readFile(R + "/sub/hello.txt") == "hello remote");
        {
            auto f = c->openFile(R + "/sub/hello.txt", false, &err);
            char buf[64] = {};
            CHECK(f && f->read(buf, 64) == 12 && QByteArray(buf) == "hello remote");
        }
        auto st = c->stat(R + "/sub/hello.txt");
        CHECK(st && !st->isDir && st->size == 12);
        CHECK(c->rename(R + "/sub/hello.txt", R + "/sub/hi.txt", &err) && QFile::exists(R + "/sub/hi.txt"));
        QList<Remote::Entry> entries;
        CHECK(c->list(R + "/sub", &entries, &err) && entries.size() == 1 && entries.value(0).name == "hi.txt");
        {   // the preview: the server's file (of a long one only the start is fetched), a folder
            const QByteArray longText = QByteArray(600 * 1024, 'a') + "\nend\n";
            writeFile(R + "/sub/long.txt", longText);
            PreviewPane::Content pc = PreviewPane::load(loc.url(R + "/sub/hi.txt"));
            CHECK(pc.kind == "text" && pc.text == "hello remote" && !pc.truncated && pc.info.startsWith(FolderSize::sizeText(12)));
            pc = PreviewPane::load(loc.url(R + "/sub/long.txt"));
            CHECK(pc.kind == "text" && pc.truncated && pc.info.startsWith(FolderSize::sizeText(longText.size()))
                  && !pc.text.contains("end"));
            pc = PreviewPane::load(loc.url(R + "/sub"));
            CHECK(pc.kind == "folder" && pc.text.contains("2"));
            // the limit of Preferences > Windows > Preview: a larger picture is not downloaded, 0 = nothing is
            writeFile(R + "/sub/big.png", QByteArray(2 * 1024 * 1024, 'p'));
            PreviewPane pv;
            DisplayConfig dc;
            dc.previewServerMB = 1;
            pv.applyDisplay(dc);
            pc = PreviewPane::load(loc.url(R + "/sub/big.png"));
            CHECK(pc.kind == "none" && pc.info.startsWith(FolderSize::sizeText(2 * 1024 * 1024)));
            CHECK(PreviewPane::load(loc.url(R + "/sub/hi.txt")).kind == "text");
            dc.previewServerMB = 0;
            pv.applyDisplay(dc);
            CHECK(PreviewPane::load(loc.url(R + "/sub/hi.txt")).kind == "none");
            pv.applyDisplay(DisplayConfig());
            QFile::remove(R + "/sub/big.png");
            QFile::remove(R + "/sub/long.txt");
        }
        {   // Get Folder Size on the server: walks the folders, links are not followed
            QDir().mkpath(R + "/sub/inner");
            writeFile(R + "/sub/inner/x.bin", QByteArray(300, 'x'));
            const FolderSize::Result fsz = FolderSize::compute(loc.url(R + "/sub"));
            CHECK(fsz.ok() && fsz.bytes == 312 && fsz.files == 2 && fsz.dirs == 1);
            if (!fsz.ok()) std::printf("  folder size: %s\n", qPrintable(fsz.error));
            CHECK(!FolderSize::compute(loc.url(R + "/nope")).ok());
            QDir(R + "/sub/inner").removeRecursively();
        }
        CHECK(!entries.value(0).owner.isEmpty());
        CHECK(!c->list(R + "/nope", &entries, &err) && err.contains("no such", Qt::CaseInsensitive));
        CHECK(c->removeFile(R + "/sub/hi.txt", &err) && c->removeDir(R + "/sub", &err) && !QFile::exists(R + "/sub"));
        CHECK(QFile::link(L, R + "/link-to-local"));
        CHECK(c->list(R, &entries, &err) && entries.size() == 1 && entries.value(0).isLink && entries.value(0).isDir);
        QFile::remove(R + "/link-to-local");
        qint64 freeB = 0, total = 0;
        CHECK(c->freeSpace(R, &freeB, &total) && total > 0);
    }

    // ---------------------------------------------------------------- 4. the model
    {
        writeFile(R + "/b.txt", "bb");
        writeFile(R + "/a10.txt", "a");
        writeFile(R + "/a2.txt", "aaaa");
        writeFile(R + "/.hidden", "h");
        QDir().mkpath(R + "/folder");
        RemoteModel m;
        QSignalSpy loaded(&m, &RemoteModel::loaded);
        m.load(base + R);
        CHECK(m.isLoading());
        CHECK(loaded.wait(10000));
        CHECK(m.rowCount() == 4);                     // .hidden is hidden
        m.setShowHidden(true);
        CHECK(m.rowCount() == 5);
        m.setShowHidden(false);
        FileModel fm;
        FileSortProxy proxy(&fm);
        proxy.setRemoteModel(&m);
        proxy.setRemoteActive(true);
        proxy.sort(0);
        QStringList names;
        for (int i = 0; i < proxy.rowCount(); ++i) names << proxy.index(i, 0).data().toString();
        CHECK(names == QStringList({"folder", "a2.txt", "a10.txt", "b.txt"}));   // folders first, natural order
        proxy.sort(1, Qt::DescendingOrder);   // size
        CHECK(proxy.index(1, 0).data().toString() == "a2.txt");
        proxy.setFilter("a*", true, 0);
        CHECK(proxy.rowCount() == 2);
        proxy.setFilter("", true, 0);
        const QMimeData* md = m.mimeData({m.index(0, 0)});
        CHECK(md->urls().size() == 1 && md->urls().value(0).scheme() == "sftp");
        delete md;
        QSignalSpy failed(&m, &RemoteModel::failed);
        m.load(base + R + "/does-not-exist");
        CHECK(failed.wait(10000) && m.rowCount() == 0 && !m.error().isEmpty());
        QSignalSpy home(&m, &RemoteModel::loaded);
        m.load(base);   // no folder: the login folder
        CHECK(home.wait(10000) && m.url() != base && m.url().startsWith(base + "/"));
    }

    // ---------------------------------------------------------------- 5. jobs: upload, download, move, delete
    {
        writeFile(L + "/up/one.txt", "one");
        writeFile(L + "/up/deep/two.bin", QByteArray(300 * 1024, 'x'));   // several SFTP requests
        Job up(Job::Copy, {L + "/up"}, base + R);
        runJob(&up);
        CHECK(up.state() == Job::Done);
        CHECK(readFile(R + "/up/one.txt") == "one" && readFile(R + "/up/deep/two.bin").size() == 300 * 1024);
        CHECK(up.total() == 3 + 300 * 1024 && up.done() == up.total());
        CHECK(QFileInfo(R + "/up/one.txt").lastModified().toSecsSinceEpoch() == QFileInfo(L + "/up/one.txt").lastModified().toSecsSinceEpoch());

        Job down(Job::Copy, {base + R + "/up"}, L + "/back");
        QDir().mkpath(L + "/back");
        runJob(&down);
        CHECK(down.state() == Job::Done && readFile(L + "/back/up/deep/two.bin") == QByteArray(300 * 1024, 'x'));

        // conflict: skip keeps the old content, overwrite replaces it, keep both makes a copy
        writeFile(L + "/one.txt", "NEW");
        Job skip(Job::Copy, {L + "/one.txt"}, base + R + "/up");
        runJob(&skip, Job::Skip);
        CHECK(readFile(R + "/up/one.txt") == "one");
        Job both(Job::Copy, {L + "/one.txt"}, base + R + "/up");
        runJob(&both, Job::KeepBoth);
        CHECK(readFile(R + "/up/one (copy).txt") == "NEW");
        Job over(Job::Copy, {L + "/one.txt"}, base + R + "/up");
        runJob(&over, Job::Overwrite);
        CHECK(readFile(R + "/up/one.txt") == "NEW");

        // move on the same server: a rename
        QDir().mkpath(R + "/target");
        Job mv(Job::Move, {base + R + "/up/deep"}, base + R + "/target");
        runJob(&mv);
        CHECK(mv.state() == Job::Done && QFile::exists(R + "/target/deep/two.bin") && !QFile::exists(R + "/up/deep"));
        // move from the server to here: copy + delete
        Job mvDown(Job::Move, {base + R + "/target/deep"}, L);
        runJob(&mvDown);
        CHECK(mvDown.state() == Job::Done && QFile::exists(L + "/deep/two.bin") && !QFile::exists(R + "/target/deep"));
        // move from here to the server
        Job mvUp(Job::Move, {L + "/deep"}, base + R + "/target");
        runJob(&mvUp);
        CHECK(mvUp.state() == Job::Done && QFile::exists(R + "/target/deep/two.bin") && !QFile::exists(L + "/deep"));
        // copying a folder into itself is refused
        Job self(Job::Copy, {base + R + "/target"}, base + R + "/target/deep");
        runJob(&self);
        CHECK(self.state() == Job::Failed);
        // delete (a server has no trash)
        Job del(Job::Delete, {base + R + "/target", base + R + "/up"}, {}, true);
        CHECK(del.title().startsWith("Delete"));
        runJob(&del);
        CHECK(del.state() == Job::Done && !QFile::exists(R + "/target") && !QFile::exists(R + "/up"));
        CHECK(del.total() == del.done() && del.total() >= 6);
        // an unknown server fails cleanly
        Job bad(Job::Copy, {L + "/one.txt"}, QStringLiteral("sftp://%1@127.0.0.1:1/tmp").arg(user));
        runJob(&bad);
        CHECK(bad.state() == Job::Failed && !bad.errors().isEmpty());
    }

    // ---------------------------------------------------------------- 6. a pane on a remote folder
    {
        FilePane pane(L);
        pane.resize(700, 400);
        pane.show();
        QSignalSpy loaded(&pane, &FilePane::remoteLoaded);
        pane.goTo(base + R);
        CHECK(pane.isRemote() && pane.path() == base + R);
        CHECK(loaded.wait(10000));
        CHECK(pane.remoteError().isEmpty());
        const auto* proxy = pane.view()->model();
        CHECK(proxy->rowCount(pane.view()->rootIndex()) == 4);
        CHECK(!pane.view()->header()->isSectionHidden(0));
        CHECK(pane.pathBar()->segments(pane.path()).size() >= 3);
        // stats and selection work on remote rows
        pane.selectAll();
        const FilePane::Stats st = pane.stats();
        CHECK(st.totFiles == 3 && st.totDirs == 1 && st.selFiles == 3 && st.totBytes == 7);
        CHECK(pane.selectedPaths().contains(base + R + "/b.txt"));
        CHECK(pane.isFolder(base + R + "/folder") && !pane.isFolder(base + R + "/b.txt"));
        // filter bar
        pane.openFilterBar("b*");
        CHECK(proxy->rowCount(pane.view()->rootIndex()) == 1);
        CHECK(pane.filterStats().hidFiles == 2 && pane.filterStats().hidDirs == 1);
        pane.closeFilterBar();
        // into a folder and back up
        pane.view()->setCurrentIndex(proxy->index(0, 0, pane.view()->rootIndex()));
        CHECK(pane.currentIsDir());
        pane.openCurrent();
        CHECK(pane.path() == base + R + "/folder");
        CHECK(loaded.wait(10000));
        pane.goUp();
        CHECK(pane.path() == base + R);
        CHECK(loaded.wait(10000));
        // a job that changes the folder re-reads it
        writeFile(L + "/new.txt", "n");
        auto* job = new Job(Job::Copy, {L + "/new.txt"}, base + R);
        JobQueue::instance().enqueue(job);
        CHECK(loaded.wait(15000));
        CHECK(proxy->rowCount(pane.view()->rootIndex()) == 5);
        // a folder that does not exist: an error banner, the list stays empty
        pane.goTo(base + R + "/nope");
        CHECK(loaded.wait(10000));
        CHECK(!pane.remoteError().isEmpty());
        auto* banner = pane.findChild<QLabel*>("remoteBanner");
        CHECK(banner && banner->isVisible() && banner->property("error").toBool());
        // back to a local folder: the local model again, banner gone
        pane.goBack();
        CHECK(pane.isRemote());
        CHECK(loaded.wait(10000));
        pane.goTo(L);
        CHECK(!pane.isRemote() && pane.path() == L && !banner->isVisible());
        QTest::qWait(300);
        CHECK(pane.view()->model()->rowCount(pane.view()->rootIndex()) >= 3);
        // the path field takes URLs
        pane.editPath();
        auto* edit = pane.findChild<QLineEdit*>("pathEdit");
        edit->setText(base + R);
        QTest::keyClick(edit, Qt::Key_Return);
        CHECK(pane.isRemote() && pane.path() == base + R);
        CHECK(loaded.wait(10000));
        // the connection closes when no display shows a folder of the server any more
        const Remote::Location here = Remote::Location::parse(base + R);
        CHECK(Remote::Connection::existing(here));
        {
            auto* other = new FilePane(L);   // a second display on the same server keeps it open
            QSignalSpy otherLoaded(other, &FilePane::remoteLoaded);
            other->goTo(base + R + "/folder");
            CHECK(otherLoaded.wait(10000));
            pane.goTo(L);
            QTest::qWait(100);
            CHECK(Remote::Connection::existing(here));
            delete other;                    // as when its tab or window is closed
            QTest::qWait(100);
            CHECK(!Remote::Connection::existing(here));
        }
        pane.goTo(base + R);                 // back there: connected again
        CHECK(loaded.wait(10000) && pane.remoteError().isEmpty() && Remote::Connection::existing(here));
        pane.goTo(L);
        QTest::qWait(100);
        CHECK(!Remote::Connection::existing(here));
    }

    // ---------------------------------------------------------------- 7. key with passphrase
    {
        writeFile(T + "/ssh_config2", QStringLiteral("IdentityFile %1/lockedkey\n").arg(T).toUtf8());
        Remote::setSshConfigFile(T + "/ssh_config2");
        prompter->asked = 0;
        prompter->answer = "wrong";
        QString err;
        CHECK(!Remote::Connection::open(loc, &err));
        CHECK(prompter->asked >= 1);
        prompter->answer = "secret";
        prompter->asked = 0;
        auto c = Remote::Connection::open(loc, &err);
        CHECK(c && prompter->asked == 1);
        prompter->asked = 0;
        auto c2 = Remote::Connection::open(loc, &err);   // remembered for this run
        CHECK(c2 && prompter->asked == 0);
        Remote::forgetPasswords();
        prompter->answer = QString();                    // cancelled
        CHECK(!Remote::Connection::open(loc, &err));
        Remote::setSshConfigFile(T + "/ssh_config");
    }

    // ---------------------------------------------------------------- 7b. a bookmark's key file and saved passphrase
    {
        RemoteUi::install();           // the bookmarks' logins (the test prompter stays)
        Remote::setPrompter(prompter);
        Remote::forgetPasswords();
        auto secrets = std::make_shared<MemorySecrets>();
        Secrets::setBackend(secrets);
        RemoteUi::Bookmark b;
        b.name = "local test";
        b.url = base + R;
        b.id = "test-id";
        b.auth = "key";
        b.keyFile = T + "/lockedkey";
        b.savePassphrase = true;
        CHECK(RemoteUi::saveBookmarks({b}));
        b = RemoteUi::bookmarks().value(0);
        secrets->store(RemoteUi::secretKey(b, "passphrase"), "secret");
        prompter->asked = 0;
        prompter->answer = QString();   // a question would be cancelled
        QString err;
        CHECK(Remote::Connection::open(loc, &err) && prompter->asked == 0);
        if (!err.isEmpty()) std::printf("  key file login: %s\n", qPrintable(err));
        // not saved yet: asked once, then saved because the bookmark says so
        secrets->items.clear();
        prompter->answer = "secret";
        CHECK(Remote::Connection::open(loc, &err) && prompter->asked == 1);
        CHECK(secrets->items.value(RemoteUi::secretKey(b, "passphrase")) == "secret");
        // a key file that is not there: "key" logins stop with a clear message
        b.keyFile = T + "/missing";
        CHECK(RemoteUi::saveBookmarks({b}));
        CHECK(!Remote::Connection::open(loc, &err) && err.contains("key file"));
        CHECK(RemoteUi::saveBookmarks({}));
        Remote::setCredentialProvider({});
        Secrets::setBackend(nullptr);
    }

    // ---------------------------------------------------------------- 8. changed host key
    {
        CHECK(run(keygen, {"-q", "-t", "ed25519", "-N", "", "-f", T + "/otherkey"}));
        const QByteArray other = readFile(T + "/otherkey.pub").split(' ').mid(0, 2).join(' ');
        writeFile(T + "/known_hosts", QStringLiteral("[127.0.0.1]:%1 ").arg(port).toUtf8() + other + '\n');
        prompter->trust = true;
        prompter->changedSeen = 0;
        QString err;
        CHECK(!Remote::Connection::open(loc, &err));
        CHECK(prompter->changedSeen == 1 && err.contains("changed"));
    }

    server.terminate();
    server.waitForFinished(5000);
    return testResult(failures, "all remote checks passed");
}
