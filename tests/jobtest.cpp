// Headless tests for the Job engine (copy / move / delete / conflicts).
#include "../src/Job.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>
#include <filesystem>
#include <system_error>

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { std::printf("FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

static void write(const QString& p, const QByteArray& data)
{
    QDir().mkpath(QFileInfo(p).absolutePath());
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly)) { std::printf("cannot write %s\n", qPrintable(p)); ++failures; return; }
    f.write(data);
}
static QByteArray read(const QString& p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

static Job::State runJob(Job::Type t, const QStringList& src, const QString& dst, Job::Conflict answer = Job::Skip,
                         bool trash = false, int* asked = nullptr)
{
    Job job(t, src, dst, trash);
    job.run([&](const QString&, const QString&) { if (asked) ++*asked; return answer; });
    return job.state();
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    const QString R = tmp.path();

    // ---- build a source tree: big file (multi-chunk), nested dirs, hidden file, symlink
    QByteArray big(3 * 1024 * 1024 + 123, 'x');
    for (int i = 0; i < big.size(); i += 4099) big[i] = char(i & 0xff);
    write(R + "/src/tree/a.txt", "hello");
    write(R + "/src/tree/sub/deep/b.bin", big);
    write(R + "/src/tree/.hidden", "h");
    QDir().mkpath(R + "/src/tree/emptydir");
    // Symlinks need a privilege on Windows (developer mode or admin); test them only where we can create them.
    std::error_code linkErr;
    std::filesystem::create_symlink("a.txt", std::filesystem::path((R + "/src/tree/link").toStdString()), linkErr);
    const bool haveLinks = !linkErr;
#ifndef Q_OS_WIN
    QFile::setPermissions(R + "/src/tree/a.txt", QFile::permissions(R + "/src/tree/a.txt") | QFileDevice::ExeOwner);
#endif

    // ---- copy
    QDir().mkpath(R + "/dst1");
    CHECK(runJob(Job::Copy, {R + "/src/tree"}, R + "/dst1") == Job::Done);
    CHECK(read(R + "/dst1/tree/a.txt") == "hello");
    CHECK(read(R + "/dst1/tree/sub/deep/b.bin") == big);
    CHECK(read(R + "/dst1/tree/.hidden") == "h");
    CHECK(QFileInfo(R + "/dst1/tree/emptydir").isDir());
    if (haveLinks) {
        CHECK(QFileInfo(R + "/dst1/tree/link").isSymLink());
        CHECK(QFile::symLinkTarget(R + "/dst1/tree/link") == QFileInfo(R + "/dst1/tree/a.txt").absoluteFilePath());
    }
#ifndef Q_OS_WIN   // the executable bit only exists on Unix
    CHECK(QFile::permissions(R + "/dst1/tree/a.txt") & QFileDevice::ExeOwner);
#endif
    CHECK(QFileInfo(R + "/dst1/tree/a.txt").lastModified() == QFileInfo(R + "/src/tree/a.txt").lastModified());
    CHECK(QFileInfo(R + "/src/tree").exists());   // source untouched

    // ---- conflict: skip / overwrite / keep both / abort, and the "all" variants
    write(R + "/src/c.txt", "NEW");
    write(R + "/dst1/c.txt", "OLD");
    int asked = 0;
    CHECK(runJob(Job::Copy, {R + "/src/c.txt"}, R + "/dst1", Job::Skip, false, &asked) == Job::Done);
    CHECK(asked == 1 && read(R + "/dst1/c.txt") == "OLD");
    CHECK(runJob(Job::Copy, {R + "/src/c.txt"}, R + "/dst1", Job::Overwrite) == Job::Done);
    CHECK(read(R + "/dst1/c.txt") == "NEW");
    write(R + "/dst1/c.txt", "OLD");
    CHECK(runJob(Job::Copy, {R + "/src/c.txt"}, R + "/dst1", Job::KeepBoth) == Job::Done);
    CHECK(read(R + "/dst1/c.txt") == "OLD" && read(R + "/dst1/c (copy).txt") == "NEW");
    CHECK(runJob(Job::Copy, {R + "/src/c.txt"}, R + "/dst1", Job::Abort) == Job::Cancelled);

    // merge into existing tree with OverwriteAll: asks only once for many conflicts
    asked = 0;
    CHECK(runJob(Job::Copy, {R + "/src/tree"}, R + "/dst1", Job::OverwriteAll, false, &asked) == Job::Done);
    CHECK(asked == 1);

    // ---- copy onto itself -> keep both, no question
    asked = 0;
    CHECK(runJob(Job::Copy, {R + "/src/c.txt"}, R + "/src", Job::Abort, false, &asked) == Job::Done);
    CHECK(asked == 0 && read(R + "/src/c (copy).txt") == "NEW");

    // ---- copy folder into itself must fail, not recurse forever
    CHECK(runJob(Job::Copy, {R + "/src/tree"}, R + "/src/tree/sub") == Job::Failed);

    // ---- a folder written with a trailing slash ("keep/") is the folder itself: moved into the folder it is
    //      already in, nothing happens (it once lost the folder: its contents went up, the folder was removed)
    QDir().mkpath(R + "/slash/keep");
    { QFile f(R + "/slash/keep/k.txt"); CHECK(f.open(QIODevice::WriteOnly) && f.write("K") == 1); }
    runJob(Job::Move, {R + "/slash/keep/"}, R + "/slash");
    CHECK(read(R + "/slash/keep/k.txt") == "K" && !QFileInfo::exists(R + "/slash/k.txt"));
    QDir().mkpath(R + "/slash2");
    CHECK(runJob(Job::Move, {R + "/slash/keep/"}, R + "/slash2") == Job::Done);
    CHECK(read(R + "/slash2/keep/k.txt") == "K" && !QFileInfo::exists(R + "/slash/keep"));

    // ---- move (same filesystem = rename)
    QDir().mkpath(R + "/dst2");
    CHECK(runJob(Job::Move, {R + "/dst1/tree"}, R + "/dst2") == Job::Done);
    CHECK(!QFileInfo(R + "/dst1/tree").exists());
    CHECK(read(R + "/dst2/tree/sub/deep/b.bin") == big);
    if (haveLinks) CHECK(QFileInfo(R + "/dst2/tree/link").isSymLink());

    // ---- move into an existing folder (merge) with a skipped conflict: source keeps the skipped file
    write(R + "/m/src/keep.txt", "src-keep");
    write(R + "/m/src/move.txt", "src-move");
    write(R + "/m/dst/src/keep.txt", "dst-keep");
    CHECK(runJob(Job::Move, {R + "/m/src"}, R + "/m/dst", Job::Skip) == Job::Done);
    CHECK(read(R + "/m/dst/src/keep.txt") == "dst-keep");
    CHECK(read(R + "/m/dst/src/move.txt") == "src-move");
    CHECK(QFileInfo(R + "/m/src/keep.txt").exists());      // skipped -> stays
    CHECK(!QFileInfo(R + "/m/src/move.txt").exists());     // moved -> gone

    // ---- permanent delete
    CHECK(runJob(Job::Delete, {R + "/dst2/tree", R + "/dst1/c.txt"}, {}) == Job::Done);
    CHECK(!QFileInfo(R + "/dst2/tree").exists() && !QFileInfo(R + "/dst1/c.txt").exists());

    // ---- delete of a missing file reports failure
    CHECK(runJob(Job::Delete, {R + "/nope"}, {}) == Job::Failed);

    // ---- read-only source file can still be copied
    write(R + "/ro/f", "ro");
    QFile::setPermissions(R + "/ro/f", QFileDevice::ReadOwner);
    QDir().mkpath(R + "/ro2");
    CHECK(runJob(Job::Copy, {R + "/ro/f"}, R + "/ro2") == Job::Done);
    CHECK(read(R + "/ro2/f") == "ro");
    // let the temp dir clean up after itself (read-only files cannot be deleted on Windows)
    QFile::setPermissions(R + "/ro/f", QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    QFile::setPermissions(R + "/ro2/f", QFileDevice::ReadOwner | QFileDevice::WriteOwner);

    // ---- progress of the file being copied (the Jobs panel's upper bar) and "more than one file"
    {
        QDir().mkpath(R + "/prog1");
        Job one(Job::Copy, {R + "/src/tree/sub/deep/b.bin"}, R + "/prog1");
        bool inRange = true;   // whenever it reports: 0 <= file done <= file size
        QObject::connect(&one, &Job::changed, [&] { inRange = inRange && one.fileDone() >= 0 && one.fileDone() <= one.fileSize(); });
        one.run(nullptr);
        CHECK(one.state() == Job::Done && inRange);
        CHECK(!one.manyFiles());   // one file: one bar
        CHECK(one.fileSize() == big.size() && one.fileDone() == big.size());

        QDir().mkpath(R + "/prog2");
        Job tree(Job::Copy, {R + "/src/tree"}, R + "/prog2");
        inRange = true;
        qint64 biggest = 0;
        QObject::connect(&tree, &Job::changed, [&] {
            inRange = inRange && tree.fileDone() >= 0 && tree.fileDone() <= tree.fileSize() && tree.fileDone() <= tree.done();
            biggest = qMax(biggest, tree.fileSize());
        });
        tree.run(nullptr);
        CHECK(tree.state() == Job::Done && inRange);
        CHECK(tree.manyFiles());   // a folder: a second bar for the whole job
        CHECK(tree.fileDone() == tree.fileSize() && tree.done() == tree.total());   // the last file is complete
        CHECK(biggest <= big.size());

        QDir().mkpath(R + "/prog3");
        write(R + "/src/two1.txt", "1");
        write(R + "/src/two2.txt", "22");
        Job two(Job::Copy, {R + "/src/two1.txt", R + "/src/two2.txt"}, R + "/prog3");
        two.run(nullptr);
        CHECK(two.manyFiles() && two.fileSize() == 2 && two.fileDone() == 2);   // two items: many; the last was 2 bytes

        // a move inside one drive is a rename: no bytes of a file to follow
        Job mv(Job::Move, {R + "/prog3/two1.txt"}, R + "/prog1");
        mv.run(nullptr);
        CHECK(mv.state() == Job::Done && mv.fileSize() == 0 && !mv.manyFiles());
    }

    // ---- cancel before start via flag
    {
        Job j(Job::Copy, {R + "/src/tree"}, R + "/dst3");
        QDir().mkpath(R + "/dst3");
        j.cancel();
        j.run(nullptr);
        CHECK(j.state() == Job::Cancelled);
    }

    std::printf(failures ? "%d FAILURE(S)\n" : "all job tests passed\n", failures);
    return failures ? 1 : 0;
}
