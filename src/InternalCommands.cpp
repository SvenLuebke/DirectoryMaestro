// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Platform.h"
#include "Utils.h"
#include "AdminMode.h"
#include "InternalCommands.h"
#include "AboutDialog.h"
#include "SingleWindow.h"
#include "FindPanel.h"
#include "SettingsSets.h"
#include "Layouts.h"
#include "Archive.h"
#include "Async.h"
#include "CommandRegistry.h"
#include "DisplayConfig.h"
#include "FileClipboard.h"
#include "FileLog.h"
#include "FilePane.h"
#include "FileModel.h"
#include <QTimer>
#include "Icons.h"
#include "Job.h"
#include "JobQueue.h"
#include "Window.h"
#include "ToolDialogs.h"
#include "ComparePanel.h"
#include "FindResults.h"
#include "PathEdit.h"
#include "Sftp.h"
#include "ToolbarBuilder.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <functional>
#include <QImageReader>
#include <QImageWriter>
#include <QInputDialog>
#include <QMenu>
#include <QMessageBox>
#include <QMutex>
#include <QPointer>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QToolBar>
#include <QToolButton>
#include <QTransform>
#include <QUrl>
#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#endif
#include <algorithm>

// ------------------------------------------------------------------ recent folders

namespace RecentFolders {
namespace {
QStringList& list()
{
    static QStringList l = QSettings().value(QStringLiteral("recent/folders")).toStringList();
    return l;
}
}
void add(const QString& path)
{
    if (path.isEmpty()) return;
    QStringList& l = list();
    l.removeAll(path);
    l.prepend(path);
    while (l.size() > 30) l.removeLast();
    QSettings().setValue(QStringLiteral("recent/folders"), l);
}
QStringList all() { return list(); }
void clear()
{
    list().clear();
    QSettings().remove(QStringLiteral("recent/folders"));
}
} // namespace RecentFolders

// ------------------------------------------------------------------ split / join

namespace InternalCommands {

static std::function<void(QMenu*)> g_menuHook;
void setMenuHook(std::function<void(QMenu*)> hook) { g_menuHook = std::move(hook); }
void popupMenu(QMenu* m)
{
    if (g_menuHook) { g_menuHook(m); m->deleteLater(); return; }
    m->setAttribute(Qt::WA_DeleteOnClose);
    QPoint at = QCursor::pos();
    if (auto* b = qobject_cast<QToolButton*>(QApplication::widgetAt(at))) at = b->mapToGlobal(b->rect().bottomLeft());
    m->popup(at);
}

qint64 parseSize(const QString& text)
{
    static const QRegularExpression re(QStringLiteral("^\\s*([0-9]+(?:[.,][0-9]+)?)\\s*([kmgt]?)i?b?\\s*$"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    if (!m.hasMatch()) return 0;
    double v = m.captured(1).replace(',', '.').toDouble();
    const QString unit = m.captured(2).toLower();
    const int shift = unit == "k" ? 10 : unit == "m" ? 20 : unit == "g" ? 30 : unit == "t" ? 40 : 0;
    v *= double(qint64(1) << shift);
    return v >= 1 ? qint64(v) : 0;
}

bool splitFile(const QString& file, qint64 partSize, const QString& outDir, QStringList* parts, QString* err)
{
    QFile in(file);
    if (partSize <= 0) { *err = QObject::tr("invalid part size"); return false; }
    if (!in.open(QIODevice::ReadOnly)) { *err = in.errorString(); return false; }
    const qint64 count = qMax<qint64>(1, (in.size() + partSize - 1) / partSize);
    const int digits = qMax(3, int(QString::number(count).size()));
    const QString base = QDir(outDir).filePath(QFileInfo(file).fileName());
    QByteArray buf;
    for (qint64 i = 0; i < count; ++i) {
        const QString name = base + QStringLiteral(".%1").arg(i + 1, digits, 10, QLatin1Char('0'));
        if (QFileInfo::exists(name)) { *err = QObject::tr("\"%1\" exists already").arg(QFileInfo(name).fileName()); return false; }
        QFile out(name);
        if (!out.open(QIODevice::WriteOnly)) { *err = out.errorString(); return false; }
        qint64 left = partSize;
        while (left > 0 && !in.atEnd()) {
            buf = in.read(qMin<qint64>(left, 4 << 20));
            if (buf.isEmpty() || out.write(buf) != buf.size()) { *err = out.errorString(); return false; }
            left -= buf.size();
        }
        *parts << name;
    }
    return true;
}

bool joinFiles(const QStringList& parts, const QString& target, QString* err)
{
    if (QFileInfo::exists(target)) { *err = QObject::tr("\"%1\" exists already").arg(QFileInfo(target).fileName()); return false; }
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly)) { *err = out.errorString(); return false; }
    for (const QString& p : parts) {
        QFile in(p);
        if (!in.open(QIODevice::ReadOnly)) { *err = in.errorString(); out.remove(); return false; }
        while (!in.atEnd()) {
            const QByteArray b = in.read(4 << 20);
            if (out.write(b) != b.size()) { *err = out.errorString(); out.remove(); return false; }
        }
    }
    return true;
}

} // namespace InternalCommands

// ------------------------------------------------------------------ helpers

namespace {

using Args = const QVariantMap&;

// Switches: present = on; "on"/"off"/"toggle" for the ones that switch
bool flag(Args a, const char* key)
{
    if (!a.contains(QLatin1String(key))) return false;
    const QVariant v = a.value(QLatin1String(key));
    if (v.typeId() == QMetaType::Bool) return v.toBool();
    const QString s = v.toString().toLower();
    return !(s == "false" || s == "0" || s == "off" || s == "no");
}

// "on" / "off" / "toggle" (or bool) -> the new state from the current one
bool switchValue(const QVariant& v, bool current)
{
    if (v.typeId() == QMetaType::Bool) return v.toBool();
    const QString s = v.toString().toLower();
    if (s == "toggle" || s.isEmpty()) return !current;
    if (s == "on" || s == "true" || s == "1" || s == "yes") return true;
    if (s == "off" || s == "false" || s == "0" || s == "no") return false;
    return !current;
}

QString str(Args a, const char* key) { return a.value(QLatin1String(key)).toString(); }

QString resolvePath(QString p)
{
    if (p.isEmpty()) return p;
    if (const QString a = PathAliases::resolve(p); !a.isEmpty()) return a;
    if (Remote::isRemote(p)) return p;
    return QDir::cleanPath(QDir::fromNativeSeparators(PathAliases::expandTarget(p)));
}

QStringList selection(Window* l)
{
    FilePane* p = l->source();
    return p ? p->selectedOrCurrentPaths() : QStringList();
}

QStringList localSelection(Window* l, const QString& what)
{
    QStringList out;
    for (const QString& s : selection(l))
        if (!Vfs::isVirtual(s)) out << s;
    if (out.isEmpty()) l->showMessage(QObject::tr("%1 works on local files only; select some first").arg(what));
    return out;
}

void popup(QMenu* m) { InternalCommands::popupMenu(m); }

bool startTerminal(const QString& dir)
{
#ifdef Q_OS_WIN
    return QProcess::startDetached(QStringLiteral("cmd.exe"), {}, dir);
#else
    QStringList candidates;
    if (!qEnvironmentVariable("TERMINAL").isEmpty()) candidates << qEnvironmentVariable("TERMINAL");
    candidates << "x-terminal-emulator" << "gnome-terminal" << "konsole" << "xfce4-terminal" << "kitty" << "alacritty" << "xterm";
    for (const QString& c : candidates) {
        const QString exe = QStandardPaths::findExecutable(c);
        if (!exe.isEmpty() && QProcess::startDetached(exe, {}, dir)) return true;
    }
    return false;
#endif
}

QString findBeyondCompare(const QString& configured)
{
    if (!configured.isEmpty()) return configured;
#ifdef Q_OS_WIN
    for (const QString& base : {qEnvironmentVariable("ProgramFiles"), qEnvironmentVariable("ProgramFiles(x86)")})
        for (const char* v : {"Beyond Compare 5", "Beyond Compare 4", "Beyond Compare 3"}) {
            const QString exe = base + QStringLiteral("/") + QLatin1String(v) + QStringLiteral("/BCompare.exe");
            if (QFileInfo::exists(exe)) return exe;
        }
    return QStandardPaths::findExecutable(QStringLiteral("BCompare"));
#else
    QString exe = QStandardPaths::findExecutable(QStringLiteral("bcompare"));
    return exe.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("BCompare")) : exe;
#endif
}

// One image operation; returns "" or the error.
QString imageOp(const QString& file, Args a)
{
    QImageReader r(file);
    r.setAutoTransform(true);
    QImage img = r.read();
    if (img.isNull()) return QObject::tr("%1: %2").arg(QFileInfo(file).fileName(), r.errorString());
    QString target = file;
    QByteArray format = r.format();
    if (a.contains("rotate")) {
        const QString v = str(a, "rotate").toLower();
        const int deg = v == "left" ? -90 : v == "right" ? 90 : v.toInt();
        img = img.transformed(QTransform().rotate(deg));
    }
    if (a.contains("flip")) {
        const QString v = str(a, "flip").toLower();
        Qt::Orientations o;
        if (v.startsWith('h')) o |= Qt::Horizontal;
        if (v.startsWith('v')) o |= Qt::Vertical;
        img = Utils::flipped(img, o);
    }
    const int w = a.value("width").toInt(), h = a.value("height").toInt();
    if (w > 0 || h > 0)
        img = img.scaled(w > 0 ? w : img.width() * h / qMax(1, img.height()), h > 0 ? h : img.height() * w / qMax(1, img.width()),
                         w > 0 && h > 0 ? Qt::KeepAspectRatio : Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    if (a.contains("convert")) {
        format = str(a, "convert").toLower().toLatin1();
        if (format == "jpeg") format = "jpg";
        target = QFileInfo(file).dir().filePath(QFileInfo(file).completeBaseName() + '.' + QString::fromLatin1(format));
        if (QFileInfo::exists(target)) return QObject::tr("%1 exists already").arg(QFileInfo(target).fileName());
    } else if (flag(a, "copy")) {
        const QFileInfo fi(file);
        target = fi.dir().filePath(fi.completeBaseName() + QStringLiteral("_%1x%2.").arg(img.width()).arg(img.height()) + fi.suffix());
    }
    QImageWriter wr(target, format);
    if (a.contains("quality")) wr.setQuality(a.value("quality").toInt());
    else if (format == "jpg" || format == "jpeg") wr.setQuality(92);
    if (!wr.write(img)) return QObject::tr("%1: %2").arg(QFileInfo(target).fileName(), wr.errorString());
    return {};
}

} // namespace

// ------------------------------------------------------------------ the commands

// ------------------------------------------------------------------ command handlers (see CommandList.h)

// $BC: Beyond Compare on two selected files, the selected file against the one with the same
// name in the destination, or the two folders. {"exe": "..."} if it is not found by itself.
void CmdRun::BeyondCompare(Window* l, Args a)
{
    const QString exe = findBeyondCompare(str(a, "exe"));
    if (exe.isEmpty()) { l->showMessage(QObject::tr("Beyond Compare was not found; give its program as {\"exe\": \"...\"}")); return; }
    FilePane* s = l->source();
    FilePane* d = l->dest();
    if (!s) return;
    const QStringList sel = s->selectedPaths();
    QStringList files;
    if (sel.size() >= 2) files = sel.mid(0, 2);
    else if (sel.size() == 1 && d) {
        const QStringList dsel = d->selectedPaths();
        const QString same = Vfs::join(d->path(), Vfs::fileName(sel.first()));
        files = {sel.first(), dsel.size() == 1 ? dsel.first() : same};
    } else if (d) files = {s->path(), d->path()};
    if (files.size() < 2) { l->showMessage(QObject::tr("Select two files, or open a destination to compare with")); return; }
    for (QString& f : files) f = QDir::toNativeSeparators(f);
    if (!QProcess::startDetached(exe, files)) l->showMessage(QObject::tr("Could not start %1").arg(exe));
}

// CLI: a Directory Maestro command line (one-line commands or command ids); {"dosprompt": true} / {"terminal": true}
// opens the system's terminal in the source folder instead.
void CmdRun::CLI(Window* l, Args a)
{
    FilePane* p = l->source();
    if (flag(a, "dosprompt") || flag(a, "terminal")) {
        const QString dir = p && !p->isRemote() ? p->path() : QDir::homePath();
        if (!startTerminal(dir)) l->showMessage(QObject::tr("No terminal program was found"));
        return;
    }
    static QStringList history;
    bool ok = false;
    const QString line = QInputDialog::getItem(l, QObject::tr("Command Line"),
                                               QObject::tr("Command (e.g. Go UP, Select PATTERN=*.txt, Set VIEW=thumbnails):"),
                                               history, 0, true, &ok);
    if (!ok || line.trimmed().isEmpty()) return;
    history.removeAll(line);
    history.prepend(line);
    QString id;
    QVariantMap args;
    if (!CommandRegistry::parseLine(line, &id, &args)) { l->showMessage(QObject::tr("Unknown command: %1").arg(line)); return; }
    l->runCommand(id, args);
}

// Clipboard COPY / CUT / PASTE [TO=folder] [FORMAT=jpg] [NAME=x] / COPYNAMES[=nopaths] / SET=text
// COPYNAMES: the selected items' names with their paths, one per line (in find results too: each with its
// own folder); COPYNAMES=nopaths (or =name, =names, =nopath): the names alone. PASTE is Paste Files; a
// picture or text instead of files becomes a file (edit.pasteAsFile: FORMAT= and NAME= are for that).
void CmdRun::Clipboard(Window* l, Args a)
{
    if (flag(a, "copy")) { l->runCommand(Cmd::EditCopyFiles, {}); return; }
    if (flag(a, "cut")) { l->runCommand(Cmd::EditCutFiles, {}); return; }
    if (a.contains("set")) { QApplication::clipboard()->setText(str(a, "set")); return; }
    if (a.contains("copynames")) {
        static const QStringList bare{"nopaths", "nopath", "name", "names"};
        const bool names = bare.contains(str(a, "copynames"), Qt::CaseInsensitive);
        QStringList out;
        for (const QString& s : selection(l)) out << (names ? Vfs::fileName(s) : Vfs::shownPath(s));
        QApplication::clipboard()->setText(out.join('\n'));
        l->showMessage(QObject::tr("%n name(s) copied", nullptr, int(out.size())));
        return;
    }
    QVariantMap paste;
    if (a.contains("to")) paste["dir"] = resolvePath(str(a, "to"));
    for (const char* k : {"format", "name"}) if (a.contains(k)) paste[k] = a.value(k);
    l->runCommand(Cmd::EditPaste, paste);
}

// Close: the window; {"tab": true} the tab, {"program": true} Directory Maestro
void CmdRun::Close(Window* l, Args a)
{
    if (flag(a, "program")) l->runCommand(Cmd::AppQuit, {});
    else if (flag(a, "tab")) l->runCommand(Cmd::TabClose, {});
    else l->runCommand(Cmd::WindowClose, {});
}

// ContextMenu: of the selection, {"folder": true} of the folder
void CmdRun::ContextMenu(Window* l, Args a)
{
    QVariantMap m;
    if (a.contains("native")) m["native"] = a.value("native");
    l->runCommand(flag(a, "folder") ? Cmd::FolderContextMenu : Cmd::ItemContextMenu, m);
}

// Copy [MOVE] [TO=folder | HERE] [FILE=a|b]
void CmdRun::Copy(Window* l, Args a)
{
    QVariantMap m;
    if (a.contains("to")) m["to"] = resolvePath(str(a, "to"));
    if (flag(a, "here")) m["here"] = true;
    if (a.contains("file")) m["files"] = str(a, "file").split('|', Qt::SkipEmptyParts);
    if (a.contains("files")) m["files"] = a.value("files");
    l->runCommand(flag(a, "move") ? Cmd::FileMove : Cmd::FileCopy, m);
}

// CreateFolder [NAME=x] [READAUTO]: asks without a name; READAUTO goes into the new folder
void CmdRun::CreateFolder(Window* l, Args a)
{
    QVariantMap m;
    if (a.contains("name")) m["name"] = str(a, "name");
    if (flag(a, "readauto") || flag(a, "go")) m["go"] = true;
    l->runCommand(Cmd::FileNewFolder, m);
}

// Delete [NORECYCLE] [QUIET]
void CmdRun::Delete(Window* l, Args a)
{
    QVariantMap m;
    if (flag(a, "quiet")) m["confirm"] = false;
    l->runCommand(flag(a, "norecycle") ? Cmd::FileDeletePermanent : Cmd::FileDelete, m);
}

// Favorites: a menu of the path aliases; {"add": true} adds the source folder
void CmdRun::Favorites(Window* l, Args a)
{
    FilePane* p = l->source();
    if (flag(a, "add") && p) {
        DisplayConfig dc = DisplayConfig::load();
        QString name = str(a, "name").isEmpty() ? Vfs::fileName(p->path()).toLower() : str(a, "name");
        if (name.isEmpty()) name = QStringLiteral("root");
        QString unique = name;
        for (int i = 2; std::any_of(dc.pathAliases.begin(), dc.pathAliases.end(), [&](const auto& x) { return x.name == unique; }); ++i)
            unique = name + QString::number(i);
        dc.pathAliases << DisplayConfig::PathAlias{unique, p->path()};
        DisplayConfig::save(dc);
        dc.applyGlobal();
        l->showMessage(QObject::tr("\"%1\" added to the favorites (path alias)").arg(unique));
        return;
    }
    auto* m = new QMenu(l);
    m->setObjectName("favoritesMenu");
    QPointer<Window> lp(l);
    for (const PathAliases::Alias& al : PathAliases::all()) {
        const QString target = PathAliases::expandTarget(al.path);
        QAction* act = m->addAction(Icons::get("folder"), QStringLiteral("%1\t%2").arg(al.name, Vfs::shownPath(target)));
        QObject::connect(act, &QAction::triggered, l, [lp, target] { if (lp && lp->source()) lp->source()->goTo(target); });
    }
    m->addSeparator();
    QObject::connect(m->addAction(QObject::tr("Add This Folder")), &QAction::triggered, l, [lp] { if (lp) lp->runCommand(Cmd::Favorites, {{"add", true}}); });
    QObject::connect(m->addAction(QObject::tr("Edit Favorites...")), &QAction::triggered, l, [lp] { if (lp) lp->openPreferences("aliases"); });
    popup(m);
}

void CmdRun::FileType(Window* l, Args)
{
    QTimer::singleShot(0, l, [l] { l->openPreferences("filetypes"); });
}

// Find [NAME=*.txt] [TEXT=...] [IN=folder]: the find dialog; with NAME or TEXT it starts at once
void CmdRun::Find(Window* l, Args a)
{
    FindPanel* f = l->showFind();
    if (a.contains("in")) f->setFolder(resolvePath(str(a, "in")));
    if (a.contains("name") || a.contains("text")) {
        f->setPattern(str(a, "name"), str(a, "text"));
        f->start();
    }
}

void CmdRun::GetSizes(Window* l, Args a)
{
    l->runCommand(Cmd::FileGetFolderSize, a.contains("path") ? QVariantMap{{"path", str(a, "path")}} : QVariantMap());
}

// Go UP | BACK | FORWARD | ROOT | HOME | PATH=x (or "path"/"to") [NEWTAB] [NEWWINDOW] [OPENINDEST]
void CmdRun::Go(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    if (flag(a, "up")) { p->goUp(); return; }
    if (flag(a, "back")) { p->goBack(); return; }
    if (flag(a, "forward")) { p->goForward(); return; }
    QString target = a.contains("path") ? str(a, "path") : str(a, "to");
    if (flag(a, "root")) target = Remote::isRemote(p->path()) ? Remote::Location::parse(p->path()).url(QStringLiteral("/"))
                                                              : QDir(p->path()).rootPath();
#ifdef Q_OS_WIN
    if (flag(a, "root") && !Remote::isRemote(p->path())) target = p->path().left(3);
#endif
    if (flag(a, "home")) target = QDir::homePath();
    if (target.isEmpty()) { l->runCommand(Cmd::NavGoto, {}); return; }
    target = resolvePath(target);
    if (flag(a, "newtab")) l->newTab(target);
    else if (flag(a, "newwindow")) Window::openNew(target);
    else if (flag(a, "openindest") && l->dest()) l->dest()->goTo(target);
    else p->goTo(target);
}

void CmdRun::Help(Window* l, Args)
{
    auto* d = new HelpDialog(l);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

// Image ROTATE=left|right|90|180 FLIP=h|v WIDTH= HEIGHT= CONVERT=png|jpg|webp.. QUALITY= [COPY]
void CmdRun::Image(Window* l, Args a)
{
    const QStringList files = localSelection(l, QStringLiteral("Image"));
    if (files.isEmpty()) return;
    if (!a.contains("rotate") && !a.contains("flip") && !a.contains("width") && !a.contains("height") && !a.contains("convert")) {
        l->showMessage(QObject::tr("Image needs ROTATE, FLIP, WIDTH / HEIGHT or CONVERT"));
        return;
    }
    QPointer<Window> lp(l);
    const QVariantMap args = a;
    l->showMessage(QObject::tr("Working on %n picture(s)...", nullptr, int(files.size())), 0);
    Async::run(l, [files, args] {
        QStringList errs;
        for (const QString& f : files) if (const QString e = imageOp(f, args); !e.isEmpty()) errs << e;
        return errs;
    }, [lp, files](QStringList errs) {
        if (!lp) return;
        lp->showMessage(errs.isEmpty() ? QObject::tr("%n picture(s) done", nullptr, int(files.size()))
                                       : errs.join(QStringLiteral("; ")), 10000);
        if (lp->source()) lp->source()->refresh();
    });
}

// Join: the selected parts (name.001, name.002, ... in name order) into one file; {"to": name}
void CmdRun::Join(Window* l, Args a)
{
    QStringList parts = localSelection(l, QStringLiteral("Join"));
    if (parts.size() < 2) { if (!parts.isEmpty()) l->showMessage(QObject::tr("Select the parts to join")); return; }
    std::sort(parts.begin(), parts.end(), [](const QString& x, const QString& y) { return naturalCompare(x, y) < 0; });
    QString target = str(a, "to");
    if (target.isEmpty()) {
        QString suggestion = QFileInfo(parts.first()).fileName();
        static const QRegularExpression num(QStringLiteral("\\.\\d{3,}$"));
        suggestion.remove(num);
        bool ok = false;
        target = QInputDialog::getText(l, QObject::tr("Join Files"), QObject::tr("Join %n part(s) into:", nullptr, int(parts.size())),
                                       QLineEdit::Normal, suggestion, &ok);
        if (!ok || target.isEmpty()) return;
    }
    if (QFileInfo(target).isRelative()) target = QFileInfo(parts.first()).dir().filePath(target);
    QPointer<Window> lp(l);
    Async::run(l, [parts, target] {
        QString err;
        InternalCommands::joinFiles(parts, target, &err);
        return err;
    }, [lp, target](QString err) {
        if (!lp) return;
        lp->showMessage(err.isEmpty() ? QObject::tr("Joined into %1").arg(QFileInfo(target).fileName()) : err, 8000);
        FileLog::add(QStringLiteral("join"), QString(), target, err.isEmpty() ? QStringLiteral("ok") : QStringLiteral("failed"), err);
    });
}

// Split SIZE=100MB [TO=folder]: the selected file into numbered parts
void CmdRun::Split(Window* l, Args a)
{
    const QStringList files = localSelection(l, QStringLiteral("Split"));
    if (files.size() != 1 || QFileInfo(files.first()).isDir()) { if (!files.isEmpty()) l->showMessage(QObject::tr("Select one file to split")); return; }
    QString sizeText = str(a, "size");
    if (sizeText.isEmpty()) {
        bool ok = false;
        sizeText = QInputDialog::getText(l, QObject::tr("Split File"), QObject::tr("Size of each part (e.g. 100 MB, 4.7 GB):"),
                                         QLineEdit::Normal, QStringLiteral("100 MB"), &ok);
        if (!ok) return;
    }
    const qint64 size = InternalCommands::parseSize(sizeText);
    if (size <= 0) { l->showMessage(QObject::tr("Not a size: %1").arg(sizeText)); return; }
    const QString file = files.first();
    const QString out = a.contains("to") ? resolvePath(str(a, "to")) : QFileInfo(file).absolutePath();
    QPointer<Window> lp(l);
    Async::run(l, [file, size, out] {
        QStringList parts;
        QString err;
        InternalCommands::splitFile(file, size, out, &parts, &err);
        return std::make_pair(parts, err);
    }, [lp, file](std::pair<QStringList, QString> r) {
        if (!lp) return;
        lp->showMessage(r.second.isEmpty() ? QObject::tr("Split into %n part(s)", nullptr, int(r.first.size())) : r.second, 8000);
        FileLog::add(QStringLiteral("split"), file, r.first.value(0), r.second.isEmpty() ? QStringLiteral("ok") : QStringLiteral("failed"), r.second);
    });
}

// Play [WITH=program]: the selected media with the default player (or that program)
void CmdRun::Play(Window* l, Args a)
{
    const QStringList files = selection(l);
    if (files.isEmpty()) return;
    if (a.contains("with")) {
        QStringList native;
        for (const QString& f : files) native << Vfs::shownPath(f);
        if (!QProcess::startDetached(str(a, "with"), native)) l->showMessage(QObject::tr("Could not start %1").arg(str(a, "with")));
        return;
    }
    for (const QString& f : files)
        if (!Vfs::isVirtual(f)) QDesktopServices::openUrl(QUrl::fromLocalFile(f));
}

void CmdRun::Prefs(Window* l, Args a)
{
    const QString page = a.contains("page") ? str(a, "page") : str(a, "pagename");
    QTimer::singleShot(0, l, [l, page] { l->openPreferences(page); });
}

// Print: the selected files with the program the system prints them with
void CmdRun::Print(Window* l, Args)
{
    const QStringList files = localSelection(l, QStringLiteral("Print"));
    if (files.isEmpty()) return;
#ifdef Q_OS_WIN
    for (const QString& f : files) {
        const std::wstring w = QDir::toNativeSeparators(f).toStdWString();
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"print", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            l->showMessage(QObject::tr("Windows cannot print %1").arg(QFileInfo(f).fileName()));
    }
#else
    QString lp = QStandardPaths::findExecutable(QStringLiteral("lp"));
    if (lp.isEmpty()) lp = QStandardPaths::findExecutable(QStringLiteral("lpr"));
    if (lp.isEmpty() || !QProcess::startDetached(lp, files)) l->showMessage(QObject::tr("No print command (lp / lpr) was found"));
    else l->showMessage(QObject::tr("%n file(s) sent to the printer", nullptr, int(files.size())));
#endif
}

// Properties: Explorer's dialog on Windows, Directory Maestro's own elsewhere
void CmdRun::Properties(Window* l, Args)
{
    QStringList files = localSelection(l, QStringLiteral("Properties"));
    if (files.isEmpty() && l->source() && !l->source()->isRemote()) files = {l->source()->path()};
    if (files.isEmpty()) return;
#ifdef Q_OS_WIN
    for (const QString& f : files.mid(0, 10)) {
        const std::wstring w = QDir::toNativeSeparators(f).toStdWString();
        SHObjectProperties(reinterpret_cast<HWND>(l->winId()), SHOP_FILEPATH, w.c_str(), nullptr);
    }
#else
    auto* d = new PropertiesDialog(files, l);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
#endif
}

// Recent: the folders visited lately; {"clear": true} forgets them
void CmdRun::Recent(Window* l, Args a)
{
    if (flag(a, "clear")) { RecentFolders::clear(); return; }
    auto* m = new QMenu(l);
    m->setObjectName("recentMenu");
    QPointer<Window> lp(l);
    const QStringList all = RecentFolders::all();
    if (all.isEmpty()) m->addAction(QObject::tr("(no folders yet)"))->setEnabled(false);
    for (const QString& f : all) {
        QObject::connect(m->addAction(Icons::get(Remote::isRemote(f) ? "folder-remote" : "folder"), Vfs::shownPath(f)),
                         &QAction::triggered, l, [lp, f] { if (lp && lp->source()) lp->source()->goTo(f); });
    }
    m->addSeparator();
    QObject::connect(m->addAction(QObject::tr("Clear List")), &QAction::triggered, l, [] { RecentFolders::clear(); });
    popup(m);
}

// Rename [TO=name] [ADVANCED (batch)] [DIALOG]
void CmdRun::Rename(Window* l, Args a)
{
    if (flag(a, "advanced") || flag(a, "batch")) { l->runCommand(Cmd::FileBatchRename, {}); return; }
    QVariantMap m;
    if (a.contains("to")) m["name"] = str(a, "to");
    if (a.contains("name")) m["name"] = str(a, "name");
    if (flag(a, "dialog")) m["dialog"] = true;
    l->runCommand(Cmd::FileRename, m);
}

// Select ALL | NONE | INVERT | PATTERN=*.txt [DESELECT] [FILESONLY | DIRSONLY]
void CmdRun::Select(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    if (flag(a, "none")) { p->clearSelection(); return; }
    if (flag(a, "invert")) { p->invertSelection(); return; }
    const int kind = flag(a, "filesonly") ? 1 : flag(a, "dirsonly") ? 2 : 0;
    QString pattern = str(a, "pattern");
    if (!flag(a, "all") && !a.contains("pattern") && kind == 0) {
        bool ok = false;
        pattern = QInputDialog::getText(l, QObject::tr("Select"), QObject::tr("Select names matching (e.g. *.jpg;*.png):"),
                                        QLineEdit::Normal, QStringLiteral("*"), &ok);
        if (!ok) return;
    }
    const int n = p->selectMatching(pattern, !flag(a, "deselect"), kind);
    l->showMessage(QObject::tr("%n item(s) matched", nullptr, n));
}

// Set VIEW= SHOWHIDDEN= SORTBY= REVERSE FOLDERSFIRST= DUAL= RECURSIVE= FILTER= THUMBNAILSIZE=
void CmdRun::Set(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    if (a.contains("view")) p->setViewMode(str(a, "view").toLower() == "smallicons" ? QStringLiteral("icons") : str(a, "view").toLower());
    if (a.contains("thumbnailsize")) p->setThumbnailSize(a.value("thumbnailsize").toInt());
    if (a.contains("showhidden")) l->setShowHidden(switchValue(a.value("showhidden"), p->showHidden()));
    if (a.contains("sortby")) p->sortBy(str(a, "sortby").toLower(), flag(a, "reverse") ? 1 : 0);
    if (a.contains("foldersfirst")) p->setFoldersFirst(switchValue(a.value("foldersfirst"), p->foldersFirst()));
    if (a.contains("recursive")) p->setRecursive(switchValue(a.value("recursive"), p->isRecursive()));
    if (a.contains("filter")) {
        if (str(a, "filter").isEmpty()) p->closeFilterBar(); else p->openFilterBar(str(a, "filter"));
    }
    if (a.contains("dual")) {
        const QString v = str(a, "dual").toLower();
        l->runCommand(v == "on" || v == "true" ? Cmd::LayoutDual : v == "off" || v == "false" ? Cmd::LayoutSingle : Cmd::LayoutToggleDual, {});
    }
}

// SetAttr ATTR=+r-h (Windows letters r h s a; elsewhere r = read-only, w, x, or octal like 0644)
// [MODIFIED=2024-01-31 12:00 | now]; without arguments a dialog
void CmdRun::SetAttr(Window* l, Args a)
{
    const QStringList files = localSelection(l, QStringLiteral("SetAttr"));
    if (files.isEmpty()) return;
    QString change = str(a, "attr");
    if (change.isEmpty()) change = str(a, "perms");
    QDateTime time;
    if (a.contains("modified")) {
        time = str(a, "modified").toLower() == "now" ? QDateTime::currentDateTime()
                                                   : QDateTime::fromString(str(a, "modified"), Qt::ISODate);
        if (!time.isValid()) time = QDateTime::fromString(str(a, "modified"), QStringLiteral("yyyy-MM-dd HH:mm"));
        if (!time.isValid()) { l->showMessage(QObject::tr("Not a time: %1").arg(str(a, "modified"))); return; }
    }
    if (change.isEmpty() && !time.isValid()) {
        SetAttrDialog dlg(files, l);
        if (dlg.exec() != QDialog::Accepted) return;
        change = dlg.attrChange();
        if (dlg.changeTime()) time = dlg.time();
    }
    QStringList errs;
    for (const QString& f : files) {
        QString err;
        if (!change.isEmpty() && !Attr::apply(f, change, &err)) errs << QFileInfo(f).fileName() + QStringLiteral(": ") + err;
        if (time.isValid()) {
            QFile file(f);
            if (!file.open(QIODevice::ReadWrite | QIODevice::ExistingOnly) || !file.setFileTime(time, QFileDevice::FileModificationTime))
                if (!QFileInfo(f).isDir()) errs << QFileInfo(f).fileName() + QStringLiteral(": ") + file.errorString();
        }
    }
    l->showMessage(errs.isEmpty() ? QObject::tr("%n item(s) changed", nullptr, int(files.size())) : errs.join(QStringLiteral("; ")), 8000);
    if (l->source()) l->source()->refresh();
}

// Show: the picture viewer for the selected pictures, or for all of the folder starting at the focused one
void CmdRun::Show(Window* l, Args)
{
    FilePane* p = l->source();
    if (!p || p->isRemote()) { l->showMessage(QObject::tr("Show works on local pictures")); return; }
    QStringList files;
    for (const QString& s : p->selectedPaths()) if (ImageViewer::isImage(s)) files << s;
    int start = 0;
    if (files.size() < 2) {
        const QString focus = files.value(0, p->currentItemPath());
        QStringList names = QDir(p->path()).entryList(QDir::Files, QDir::NoSort);
        std::sort(names.begin(), names.end(), [](const QString& x, const QString& y) { return naturalCompare(x, y) < 0; });
        files.clear();
        for (const QString& n : names) {
            const QString f = QDir(p->path()).filePath(n);
            if (!ImageViewer::isImage(f)) continue;
            if (QDir::cleanPath(f) == QDir::cleanPath(focus)) start = int(files.size());
            files << f;
        }
    }
    if (files.isEmpty()) { l->showMessage(QObject::tr("No pictures here")); return; }
    auto* v = new ImageViewer(files, start);
    v->show();
}

// Toolbar NAME=id|title [TOGGLE | OPEN | CLOSE]; without a name the list of bars
void CmdRun::Toolbar(Window* l, Args a)
{
    const QString name = str(a, "name");
    if (name.isEmpty()) {
        if (QMenu* m = l->createPopupMenu()) { m->setObjectName("toolbarMenu"); popup(m); }
        return;
    }
    // every bar of that name: a bar beside the path fields is there once per file display
    QList<QToolBar*> named;
    for (QToolBar* tb : l->findChildren<QToolBar*>())
        if (tb->objectName().compare(name, Qt::CaseInsensitive) == 0 || tb->windowTitle().compare(name, Qt::CaseInsensitive) == 0) named << tb;
    if (named.isEmpty()) { l->showMessage(QObject::tr("No toolbar called \"%1\"").arg(name)); return; }
    const QVariant was = named.first()->property("cfgVisible");   // what it is set to (a bar of a hidden pane is hidden too)
    const bool on = flag(a, "open") ? true : flag(a, "close") ? false : !(was.isValid() ? was.toBool() : !named.first()->isHidden());
    for (QToolBar* tb : std::as_const(named)) {
        tb->setVisible(on);
        tb->setProperty("cfgVisible", on);
    }
    ToolbarBuilder::setToolbarVisible(named.first()->objectName(), on);
}

// Undo: the last rename, new folder, copy or move (local ones)
void CmdRun::Undo(Window* l, Args a)
{
    if (!Undo::canUndo()) { l->showMessage(QObject::tr("Nothing to undo")); return; }
    if (!flag(a, "quiet")) {
        if (QMessageBox::question(l, QObject::tr("Undo"), Undo::describe() + QStringLiteral("?")) != QMessageBox::Yes) return;
    }
    QString msg;
    Undo::undoLast(&msg);
    l->showMessage(msg, 8000);
    if (l->source()) l->source()->refresh();
}

// Settings sets per group: {"group": "toolbars", "set": "Minimal"} switches (a button per set);
// without arguments a menu of every group and its sets.
void CmdRun::SettingsSwitchSet(Window* l, Args a)
{
    const QString group = str(a, "group"), set = str(a, "set");
    if (!group.isEmpty() && !set.isEmpty()) {
        QString err;
        if (SettingsSets::switchTo(group, set, &err))
            l->showMessage(QObject::tr("%1: \"%2\"").arg(SettingsSets::titleOf(group), set));
        else
            l->showMessage(err);
        return;
    }
    auto* m = new QMenu(l);
    m->setObjectName("settingsSetsMenu");
    for (const SettingsSets::Group& g : SettingsSets::groups()) {
        QMenu* sub = m->addMenu(g.title);
        const QString cur = SettingsSets::active(g.id);
        for (const QString& s : SettingsSets::sets(g.id)) {
            QAction* act = sub->addAction(s);
            act->setCheckable(true);
            act->setChecked(s == cur);
            const QString gid = g.id;
            QObject::connect(act, &QAction::triggered, l, [l, gid, s] { l->runCommand(Cmd::SettingsSwitchSet, {{"group", gid}, {"set", s}}); });
        }
    }
    m->addSeparator();
    QAction* edit = m->addAction(QObject::tr("Settings Sets..."));
    QObject::connect(edit, &QAction::triggered, l, [l] { l->openPreferences("sets"); });
    InternalCommands::popupMenu(m);
}

// Tools > Administrator Mode: an elevated Directory Maestro for {"minutes": n}, or a menu of the durations
void CmdRun::AppAdminMode(Window* l, Args a)
{
    auto* m = new QMenu(l);
    m->setObjectName("adminModeMenu");
    if (AdminMode::active()) {   // this is the administrator Directory Maestro
        m->addAction(QObject::tr("Administrator: %1 left").arg(AdminMode::remainingText()))->setEnabled(false);
        QObject::connect(m->addAction(QObject::tr("End Administrator Mode")), &QAction::triggered, l, [] { AdminMode::endNow(); });
        InternalCommands::popupMenu(m);
        return;
    }
    if (Platform::isElevated()) { delete m; l->showMessage(QObject::tr("Directory Maestro already runs as administrator")); return; }
    const int minutes = a.value("minutes").toInt();
    if (minutes > 0) {
        delete m;
        QString err;
        const FilePane* p = l->source();
        if (AdminMode::launch(qBound(1, minutes, 1440), p ? p->path() : QString(), &err)) {
            l->showMessage(QObject::tr("Administrator window started for %1").arg(AdminMode::durationText(minutes)));
        } else if (!err.isEmpty()) {
            QMessageBox::warning(l, QObject::tr("Administrator Mode"), err);
        }
        return;
    }
    for (int d : DisplayConfig::load().adminDurations) {
        QAction* act = m->addAction(QObject::tr("Administrator Mode for %1").arg(AdminMode::durationText(d)));
        act->setEnabled(AdminMode::available());
        QObject::connect(act, &QAction::triggered, l, [l, d] { l->runCommand(Cmd::AppAdminMode, {{"minutes", d}}); });
    }
    if (!AdminMode::available()) m->addAction(QObject::tr("(only on Windows)"))->setEnabled(false);
    m->addSeparator();
    QObject::connect(m->addAction(QObject::tr("Change Durations...")), &QAction::triggered, l, [l] { l->openPreferences("admin"); });
    InternalCommands::popupMenu(m);
}

void CmdRun::HelpAbout(Window* l, Args)
{
    auto* d = new AboutDialog(l);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->show();
}

void CmdRun::SettingsSets(Window* l, Args)
{
    l->openPreferences("sets");
}

/// Reset and Restore Configuration: `change` replaces the configuration files and state, then every window closes
/// without saving its state (that would bring the old one back) and Directory Maestro restarts or quits. A
/// failure is shown (titled `title`) before that; with `stopOnFailure` nothing else happens then (restore: the
/// configuration is unchanged). `stay` (tests) leaves the windows open.
static void replaceConfiguration(Window* l, const QString& title, const std::function<bool(QString*)>& change,
                                 bool restart, bool stay, bool stopOnFailure = false)
{
    qApp->setProperty("maestroNoStateSave", true);
    QString err;
    if (!change(&err)) {
        if (!stay) QMessageBox::warning(l, title, err);   // seen before the restart
        if (stopOnFailure) {
            qApp->setProperty("maestroNoStateSave", QVariant());
            return;
        }
    }
    if (stay) return;
    const QStringList args{QDir::homePath()};
    QTimer::singleShot(0, qApp, [restart, args] {
        qApp->closeAllWindows();
        if (restart) QProcess::startDetached(QCoreApplication::applicationFilePath(), args);
        qApp->quit();
    });
}

/// Settings > Reset Configuration...: the dialog (ResetConfigDialog) chooses what is reset, a backup is saved
/// first if wanted, then Directory Maestro restarts or quits. {"parts": "layout"} (words of
/// SettingsSets::resetPartsOf; default "configuration") preselects; with {"confirm": false} there is no
/// dialog. When the last session stays, it is saved first, so the windows come back after the restart.
void CmdRun::SettingsResetAll(Window* l, Args a)
{
    bool restart = !a.value("quit").toBool();
    QString backup = a.value("backup").toString();
    int parts = a.contains("parts") ? SettingsSets::resetPartsOf(a.value("parts").toString()) : SettingsSets::kResetConfiguration;
    if (a.value("confirm", true).toBool()) {   // the dialog, unless {"confirm": false}
        ResetConfigDialog dlg(l);
        if (a.contains("parts")) dlg.setParts(parts);
        if (dlg.exec() != QDialog::Accepted) return;
        restart = dlg.restart();
        backup = dlg.backup() ? dlg.backupPath() : QString();
        parts = dlg.parts();
    }
    if (parts == 0) return;
    if (!backup.isEmpty()) {
        QString err;
        if (!SettingsSets::backupAll(backup, &err)) {
            QMessageBox::warning(l, QObject::tr("Reset Configuration"),
                                 QObject::tr("The backup could not be written (%1). Nothing was reset.").arg(err));
            return;
        }
    }
    if (!(parts & SettingsSets::ResetSession)) Layouts::saveSession();   // the windows come back after the restart
    replaceConfiguration(l, QObject::tr("Reset Configuration"), [parts](QString* err) { return SettingsSets::reset(parts, err); },
                         restart, a.value("stay").toBool());
}

/// Settings > Restore Configuration...: a backup of Reset Configuration (or of --reset-config) chosen in a file
/// dialog (or {"file": ...}) replaces the configuration after a question ({"confirm": false}: none), and
/// Directory Maestro restarts ({"quit": true}: quits). Saved SFTP passwords stay. A file that is no such backup
/// changes nothing.
void CmdRun::SettingsRestoreBackup(Window* l, Args a)
{
    QString file = resolvePath(str(a, "file"));
    if (file.isEmpty()) {
        file = QFileDialog::getOpenFileName(l, QObject::tr("Restore Configuration"),
                                            QFileInfo(SettingsSets::defaultBackupPath()).path(), QObject::tr("Zip files (*.zip)"));
        if (file.isEmpty()) return;
    }
    if (a.value("confirm", true).toBool()
        && QMessageBox::question(l, QObject::tr("Restore Configuration"),
                                 QObject::tr("Replace the whole configuration with the backup %1?\n\nSettings, layouts, toolbars, "
                                             "the last session, scripts and SFTP bookmarks come from the backup; saved "
                                             "passwords stay. Directory Maestro restarts afterwards.")
                                     .arg(QDir::toNativeSeparators(file))) != QMessageBox::Yes)
        return;
    replaceConfiguration(l, QObject::tr("Restore Configuration"),
                         [file](QString* err) { return SettingsSets::restoreBackup(file, err); },
                         !a.value("quit").toBool(), a.value("stay").toBool(), true);
}

// Edit > Undo (Ctrl+Z) and Edit > Undo History...
void CmdRun::EditUndo(Window* l, Args)
{
    l->runCommand(Cmd::Undo, {{"quiet", true}});
}

void CmdRun::EditUndoHistory(Window* l, Args)
{
    showSingle<UndoHistoryDialog>([l] { return new UndoHistoryDialog(l, l); });   // not modal, once
}

/// Tools > Compare Folders: what differs between the two folders shown (the left and the right pane in dual
/// layout, else this window's folder and the DEST window's), in the Compare Folders panel (Window::showCompare,
/// beside Find) that can copy the differences across; the file lists show the result in their Compare column. {"left": ..., "right": ...} compare those folders instead (aliases and environment
/// variables allowed).
void CmdRun::FileCompareFolders(Window* l, Args a)
{
    QString left = resolvePath(str(a, "left")), right = resolvePath(str(a, "right"));
    if (left.isEmpty() || right.isEmpty()) {
        FilePane* first = l->source();
        FilePane* second = l->dest();
        if (l->isDual() && l->activeSide() == 1) std::swap(first, second);   // the left pane on the left
        if (left.isEmpty() && first) left = first->path();
        if (right.isEmpty() && second) right = second->path();
    }
    if (left.isEmpty() || right.isEmpty()) {
        l->showMessage(QObject::tr("Compare Folders needs a second folder: the other pane, or another window"));
        return;
    }
    if (FindResults::isResults(left) || FindResults::isResults(right)) { l->showMessage(FindResults::notAFolderMessage()); return; }
    l->showCompare(left, right);
}
