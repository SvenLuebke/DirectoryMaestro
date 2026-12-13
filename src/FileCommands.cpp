// File operation commands: copy, move, delete, rename. They only gather the
// arguments; the work happens in a Job on the queue.
#include "BatchRename.h"
#include "CommandRegistry.h"
#include "FilePane.h"
#include "FindResults.h"
#include "DisplayConfig.h"
#include "FileLog.h"
#include "ConflictDialog.h"
#include "FolderSize.h"
#include "PathEdit.h"
#include "InternalCommands.h"
#include "FileClipboard.h"
#include "Platform.h"
#include <QClipboard>
#include "FolderTab.h"
#include "Job.h"
#include "JobQueue.h"
#include "Window.h"
#include "Sftp.h"
#include "Archive.h"
#include "Async.h"

#include <QApplication>
#include <QCoreApplication>

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLocale>
#include <QPointer>
#include <memory>
#include <QMessageBox>
#include <QPushButton>

// Re-reads every remote folder shown with this URL (local folders are watched by the system).
static void refreshRemote(const QString& dirUrl)
{
    for (QWidget* w : QApplication::allWidgets())
        if (auto* p = qobject_cast<FilePane*>(w); p && p->isRemote() && p->path() == dirUrl) p->refresh();
}

// A quick operation on a server (rename, new folder) on a worker thread, then the folder is re-read.
void runRemote(Window* l, const QString& url, const QString& failText,
               std::function<bool(Remote::Connection*, const QString& path, QString* err)> op)
{
    QPointer<Window> lp(l);
    Async::run(l, [url, op] {
        QString err;
        const Remote::Location loc = Remote::Location::parse(url);
        auto c = Remote::Connection::shared(loc, &err);
        if (c && !op(c.get(), loc.path, &err) && err.isEmpty()) err = QObject::tr("failed");
        return err;
    }, [lp, url, failText](QString err) {
        if (!err.isEmpty() && lp) lp->showMessage(failText + QStringLiteral(": ") + err);
        refreshRemote(Remote::parentOf(url));
    });
}

// Archives are read-only: changing commands stop with a message there.
static bool refuseInArchive(Window* l, FilePane* p)
{
    if (!p || !p->isArchive()) return false;
    l->showMessage(Archive::readOnlyMessage());
    return true;
}

static bool pickDestination(Window* l, QString* out)
{
    if (FilePane* d = l->dest()) { *out = d->path(); return true; }
    // Single-pane layout: no destination pane, so ask.
    const QString start = l->source()->isRemote() ? QDir::homePath() : l->source()->path();
    const QString dir = QFileDialog::getExistingDirectory(l, QObject::tr("Choose destination folder"), start);
    if (dir.isEmpty()) return false;
    *out = dir;
    return true;
}

// args: {"to": folder} instead of the destination, {"here": true} = into the source folder
// (copies get a new name), {"files": [...]} instead of the selection
static void transfer(Window* l, Job::Type type, const QVariantMap& args = {})
{
    FilePane* src = l->source();
    if (!src) return;
    QStringList sources = args.contains("files") ? args.value("files").toStringList() : src->selectedOrCurrentPaths();
    if (sources.size() == 1 && sources.first().contains('|')) sources = sources.first().split('|', Qt::SkipEmptyParts);
    if (sources.isEmpty()) { l->showMessage(QObject::tr("Nothing selected")); return; }
    QString dest = args.value("to").toString();
    if (args.value("here").toBool()) dest = src->path();
    if (!dest.isEmpty()) {
        if (const QString a = PathAliases::resolve(dest); !a.isEmpty()) dest = a;
        if (!Remote::isRemote(dest)) dest = QDir::cleanPath(QDir::fromNativeSeparators(PathAliases::expandTarget(dest)));
    } else if (!pickDestination(l, &dest)) return;
    if (FindResults::isResults(dest)) { l->showMessage(FindResults::notAFolderMessage()); return; }
    if (Archive::isInside(dest)) { l->showMessage(Archive::readOnlyMessage()); return; }
    if (type == Job::Move && src->isArchive()) type = Job::Copy;   // the archive keeps its items
    const bool same = Remote::isRemote(dest) || Remote::isRemote(src->path())
                          ? dest == src->path()
                          : QFileInfo(dest).absoluteFilePath() == QFileInfo(src->path()).absoluteFilePath();
    if (type == Job::Move && same && !args.value("here").toBool()) {
        l->showMessage(QObject::tr("Source and destination are the same folder"));
        return;
    }
    JobQueue::instance().enqueue(new Job(type, sources, dest));
    l->showJobs();
}

static void remove(Window* l, bool toTrash, bool confirm = true)
{
    FilePane* src = l->source();
    if (!src) return;
    if (refuseInArchive(l, src)) return;
    const QStringList sources = src->selectedOrCurrentPaths();
    if (sources.isEmpty()) { l->showMessage(QObject::tr("Nothing selected")); return; }

    const bool remote = Remote::isRemote(sources.first());
    if (remote) toTrash = false;   // a server has no trash: always asks, deletes for good
    const QString what = sources.size() == 1 ? QStringLiteral("\"%1\"").arg(remote ? Remote::fileName(sources.first()) : QFileInfo(sources.first()).fileName())
                                             : QObject::tr("%n items", nullptr, sources.size());
    if (!confirm) {   // "args": {"confirm": false}: a button that was set up to delete without asking
        JobQueue::instance().enqueue(new Job(Job::Delete, sources, {}, toTrash));
        l->showJobs();
        return;
    }
    QMessageBox box(l);
    box.setWindowTitle(toTrash ? QObject::tr("Move to Trash") : QObject::tr("Delete Permanently"));
    box.setIcon(toTrash ? QMessageBox::Question : QMessageBox::Warning);
    box.setText(toTrash ? QObject::tr("Move %1 to the trash?").arg(what)
                        : QObject::tr("Permanently delete %1?").arg(what));
    if (!toTrash) box.setInformativeText(remote ? QObject::tr("The server has no trash. This cannot be undone.")
                                                : QObject::tr("This cannot be undone."));
    auto* yes = box.addButton(toTrash ? QObject::tr("Move to Trash") : QObject::tr("Delete"), QMessageBox::AcceptRole);
    auto* no = box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(toTrash ? yes : no);
    box.setEscapeButton(no);
    box.exec();
    if (box.clickedButton() != yes) return;

    JobQueue::instance().enqueue(new Job(Job::Delete, sources, {}, toTrash));
    l->showJobs();
}

static void renameItem(Window* l, FilePane* p, const QString& src, const QString& name);

// Change Name after a conflict: the name editor again, holding the name that was typed (in the file
// display when renaming happens there, else the Rename dialog).
static void renameAgain(Window* l, FilePane* p, const QString& src, const QString& typed)
{
    if (p && DisplayConfig::load().renameInPlace) {
        p->selectPath(src);
        if (QDir::cleanPath(p->currentItemPath()) == QDir::cleanPath(src) && p->startRename(typed)) return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(l, QObject::tr("Rename"), QObject::tr("New name:"), QLineEdit::Normal, typed, &ok);
    if (ok) renameItem(l, p, src, name.trimmed());
}

// Renames one item (local or on a server) to a new name in the same folder, then selects it.
static void renameItem(Window* l, FilePane* p, const QString& src, const QString& name)
{
    const QString old = Vfs::fileName(src);
    if (name.isEmpty() || name == old) return;
    if (name.contains('/')
#ifdef Q_OS_WIN
        || name.contains('\\')
#endif
        ) { l->showMessage(QObject::tr("A name cannot contain \"/\"")); return; }
    if (Remote::isRemote(src)) {
        const QString target = Remote::Location::parse(Remote::join(Remote::parentOf(src), name)).path;
        const QString targetUrl = Remote::join(Remote::parentOf(src), name);
        runRemote(l, src, QObject::tr("Could not rename \"%1\"").arg(old),
                  [target, src, targetUrl](Remote::Connection* c, const QString& path, QString* err) {
                      bool ok;
                      if (c->lstat(target)) { *err = QObject::tr("\"%1\" already exists").arg(target.mid(target.lastIndexOf('/') + 1)); ok = false; }
                      else ok = c->rename(path, target, err);
                      FileLog::add(QStringLiteral("rename"), src, targetUrl, ok ? QStringLiteral("ok") : QStringLiteral("failed"), ok ? QString() : *err);
                      return ok;
                  });
        return;
    }
    const QFileInfo fi(src);
    const QString target = fi.absolutePath() + '/' + name;
#ifdef Q_OS_WIN
    // "a.txt" -> "A.txt" "exists" on a case-insensitive filesystem but is a valid rename
    const bool caseOnly = QString::compare(fi.fileName(), name, Qt::CaseInsensitive) == 0;
#else
    const bool caseOnly = false;
#endif
    QString note;
    if (!caseOnly && (QFileInfo::exists(target) || QFileInfo(target).isSymLink())) {
        // the name is taken: old and new file one above the other; overwriting is asked twice
        RenameConflictDialog dlg(fi.absoluteFilePath(), target, l);
        dlg.exec();
        if (dlg.answer() == RenameConflictDialog::ChangeName) { renameAgain(l, p, src, name); return; }
        if (dlg.answer() != RenameConflictDialog::Overwrite) return;
        if (!QFile::moveToTrash(target)) {
            const QString msg = QObject::tr("Could not move \"%1\" to the trash: nothing was renamed").arg(name);
            FileLog::add(QStringLiteral("rename"), src, target, QStringLiteral("failed"), msg);
            l->showMessage(msg);
            return;
        }
        note = QObject::tr("overwrote \"%1\" (now in the trash)").arg(name);
    }
    if (!QDir().rename(fi.absoluteFilePath(), target)) {
        FileLog::add(QStringLiteral("rename"), src, target, QStringLiteral("failed"));
        l->showMessage(QObject::tr("Could not rename \"%1\"").arg(fi.fileName()));
    } else {
        FileLog::add(QStringLiteral("rename"), src, target, QStringLiteral("ok"), note);
        Undo::push(Undo::make(Undo::Rename, {{fi.absoluteFilePath(), target}}));
        FindResults::renamed(fi.absoluteFilePath(), QFileInfo(target).absoluteFilePath());   // results tabs keep it
        if (p) p->selectPath(target);
    }
}

// Starts the walks and reports when the last one is done: one folder with its numbers, several
// with their total.
static void getFolderSize(Window* l, const QString& only)
{
    FilePane* p = l->source();
    QStringList dirs;
    if (!only.isEmpty()) dirs << only;
    else if (p) {
        for (const QString& s : p->selectedPaths())
            if (p->isFolder(s)) dirs << s;
        if (dirs.isEmpty() && !p->isResults()) dirs << p->path();
    }
    if (dirs.isEmpty()) return;
    l->showMessage(dirs.size() == 1 ? QObject::tr("Calculating the size of %1...").arg(Vfs::fileName(dirs.first()))
                                    : QObject::tr("Calculating the size of %n folder(s)...", nullptr, int(dirs.size())), 0);

    // collects the results of this request; deletes itself after the last one
    auto* ctx = new QObject(l);
    auto waiting = std::make_shared<QStringList>(dirs);
    auto total = std::make_shared<FolderSize::Result>();
    auto failed = std::make_shared<int>(0);
    QPointer<Window> lp(l);
    QObject::connect(FolderSize::notifier(), &FolderSize::Notifier::finished, ctx,
                     [ctx, waiting, total, failed, lp, dirs](const QString& path, const FolderSize::Result& r) {
        if (!waiting->removeOne(path)) return;
        if (r.ok()) {
            total->bytes += r.bytes;
            total->files += r.files;
            total->dirs += r.dirs;
            total->unreadable += r.unreadable;
        } else {
            ++*failed;
            if (dirs.size() == 1) *total = r;
        }
        if (!waiting->isEmpty()) return;
        if (lp) {
            QString msg;
            if (dirs.size() == 1) msg = FolderSize::summary(path, *total);
            else {
                msg = QObject::tr("%n folder(s): %1 in %2 file(s)", nullptr, int(dirs.size()))
                          .arg(FolderSize::sizeText(total->bytes), QLocale().toString(total->files));
                if (*failed) msg += QStringLiteral(", ") + QObject::tr("%n could not be read", nullptr, *failed);
            }
            lp->showMessage(msg, 15000);
        }
        ctx->deleteLater();
    });
    for (const QString& d : dirs) FolderSize::start(d);
}

void registerFileCommands(CommandRegistry& r)
{
    using Args = const QVariantMap&;
    auto add = [&r](const QString& id, const QString& text, const QString& icon, std::function<void(Window*, Args)> fn) {
        r.add(Command{id, QCoreApplication::translate("Commands", text.toUtf8().constData()), icon, false, std::move(fn)});
    };

    add("file.copy", QT_TRANSLATE_NOOP("Commands", "Copy to Destination"), "edit-copy", [](Window* l, Args a) { transfer(l, Job::Copy, a); });
    add("file.move", QT_TRANSLATE_NOOP("Commands", "Move to Destination"), "builtin:move", [](Window* l, Args a) { transfer(l, Job::Move, a); });
    add("file.delete", QT_TRANSLATE_NOOP("Commands", "Move to Trash"), "edit-delete", [](Window* l, Args a) { remove(l, true, a.value("confirm", true).toBool()); });
    add("file.deletePermanent", QT_TRANSLATE_NOOP("Commands", "Delete Permanently"), "edit-delete-shred", [](Window* l, Args a) { remove(l, false, a.value("confirm", true).toBool()); });
    // Batch rename: pattern / find & replace / case for the selection, with a preview.
    add("file.batchRename", QT_TRANSLATE_NOOP("Commands", "Batch Rename..."), "edit-rename", [](Window* l, Args) {
        FilePane* p = l->source();
        if (!p) return;
        const QStringList sel = p->selectedOrCurrentPaths();
        if (sel.isEmpty()) { l->showMessage(QObject::tr("Select the items to rename")); return; }
        if (refuseInArchive(l, p)) return;
        if (p->isRemote()) { l->showMessage(QObject::tr("Batch rename works on local folders only (for now)")); return; }
        BatchRenameDialog dlg(sel, l);
        if (dlg.exec() == QDialog::Accepted) l->showMessage(QObject::tr("%n item(s) renamed", nullptr, int(sel.size())));
    });
    // The paths as text: {"paths": [...]} (a context menu's items), else the selection
    add("edit.copyPath", QT_TRANSLATE_NOOP("Commands", "Copy Path"), "edit-copy-path", [](Window* l, Args a) {
        QStringList paths = a.value("paths").toStringList();
        if (paths.isEmpty() && a.value("paths").typeId() == QMetaType::QString) paths = QStringList{a.value("paths").toString()};
        paths.removeAll(QString());
        if (paths.isEmpty()) if (FilePane* p = l->source()) paths = p->selectedOrCurrentPaths();
        if (paths.isEmpty()) return;
        QStringList native;
        for (const QString& s : std::as_const(paths)) native << FilePane::displayPath(s);
        QApplication::clipboard()->setText(native.join('\n'));
    });
    // Files on the system clipboard (also to and from Explorer / other file managers)
    add("edit.copyFiles", QT_TRANSLATE_NOOP("Commands", "Copy Files"), "edit-copy", [](Window* l, Args) {
        FilePane* p = l->source();
        if (!p) return;
        const QStringList sel = p->selectedOrCurrentPaths();
        if (sel.isEmpty()) { l->showMessage(QObject::tr("Select the items to copy")); return; }
        FileClipboard::put(sel, false);
        l->showMessage(QObject::tr("%n item(s) copied to the clipboard", nullptr, int(sel.size())));
    });
    add("edit.cutFiles", QT_TRANSLATE_NOOP("Commands", "Cut Files"), "edit-cut", [](Window* l, Args) {
        FilePane* p = l->source();
        if (!p) return;
        const QStringList sel = p->selectedOrCurrentPaths();
        if (sel.isEmpty()) { l->showMessage(QObject::tr("Select the items to cut")); return; }
        if (refuseInArchive(l, p)) return;
        FileClipboard::put(sel, true);
        l->showMessage(QObject::tr("%n item(s) cut: paste them where they should go", nullptr, int(sel.size())));
    });
    // into the SOURCE folder; {"dir": ...} pastes elsewhere
    add("edit.paste", QT_TRANSLATE_NOOP("Commands", "Paste Files"), "edit-paste", [](Window* l, Args a) {
        FilePane* p = l->source();
        const QString target = a.value("dir").toString().isEmpty() ? (p ? p->pasteTarget() : QString()) : a.value("dir").toString();
        if (target.isEmpty() || FindResults::isResults(target)) {
            if (p && p->isResults()) l->showMessage(FindResults::notAFolderMessage());
            return;
        }
        const FileClipboard::Content c = FileClipboard::current();
        if (c.paths.isEmpty()) { l->showMessage(QObject::tr("The clipboard holds no files")); return; }
        if (Archive::isInside(target)) { l->showMessage(Archive::readOnlyMessage()); return; }
        QStringList real;
        for (const QString& s : c.paths) {
            // cut and pasted into the folder it is in: nothing to do
            const QString parent = Vfs::isVirtual(s) ? Vfs::parentOf(s) : QFileInfo(s).absolutePath();
            if (c.cut && (Remote::isRemote(target) ? parent == target
                                                   : Platform::pathsEqual(parent, QFileInfo(target).absoluteFilePath()))) continue;
            real << s;
        }
        if (real.isEmpty()) return;
        JobQueue::instance().enqueue(new Job(c.cut ? Job::Move : Job::Copy, real, target));
        if (c.cut) QApplication::clipboard()->clear();   // like Explorer: what was cut is pasted once
        l->showJobs();
    });

    // The size of everything inside the selected folders (or the folder shown when no folder is
    // selected), on a worker thread. The result shows in the Size column and in the status bar.
    // {"path": ...} sizes that folder.
    add("file.getFolderSize", QT_TRANSLATE_NOOP("Commands", "Get Folder Size"), "drive-harddisk", [](Window* l, Args a) {
        getFolderSize(l, a.value("path").toString());
    });

    // F2: the name editor in the file display (Preferences > File Displays > Renaming), else a dialog.
    // With {"name": ...} (and optionally {"path": ...}) it renames straight away: the in-place editor
    // and scripts use that.
    add("file.rename", QT_TRANSLATE_NOOP("Commands", "Rename..."), "edit-rename", [](Window* l, Args a) {
        FilePane* p = l->source();
        if (!p) return;
        QStringList sel = p->selectedOrCurrentPaths();
        if (a.contains("path")) sel = {a.value("path").toString()};
        if (sel.isEmpty()) return;
        if (Archive::isInside(sel.first())) { l->showMessage(Archive::readOnlyMessage()); return; }
        if (sel.size() > 1) { l->runCommand("file.batchRename", {}); return; }   // several: batch rename
        const QString src = sel.first();
        QString name = a.value("name").toString();
        if (name.isEmpty()) {
            if (DisplayConfig::load().renameInPlace && !a.value("dialog").toBool()) {
                // only when the item is the one being edited (a single selected item = the current one)
                const QString cur = p->currentItemPath();
                if (!cur.isEmpty() && QDir::cleanPath(cur) == QDir::cleanPath(src) && p->startRename()) return;
            }
            const QString old = Vfs::fileName(src);
            bool ok = false;
            name = QInputDialog::getText(l, QObject::tr("Rename"), QObject::tr("New name:"), QLineEdit::Normal, old, &ok);
            if (!ok) return;
        }
        renameItem(l, p, src, name.trimmed());
    });
}
