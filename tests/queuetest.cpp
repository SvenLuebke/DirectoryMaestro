// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// The worker thread blocks while the GUI thread shows the conflict dialog.
// This test answers the dialog automatically and checks the outcome.
#include "TestResult.h"
#include "../src/Job.h"
#include "../src/JobQueue.h"
#include "../src/JobPanel.h"
#include "../src/ElidedLabel.h"
#include "../src/FileLog.h"
#include "../src/FileLogWindow.h"
#include "../src/Messages.h"
#include <QClipboard>
#include <QGridLayout>
#include <QPlainTextEdit>
#include <QTabWidget>
#include <thread>
#include "../src/DisplayConfig.h"
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QTableView>
#include <QJsonObject>

#include <QAbstractButton>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMessageBox>
#include <QCheckBox>
#include <QPushButton>
#include <QToolButton>
#include <QAction>
#include <QImage>
#include "../src/ConflictDialog.h"
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

static void write(const QString& p, const QByteArray& d) { QDir().mkpath(QFileInfo(p).absolutePath()); QFile f(p); CHECK(f.open(QIODevice::WriteOnly)); f.write(d); }
static QByteArray read(const QString& p) { QFile f(p); CHECK(f.open(QIODevice::ReadOnly)); return f.readAll(); }

int main(int argc, char** argv)
{
    hideOffscreenNotes();   // the offscreen platform's notes (TestResult.h)
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    QTemporaryDir tmp;
    const QString R = tmp.path();
    FileLog::setLogFile(R + "/log/file_actions.log");
    JobPanel panel;   // lists the jobs below as they come

    for (int i = 0; i < 5; ++i) {
        write(QString("%1/src/f%2.txt").arg(R).arg(i), "NEW");
        write(QString("%1/dst/f%2.txt").arg(R).arg(i), "OLD");
    }

    int dialogs = 0;
    QString lastSummary;
    QString button = "Overwrite All";
    QTimer clicker;
    QObject::connect(&clicker, &QTimer::timeout, [&] {
        if (auto* box = qobject_cast<ConflictDialog*>(QApplication::activeModalWidget())) {
            ++dialogs;
            lastSummary = box->findChild<QLabel*>("conflictSummary")->text();
            // "X All" = the box "for all remaining conflicts" + X
            QString b = button;
            const bool all = b.endsWith(" All");
            if (all) b.chop(4);
            box->findChild<QCheckBox*>("conflictAll")->setChecked(all);
            const QHash<QString, QString> names{{"Overwrite", "conflictOverwrite"}, {"Overwrite if Newer", "conflictNewer"},
                                                {"Keep Both", "conflictKeepBoth"}, {"Skip", "conflictSkip"}, {"Cancel Job", "conflictCancel"}};
            box->findChild<QPushButton*>(names.value(b))->click();
        }
    });
    clicker.start(30);
    QTimer::singleShot(15000, &app, [&] { std::printf("TIMEOUT: dialog thread handshake hung\n"); std::exit(2); });

    auto runAndWait = [&](Job::Type t, const QStringList& src, const QString& dst) {
        auto* job = new Job(t, src, dst);
        QEventLoop loop;
        QObject::connect(job, &Job::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
        JobQueue::instance().enqueue(job);
        loop.exec();
        return job->state();
    };

    QStringList all;
    for (int i = 0; i < 5; ++i) all << QString("%1/src/f%2.txt").arg(R).arg(i);

    // 5 conflicts, "Overwrite All" -> exactly one dialog, everything replaced
    CHECK(runAndWait(Job::Copy, all, R + "/dst") == Job::Done);
    CHECK(dialogs == 1);
    for (int i = 0; i < 5; ++i) CHECK(read(QString("%1/dst/f%2.txt").arg(R).arg(i)) == "NEW");

    // "Skip" asks per conflict (5 more dialogs) and leaves the files alone
    for (int i = 0; i < 5; ++i) write(QString("%1/dst/f%2.txt").arg(R).arg(i), "OLD");
    dialogs = 0;
    button = "Skip";
    CHECK(runAndWait(Job::Copy, all, R + "/dst") == Job::Done);
    CHECK(dialogs == 5);
    for (int i = 0; i < 5; ++i) CHECK(read(QString("%1/dst/f%2.txt").arg(R).arg(i)) == "OLD");

    // "Cancel Job" aborts
    dialogs = 0;
    button = "Cancel Job";
    CHECK(runAndWait(Job::Copy, all, R + "/dst") == Job::Cancelled);
    CHECK(dialogs == 1);

    // "Keep Both" for all: one dialog, five copies beside the originals
    dialogs = 0;
    button = "Keep Both All";
    CHECK(runAndWait(Job::Copy, all, R + "/dst") == Job::Done);
    CHECK(dialogs == 1);
    for (int i = 0; i < 5; ++i) {
        CHECK(read(QString("%1/dst/f%2.txt").arg(R).arg(i)) == "OLD");
        CHECK(read(QString("%1/dst/f%2 (copy).txt").arg(R).arg(i)) == "NEW");
    }

    // "Overwrite if Newer" for all: only where the one being copied is newer
    {
        const QDateTime now = QDateTime::currentDateTime();
        for (int i = 0; i < 5; ++i) {
            QFile s(QString("%1/src/f%2.txt").arg(R).arg(i)), d(QString("%1/dst/f%2.txt").arg(R).arg(i));
            CHECK(s.open(QIODevice::ReadWrite)); CHECK(d.open(QIODevice::ReadWrite));
            // f0, f1: source newer; f2..f4: destination newer
            s.setFileTime(i < 2 ? now : now.addDays(-2), QFileDevice::FileModificationTime);
            d.setFileTime(i < 2 ? now.addDays(-2) : now, QFileDevice::FileModificationTime);
        }
        dialogs = 0;
        button = "Overwrite if Newer All";
        CHECK(runAndWait(Job::Copy, all, R + "/dst") == Job::Done);
        CHECK(dialogs == 1);
        CHECK(lastSummary == "The item being copied is newer and the same size.");
        for (int i = 0; i < 5; ++i) CHECK(read(QString("%1/dst/f%2.txt").arg(R).arg(i)) == (i < 2 ? "NEW" : "OLD"));
    }

    // what the dialog shows: both sides, with what differs marked
    {
        write(R + "/cmp/a/pic.png", QByteArray());
        QImage img(300, 150, QImage::Format_RGB32);
        img.fill(Qt::red);
        img.save(R + "/cmp/a/pic.png");
        write(R + "/cmp/b/pic.png", "not really a picture, but a bit longer than that one?");
        QFile older(R + "/cmp/b/pic.png");
        CHECK(older.open(QIODevice::ReadWrite));
        older.setFileTime(QDateTime::currentDateTime().addDays(-10), QFileDevice::FileModificationTime);
        older.close();
        const ConflictDialog::Info si = ConflictDialog::describe(R + "/cmp/a/pic.png");
        CHECK(si.known && !si.isDir && si.name == "pic.png" && si.size == QFileInfo(R + "/cmp/a/pic.png").size());
        CHECK(!si.preview.isNull() && si.preview.width() == 96 && si.preview.height() == 48);   // a picture: a preview
        CHECK(ConflictDialog::describe(R + "/cmp/b/pic.png").preview.isNull());
        ConflictDialog dlg(R + "/cmp/a/pic.png", R + "/cmp/b/pic.png");
        auto text = [&](const char* cell) {
            QLabel* l = dlg.findChild<QLabel*>(cell);
            return l ? l->text() : QString();
        };
        CHECK(text("sourceModified").contains("(newer)"));
        CHECK(text("targetModified").contains("(older)"));
        const bool srcLarger = si.size > 52;
        CHECK(text("sourceSize").contains(srcLarger ? "(larger)" : "(smaller)"));
        CHECK(!dlg.findChild<QLabel*>("targetPath") && !dlg.findChild<QLabel*>("sourcePath"));   // no path
        // one table, a column per item ("Existing" left, "New file" right): every value beside its counterpart
        {
            QWidget* table = dlg.findChild<QWidget*>("conflictTable");
            auto* g = table ? qobject_cast<QGridLayout*>(table->layout()) : nullptr;
            CHECK(g);
            for (const char* row : {"Title", "Size", "Modified"}) {
                QLabel* a = dlg.findChild<QLabel*>(QStringLiteral("target") + row);
                QLabel* b = dlg.findChild<QLabel*>(QStringLiteral("source") + row);
                int ra = -1, ca = -1, rb = -1, cb = -1, span;
                if (g && a && b) {
                    g->getItemPosition(g->indexOf(a), &ra, &ca, &span, &span);
                    g->getItemPosition(g->indexOf(b), &rb, &cb, &span, &span);
                }
                CHECK(a && b && ra == rb && cb == ca + 1);
            }
            CHECK(text("targetTitle").contains("Existing") && text("sourceTitle").contains("New file"));
            CHECK(!dlg.findChild<QLabel*>("sourceName") && !dlg.findChild<QLabel*>("sourceType"));   // the name is in the line above; no type
            CHECK(!dlg.findChild<QLabel*>("sourceIcon") && !dlg.findChild<QLabel*>("targetIcon"));
            dlg.show();
            QCoreApplication::processEvents();
            CHECK(dlg.findChild<QLabel*>("sourceModified")->y() == dlg.findChild<QLabel*>("targetModified")->y());
            // the exact size without a unit (it is in the row's name)
            CHECK(text("sourceSize").startsWith(QLocale().toString(si.size) + " <b>(") && !text("sourceSize").contains("bytes"));
            // the first column names the rows, shown left of the values, in the normal text colour (no grey style)
            QStringList names;
            const QLabel* sizeName = nullptr;
            for (QLabel* l : dlg.findChild<QWidget*>("conflictTable")->findChildren<QLabel*>("rowName")) {
                names << l->text();
                CHECK(l->isVisible() && l->width() >= l->sizeHint().width() && !l->text().contains("style"));
                if (l->text() == "Size (bytes)") sizeName = l;
            }
            CHECK(names == (QStringList{"Size (bytes)", "Modification date"}));
            CHECK(sizeName && sizeName->geometry().right() < dlg.findChild<QLabel*>("targetSize")->x()
                  && qAbs(sizeName->geometry().center().y() - dlg.findChild<QLabel*>("targetSize")->geometry().center().y()) <= 1);
            const QLabel* tt = dlg.findChild<QLabel*>("targetTitle");
            const QLabel* st = dlg.findChild<QLabel*>("sourceTitle");
            CHECK(tt && st && tt->x() < st->x());
            if (qEnvironmentVariableIsSet("DIRMAESTRO_SAVE_CONFLICT")) dlg.grab().save(qEnvironmentVariable("DIRMAESTRO_SAVE_CONFLICT"));   // to look at it
            dlg.hide();
        }
        CHECK(dlg.summary().startsWith("The item being copied is newer and"));
        // same size and date: says so
        write(R + "/cmp/c/same.txt", "same");
        write(R + "/cmp/d/same.txt", "same");
        const QDateTime t = QDateTime::currentDateTime().addDays(-1);
        for (const char* d : {"c", "d"}) { QFile f(R + "/cmp/" + d + "/same.txt"); CHECK(f.open(QIODevice::ReadWrite)); f.setFileTime(t, QFileDevice::FileModificationTime); }
        CHECK(ConflictDialog(R + "/cmp/c/same.txt", R + "/cmp/d/same.txt").summary().contains("probably the same file"));
        // a larger file: the bytes as a grouped number ("3,000"), no unit
        write(R + "/cmp/c/big.bin", QByteArray(3000, 'b'));
        write(R + "/cmp/d/big.bin", "b");
        {
            ConflictDialog big(R + "/cmp/c/big.bin", R + "/cmp/d/big.bin");
            QLabel* s = big.findChild<QLabel*>("sourceSize");
            QLabel* o = big.findChild<QLabel*>("targetSize");
            CHECK(s && s->text().startsWith(QLocale().toString(3000) + " <b>(") && o && o->text().startsWith("1 <b>("));
        }
        // a folder: how many items it holds
        QDir().mkpath(R + "/cmp/dir/x"); write(R + "/cmp/dir/y.txt", "y");
        CHECK(ConflictDialog::describe(R + "/cmp/dir").children == 2);
        // a server item is not read (the dialog must not wait)
        CHECK(!ConflictDialog::describe("sftp://host/x/y.txt").known);
        // Esc / closing the window stops the job, like Cancel Job
        CHECK(dlg.answer() == Job::Abort);
    }

    // two queued jobs run one after the other
    button = "Overwrite All";
    auto* j1 = new Job(Job::Copy, all, R + "/dst");
    auto* j2 = new Job(Job::Delete, {R + "/dst/f0.txt"}, {}, /*toTrash=*/false);
    QEventLoop loop;
    QObject::connect(j2, &Job::finished, &loop, &QEventLoop::quit, Qt::QueuedConnection);
    JobQueue::instance().enqueue(j1);
    JobQueue::instance().enqueue(j2);
    loop.exec();
    CHECK(j1->state() == Job::Done && j2->state() == Job::Done);
    CHECK(!QFile::exists(R + "/dst/f0.txt") && QFile::exists(R + "/dst/f1.txt"));   // delete ran after the copy


    // ------------------------------------------------------------ the job panel keeps at most N rows
    {
        CHECK(panel.rows().size() >= 5);
        JobQueue::instance().setMaxShown(3);
        QCoreApplication::processEvents();
        CHECK(panel.rows().size() == 3);   // the oldest finished ones went
        CHECK(panel.shownRows() == 3);
        // more running/waiting jobs than that: the rest is counted
        JobQueue::instance().setMaxShown(2);
        QList<Job*> many;
        for (int i = 0; i < 4; ++i) many << new Job(Job::Copy, {R + "/src/f1.txt"}, R + QString("/many%1").arg(i));
        for (int i = 0; i < 4; ++i) QDir().mkpath(R + QString("/many%1").arg(i));
        // enqueued while the first is still queued: the panel sees 4 unfinished jobs at once
        QEventLoop l2;
        QObject::connect(many.last(), &Job::finished, &l2, &QEventLoop::quit, Qt::QueuedConnection);
        for (Job* j : many) JobQueue::instance().enqueue(j);
        CHECK(panel.shownRows() == 2);
        auto* more = panel.findChild<QLabel*>("jobsMore");
        CHECK(more && more->isVisibleTo(&panel) && more->text().contains("waiting"));   // the first may be done already
        l2.exec();
        QCoreApplication::processEvents();
        CHECK(panel.rows().size() == 2 && !more->isVisibleTo(&panel));
        // one row high, whatever the number of rows: the Jobs dock opens small (Window::showJobs)
        {
            const QMargins m = panel.layout()->contentsMargins();
            const int one = panel.rows().first()->sizeHint().height();
            CHECK(panel.sizeHint().height() == one + m.top() + m.bottom());
            CHECK(one <= panel.fontMetrics().height() + 6);   // one text line
            JobPanel empty;   // without rows: one line too
            CHECK(qAbs(empty.sizeHint().height() - panel.sizeHint().height()) <= 4);
            // Clear finished takes no room in the panel: an action, shown in the dock's title bar
            QAction* clear = panel.clearAction();
            CHECK(clear && clear->objectName() == "clearFinished" && !panel.findChild<QToolButton*>("clearFinished"));
            bool anyFinished = false;
            for (JobRow* r : panel.rows()) anyFinished = anyFinished || r->isFinished();
            CHECK(clear->isEnabled() == anyFinished);
            CHECK(!empty.clearAction()->isEnabled());   // nothing to clear
            for (JobRow* r : panel.rows()) {   // Cancel and Details: square icons, no words
                auto* cancel = r->findChild<QToolButton*>("jobCancel");
                auto* details = r->findChild<QToolButton*>("jobDetails");
                CHECK(cancel && details && cancel->text().isEmpty() && !cancel->icon().isNull() && !details->icon().isNull());
                CHECK(cancel->width() == cancel->height() && cancel->toolTip() == "Cancel");
            }
            // the state is written over the job's bar; the line reads: action | what -> where | bars | X
            CHECK(JobRow::stateText(Job::Running, 17, 0) == "Running 17%" && JobRow::stateText(Job::Done, 100, 0) == "Done");
            CHECK(JobRow::stateText(Job::Failed, 50, 3) == "3 error(s)");
            int widest = 0;
            for (JobRow* r : panel.rows()) {
                auto* bar = r->findChild<JobBar*>("jobBar");
                auto* action = r->findChild<QLabel*>("jobAction");
                CHECK(bar && action && action->text() == r->job()->verb());
                if (bar && r->job()->state() == Job::Done)   // finished: the whole job alone, full
                    CHECK(bar->text() == "Done" && bar->topPart() == -1 && bar->bottomPart() == 1000);
                widest = qMax(widest, r->textWidth());
            }
            const int column = panel.rows().first()->findChild<QLabel*>("jobRoute")->maximumWidth();
            for (JobRow* r : panel.rows())   // one text column for all rows: the longest text so far fits
                CHECK(r->findChild<QLabel*>("jobRoute")->maximumWidth() == column && column >= widest);
            CHECK(Job::verb(Job::Delete, true) == "Trash" && Job::verb(Job::Copy, false) == "Copy");
            {   // two parts, one, or words only
                JobBar two;
                two.setParts(250, 600, "Running 60%");
                CHECK(two.topPart() == 250 && two.bottomPart() == 600 && two.text() == "Running 60%");
                two.setParts(250, 600, QString());   // the pixels without the words
                two.resize(120, 18);
                const QImage both = two.grab().toImage();
                const QColor topRow = both.pixelColor(10, 5), bottomRow = both.pixelColor(10, 13), right = both.pixelColor(100, 5);
                CHECK(topRow == bottomRow && topRow != right);   // both filled at the left; nothing at the right of the top
                CHECK(both.pixelColor(50, 13) == bottomRow && both.pixelColor(50, 5) == right);   // 40 %: only the bottom part
                two.setParts(-1, -1, "Scanning");
                CHECK(two.topPart() == -1 && two.bottomPart() == -1);
            }
            // a long file name is cut in the middle: its extension stays
            ElidedLabel file(QString(200, 'x') + ".docx", Qt::ElideMiddle);
            file.resize(120, 20);
            file.show();   // resize events come only to a shown widget
            CHECK(file.text().endsWith("docx") && file.text().startsWith("xx") && file.text().contains(QChar(0x2026)) && file.toolTip() == file.fullText());
            file.resize(file.fullWidth(), 20);
            CHECK(file.text() == file.fullText() && file.toolTip().isEmpty());
        }
        // from the config
        DisplayConfig dc;
        CHECK(dc.jobsShown == 20 && dc.logEntries == 1000);
        dc.jobsShown = 7;
        dc.logEntries = 50;
        const DisplayConfig back = DisplayConfig::fromJson(dc.toJson());
        CHECK(back.jobsShown == 7 && back.logEntries == 50);
        CHECK(DisplayConfig::fromJson(QJsonObject{{"jobs", QJsonObject{{"shown", 0}}}}).jobsShown == 1);
        back.applyGlobal();
        CHECK(JobQueue::instance().maxShown() == 7 && FileLog::maxEntries() == 50);
        FileLog::setMaxEntries(1000);
    }

    // ------------------------------------------------------------ the file action log
    {
        const QList<FileLog::Entry> log = FileLog::entries();
        CHECK(!log.isEmpty());
        bool sawCopy = false, sawSkip = false, sawDelete = false, sawCancel = false;
        for (const FileLog::Entry& e : log) {
            if (e.action == "copy" && e.result == "ok" && e.source == R + "/src/f0.txt" && e.dest == R + "/dst/f0.txt") sawCopy = true;
            if (e.action == "copy" && e.result == "skipped") sawSkip = true;
            if (e.action == "delete" && e.result == "ok" && e.source == R + "/dst/f0.txt" && e.dest.isEmpty()) sawDelete = true;
            if (e.result == "cancelled") sawCancel = true;
        }
        CHECK(sawCopy && sawSkip && sawDelete && sawCancel);
        // a failure carries its message
        auto* bad = new Job(Job::Copy, {R + "/nope.txt"}, R + "/dst");
        QEventLoop l3;
        QObject::connect(bad, &Job::finished, &l3, &QEventLoop::quit, Qt::QueuedConnection);
        JobQueue::instance().enqueue(bad);
        l3.exec();
        const FileLog::Entry last = FileLog::entries().last();
        CHECK(last.source == R + "/nope.txt" && last.result == "failed" && !last.message.isEmpty());
        // kept on disk: a fresh load reads the same entries (paths with tabs survive)
        FileLog::add("rename", R + "/a\tb", R + "/c", "ok");
        const int n = int(FileLog::entries().size());
        FileLog::setLogFile(QString());
        CHECK(FileLog::entries().isEmpty());
        FileLog::setLogFile(R + "/log/file_actions.log");
        CHECK(FileLog::entries().size() == n);
        CHECK(FileLog::entries().last().source == R + "/a\tb");
        // the oldest go when there are too many
        FileLog::setMaxEntries(10);
        for (int i = 0; i < 25; ++i) FileLog::add("copy", QString("/s%1").arg(i), "/d", "ok");
        CHECK(FileLog::entries().size() == 10 && FileLog::entries().first().source == "/s15");
        FileLog::setLogFile(QString());
        FileLog::setLogFile(R + "/log/file_actions.log");
        CHECK(FileLog::entries().size() == 10 && FileLog::entries().last().source == "/s24");
        FileLog::add("move", "/x/failing", "/y/failing", "failed", "disk full");

        // the window: newest first, columns, filter, problems only, copy text
        FileLogWindow* w = FileLogWindow::showWindow();
        QCoreApplication::processEvents();
        QTableView* t = w->table();
        CHECK(t->model()->columnCount() == 5);
        CHECK(t->model()->headerData(0, Qt::Horizontal).toString() == "Time");
        CHECK(t->model()->headerData(4, Qt::Horizontal).toString() == "Result");
        CHECK(t->model()->rowCount() == 10);   // at most 10 kept
        CHECK(t->model()->index(0, 1).data().toString() == "Move");
        CHECK(t->model()->index(0, 2).data().toString() == QDir::toNativeSeparators("/x/failing"));
        CHECK(t->model()->index(0, 3).data().toString() == QDir::toNativeSeparators("/y/failing"));
        CHECK(t->model()->index(0, 4).data().toString() == "Failed: disk full");
        CHECK(t->model()->index(1, 4).data().toString() == "OK");
        w->findChild<QComboBox*>("logWhich")->setCurrentIndex(1);   // only problems
        CHECK(t->model()->rowCount() == 1);
        w->findChild<QComboBox*>("logWhich")->setCurrentIndex(0);
        w->findChild<QLineEdit*>("logFilter")->setText("s2");
        CHECK(t->model()->rowCount() == 5);   // s20..s24
        CHECK(w->findChild<QLabel*>("logCount")->text().contains("of 10"));
        t->selectRow(0);
        CHECK(w->selectionText().startsWith(t->model()->index(0, 0).data().toString() + "\tCopy\t"));
        // new entries show up while it is open
        FileLog::add("copy", "/s29", "/d", "ok");
        QCoreApplication::processEvents();
        CHECK(t->model()->rowCount() == 6);
        FileLog::clear();
        QCoreApplication::processEvents();
        CHECK(t->model()->rowCount() == 0);

        // the window is "Log": File Actions first and shown, Output second
        CHECK(w->windowTitle() == "Log");
        CHECK(w->tabs()->count() == 2 && w->tabs()->currentIndex() == FileLogWindow::FileActions);
        CHECK(w->tabs()->tabText(0) == "File Actions" && w->tabs()->tabText(1) == "Output");
        // Output: lines written before and while it is open, oldest first; levels marked
        Messages::clear();
        Messages::add("first line");
        Messages::add("disk is gone", Messages::Level::Error);
        QCoreApplication::processEvents();
        QString out = w->output()->toPlainText();
        CHECK(out.contains("first line") && out.contains("Error: disk is gone") && out.indexOf("first") < out.indexOf("disk"));
        CHECK(w->tabs()->currentIndex() == FileLogWindow::FileActions);   // add() does not switch
        // from another thread
        std::thread([] { Messages::add("from a worker", Messages::Level::Warning); }).join();
        QCoreApplication::processEvents();
        CHECK(w->output()->toPlainText().contains("Warning: from a worker"));
        CHECK(Messages::lines().size() == 3);
        // report(): the window comes up on Output
        FileLogWindow::followReports();
        Messages::report("it did not work");
        QCoreApplication::processEvents();
        CHECK(w->tabs()->currentIndex() == FileLogWindow::Output);
        CHECK(w->output()->toPlainText().contains("Error: it did not work"));
        // Copy (no selection): all; Clear empties it
        w->findChild<QPushButton*>("outputCopy")->click();
        CHECK(QApplication::clipboard()->text() == w->output()->toPlainText());
        w->findChild<QPushButton*>("outputClear")->click();
        QCoreApplication::processEvents();
        CHECK(w->output()->toPlainText().isEmpty() && Messages::lines().isEmpty());
        w->close();
        QCoreApplication::processEvents();
        // a new window starts on File Actions, and shows what was written while it was closed
        Messages::add("while closed");
        w = FileLogWindow::showWindow();
        QCoreApplication::processEvents();
        CHECK(w->tabs()->currentIndex() == FileLogWindow::FileActions);
        CHECK(w->output()->toPlainText().contains("while closed"));
        CHECK(FileLogWindow::showWindow(FileLogWindow::Output) == w && w->tabs()->currentIndex() == FileLogWindow::Output);
        w->close();
        QCoreApplication::processEvents();
    }

    return testResult(failures, "all queue tests passed");
}
