// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "SettingsSets.h"
#include "UtilsJson.h"
#include "Layouts.h"
#include "SingleWindow.h"
#include "CommandRegistry.h"
#include "DisplayConfig.h"
#include "FilePane.h"
#include "FindPanel.h"
#include "FindResults.h"

#include <algorithm>
#include "FolderTreeWindow.h"
#include "FolderTab.h"
#include "Window.h"
#include "TabArea.h"
#include "ToolbarBuilder.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDialogButtonBox>
#include <QDir>
#include <QFont>
#include <QFile>
#include <QFormLayout>
#include <QHash>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QToolBar>
#include <QVBoxLayout>

namespace Layouts {

QString folder() { return ToolbarBuilder::layoutsDir(); }
QString folderOf(const QString& name) { return folder() + '/' + name.trimmed(); }
QString legacyFile() { return ToolbarBuilder::configDir() + QStringLiteral("/layouts.json"); }
QString current() { return ToolbarBuilder::currentLayout(); }

static const QString kLayoutFile = QStringLiteral("layout.json");
static const QString kSetupFile = QStringLiteral("setup.json");
static const QString kDefault = QStringLiteral("Default");

bool isValidName(const QString& name)
{
    return SettingsSets::isValidName(name) && !name.trimmed().startsWith('.');
}

static QStringList folderNames()
{
    QStringList out;
    for (const QString& n : QDir(folder()).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (isValidName(n)) out << n;
    return out;
}

// layouts.json of earlier versions: one folder per layout (only its layout.json: the settings come
// from Default), the file kept as .bak
static void migrateLegacy()
{
    if (!QFileInfo::exists(legacyFile())) return;
    const QJsonObject all = UtilsJson::read(legacyFile()).value("layouts").toObject();
    bool ok = true;
    for (auto it = all.begin(); it != all.end(); ++it) {
        QString name = it.key().trimmed();
        static const QRegularExpression bad(QStringLiteral("[\\\\/:*?\"<>|]"));
        name.replace(bad, QStringLiteral("_"));
        while (name.startsWith('.')) name.remove(0, 1);
        if (!isValidName(name) || QFileInfo(folderOf(name)).isDir()) continue;
        ok = UtilsJson::write(folderOf(name) + '/' + kLayoutFile, it.value().toObject()) && ok;
    }
    if (!ok) return;   // tried again next time
    QFile::remove(legacyFile() + ".bak");
    QFile::rename(legacyFile(), legacyFile() + ".bak");
}

// the selected layout's folder holds the settings files (Default when none is selected)
static void prepare()
{
    migrateLegacy();
    ToolbarBuilder::ensureUserConfig();
}

QStringList names()
{
    prepare();
    QStringList n = folderNames();
    std::sort(n.begin(), n.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return n;
}

static QString existing(const QString& name)   // the folder's own spelling, "" if there is none
{
    for (const QString& n : names())
        if (n.compare(name.trimmed(), Qt::CaseInsensitive) == 0) return n;
    return {};
}

QJsonObject get(const QString& name)
{
    const QString n = existing(name);
    return n.isEmpty() ? QJsonObject() : UtilsJson::read(folderOf(n) + '/' + kLayoutFile);
}

bool hasSettings(const QString& name)
{
    const QString n = existing(name);
    return !n.isEmpty() && QFileInfo::exists(folderOf(n) + '/' + kSetupFile);
}

bool save(const QString& name, const QJsonObject& layout)
{
    if (!isValidName(name)) return false;
    prepare();
    const QString old = existing(name);
    const QString cur = current();
    if (!old.isEmpty() && old == cur)   // the selected one: its settings files are already there
        return UtilsJson::write(folderOf(old) + '/' + kLayoutFile, layout);
    // a copy of the current settings files with the window, written next to it first: a failed save
    // never leaves half a layout behind
    const QString tmp = folder() + QStringLiteral("/.saving");
    QDir(tmp).removeRecursively();
    bool ok = UtilsJson::write(tmp + '/' + kLayoutFile, layout);
    ok = ToolbarBuilder::saveConfigTo(tmp, ToolbarBuilder::loadConfig()) && ok;
    if (!ok) { QDir(tmp).removeRecursively(); return false; }
    const QString target = folderOf(old.isEmpty() ? name : old);
    QDir(target).removeRecursively();
    if (!QDir().rename(tmp, target)) return false;
    // from now on changes to toolbars and settings go into the new layout
    return ToolbarBuilder::setCurrentLayout(QFileInfo(target).fileName());
}

QString removeProblem(const QString& name)
{
    const QString n = existing(name);
    if (n.isEmpty()) return QObject::tr("No layout \"%1\"").arg(name);
    if (n == kDefault) return QObject::tr("The Default layout cannot be deleted: it fills in what other layouts leave out");
    if (n == current()) return QObject::tr("The layout in use cannot be deleted: load another one first");
    return {};
}

bool remove(const QString& name)
{
    if (!removeProblem(name).isEmpty()) return false;
    return QDir(folderOf(existing(name))).removeRecursively();
}

bool rename(const QString& from, const QString& to)
{
    const QString f = existing(from);
    const QString t = to.trimmed();
    if (f.isEmpty() || f == kDefault || !isValidName(t) || t.compare(kDefault, Qt::CaseInsensitive) == 0) return false;
    const QString taken = existing(t);
    if (!taken.isEmpty() && taken != f) return false;
    if (f == t) return true;
    const bool wasCurrent = f == current();
    // via a temporary name: a change of case only works on Windows and macOS too
    const QString tmp = folder() + QStringLiteral("/.renaming");
    QDir(tmp).removeRecursively();
    if (!QDir().rename(folderOf(f), tmp) || !QDir().rename(tmp, folderOf(t))) return false;
    return !wasCurrent || ToolbarBuilder::setCurrentLayout(t);
}

// A pane's view as layouts keep it, for the window and for each tab: the "view" of its display settings
// (the mode, the thumbnail size, the font size, ...). applyView takes it back.
static QJsonValue viewOf(const FilePane* p) { return p->display().toJson().value("view"); }

// Gives a pane the view viewOf took: its mode, thumbnail size and font size (what the entry has; layouts
// of earlier versions have no "fontSize", and tabs saved shortly before only a mode, as a string).
static void applyView(FilePane* p, const QJsonValue& view)
{
    const QJsonObject v = view.isString() ? QJsonObject{{"mode", view}} : view.toObject();
    const DisplayConfig c = DisplayConfig::fromJson(QJsonObject{{"view", v}});
    if (v.contains("thumbnailSize")) p->setThumbnailSize(c.thumbnailSize);
    if (v.contains("fontSize")) p->setFontSize(c.fontSize);
    if (v.contains("mode")) p->setViewMode(c.viewMode);
}

QJsonObject capture(Window* l, bool withTabs)
{
    QJsonObject o;
    const bool max = l->isMaximized();
    const QRect g = max ? l->normalGeometry() : l->geometry();
    o["size"] = QJsonArray{l->width(), l->height()};
    o["pos"] = QJsonArray{g.x(), g.y()};
    o["maximized"] = max;
    o["geometry"] = QString::fromLatin1(l->saveGeometry().toBase64());
    o["state"] = QString::fromLatin1(l->saveState().toBase64());   // where the toolbars sit
    o["barPlacement"] = l->barPlacement();                           // ... under which configured places
    // the folder tree, when it is open in this window (where: in "state", with the other docks)
    const FolderTreeWindow* tree = FolderTreeWindow::instance();
    o["folderTree"] = tree && tree->parentWidget() == l && !tree->isHidden();
    QJsonObject bars;
    for (QToolBar* tb : l->findChildren<QToolBar*>())
        if (!tb->objectName().isEmpty() && tb->parentWidget() == l) bars[tb->objectName()] = !tb->isHidden();
    o["toolbars"] = bars;
    if (const FilePane* p = l->source()) {
        const QJsonObject d = p->display().toJson();
        o["columns"] = d.value("columns");
        o["sort"] = d.value("sort");
        o["foldersFirst"] = d.value("foldersFirst");
        o["view"] = viewOf(p);   // details / list / small icons / thumbnails, thumbnail and font size
    }
    o["dual"] = l->isDual();
    o["find"] = l->findPanel()->fields();   // what the find panel holds (open or not: in "state")
    if (withTabs) {
        // "tabs" = the left side, "rightTabs" = the right side (also when dual is off: they come back)
        for (int side = 0; side < 2; ++side) {
            QJsonArray tabs;
            for (int i = 0; i < l->tabs(side)->count(); ++i) {
                const auto* t = qobject_cast<FolderTab*>(l->tabs(side)->widget(i));
                if (!t) continue;
                QJsonObject tab{{"path", QDir::toNativeSeparators(t->pane()->path())}};
                if (!t->label().isEmpty()) tab["label"] = t->label();
                if (t->isLocked()) tab["locked"] = true;
                tab["view"] = viewOf(t->pane());   // its own view and zoom
                if (const int row = t->pane()->currentRow(); row >= 0) tab["current"] = row;   // the focused item
                int offset = 0;   // where the list is scrolled to: the item at its start, the pixels into it
                if (const int top = t->pane()->topRow(&offset); top > 0 || offset > 0) {
                    tab["top"] = top;
                    if (offset > 0) tab["topOffset"] = offset;
                }
                if (t->pane()->filterPinned()) tab["filter"] = t->pane()->filterText();   // a kept filter
                tabs << tab;
            }
            o[side == 0 ? "tabs" : "rightTabs"] = tabs;
            o[side == 0 ? "currentTab" : "currentRightTab"] = l->tabs(side)->currentIndex();
        }
        o["activeSide"] = l->activeSide();
    }
    return o;
}

// After the configuration files changed: every window gets the settings, toolbars and menus
static void applyChangedConfig(bool bars)
{
    ToolbarBuilder::loadConfig();   // migrates an older layout's toolbars once and saves them
    const DisplayConfig dc = DisplayConfig::load();
    dc.applyGlobal();
    Window::applyDisplayToAll(dc);
    if (bars) Window::reloadAllToolbars();
}

// Layouts of the previous version kept the toolbars and menus and the file display settings inside
// the layout ("toolbarConfig", "fileDisplay"); they still load.
static void applyConfig(const QJsonObject& o)
{
    const bool bars = o.value("toolbarConfig").toObject().contains("toolbars");
    const bool display = o.contains("fileDisplay");
    if (!bars && !display) return;
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    if (bars) {
        const QJsonObject tc = o.value("toolbarConfig").toObject();
        cfg["toolbars"] = tc.value("toolbars");
        const int v = tc.value("configVersion").toInt();
        if (v > 0 && v < cfg.value("configVersion").toInt()) cfg["configVersion"] = v;
    }
    if (display) {
        QJsonObject d = cfg.value("display").toObject();
        for (const QString& k : SettingsSets::displayKeysOf("filedisplay")) d.remove(k);
        const QJsonObject fd = o.value("fileDisplay").toObject();
        for (auto it = fd.begin(); it != fd.end(); ++it) d[it.key()] = it.value();
        cfg["display"] = DisplayConfig::fromJson(d).toJson();
    }
    ToolbarBuilder::saveUserConfig(cfg);
    applyChangedConfig(bars);
}

void apply(Window* l, const QJsonObject& o)
{
    applyConfig(o);   // first: the toolbars must exist before the window state places them

    // folders first, so the columns below reach the new tabs too
    QHash<FolderTab*, QJsonObject> tabEntries;
    const QJsonArray tabs = o.value("tabs").toArray();
    if (!tabs.isEmpty()) {
        QJsonArray right = o.value("rightTabs").toArray();
        bool dual = o.value("dual").toBool();
        const QList<FolderTab*> old = l->allTabs();
        QList<FolderTab*> made[2];   // per side, in the layout's order; nullptr: left out
        auto add = [l, &tabEntries, &made](const QJsonObject& t, const QString& key, int side) {
            const QString path = QDir::fromNativeSeparators(t.value(key).toString());
            FolderTab* ft = nullptr;
            if (FindResults::isResults(path)) {   // find results: while they are kept (else left out)
                if (FindResults::exists(path)) {
                    l->newTab(path, side);
                    ft = l->currentTab(side);
                }
            } else {
                l->newTab(QFileInfo(path).isDir() ? path : QDir::homePath(), side);
                ft = l->currentTab(side);
            }
            made[side] << ft;
            if (ft) {
                ft->setLabel(t.value("label").toString());
                ft->setLocked(t.value("locked").toBool());
                tabEntries.insert(ft, t);   // its view and focused item: below, after the window's view
            }
        };
        for (const QJsonValue& v : tabs) {
            const QJsonObject t = v.toObject();
            add(t, "path", 0);
            if (t.contains("right")) {   // layouts of earlier versions: a tab with two panes
                right << QJsonObject{{"path", t.value("right")}};
                dual = true;
            }
        }
        for (const QJsonValue& v : right) add(v.toObject(), "path", 1);
        if (std::none_of(made[0].cbegin(), made[0].cend(), [](const FolderTab* t) { return t != nullptr; }))
            l->newTab(QDir::homePath(), 0);   // every tab of the left side was left out: one tab is always there
        for (FolderTab* t : old) {   // the tabs that were open before
            const int side = l->sideOf(t);
            if (side < 0) continue;
            l->tabs(side)->removeTab(l->tabs(side)->indexOf(t));
            t->deleteLater();
        }
        // the saved current tab; when it was left out, the nearest one before it
        auto current = [l, &made](int side, int want) {
            for (int i = qMin(want, int(made[side].size()) - 1); i >= 0; --i)
                if (FolderTab* t = made[side].at(i)) return l->tabs(side)->indexOf(t);
            return 0;
        };
        l->tabs(0)->setCurrentIndex(current(0, o.value("currentTab").toInt()));
        if (l->tabs(1)->count() > 0)
            l->tabs(1)->setCurrentIndex(current(1, o.value("currentRightTab").toInt()));
        l->setDual(dual);
        l->setActiveSide(o.value("activeSide").toInt());
    } else if (o.contains("dual")) {
        l->setDual(o.value("dual").toBool());
    }

    // the folder tree: there before the window state, which puts it in its place (side, size, floating)
    const bool tree = o.value("folderTree").toBool();
    if (tree) FolderTreeWindow::attachTo(l);
    // toolbars
    if (o.contains("state"))
        l->restoreWindowState(QByteArray::fromBase64(o.value("state").toString().toLatin1()), o.value("barPlacement").toString());
    if (tree) FolderTreeWindow::instance()->show();
    else if (o.contains("folderTree") && FolderTreeWindow::instance() && FolderTreeWindow::instance()->parentWidget() == l)
        FolderTreeWindow::instance()->close();   // older layouts (no entry): as it is
    l->applyToolbarLock();
    const QJsonObject bars = o.value("toolbars").toObject();
    for (QToolBar* tb : l->findChildren<QToolBar*>())
        if (bars.contains(tb->objectName())) tb->setVisible(bars.value(tb->objectName()).toBool());

    // columns and sorting, for every pane of the window
    QJsonObject cols;
    for (const char* k : {"columns", "sort", "foldersFirst"})
        if (o.contains(QLatin1String(k))) cols[QLatin1String(k)] = o.value(QLatin1String(k));
    for (FolderTab* t : l->allTabs()) {
        FilePane* p = t->pane();
        if (!cols.isEmpty()) {
            QJsonObject d = p->display().toJson();
            for (auto it = cols.begin(); it != cols.end(); ++it) d[it.key()] = it.value();
            p->applyDisplay(DisplayConfig::fromJson(d));
        }
        applyView(p, o.value("view"));   // the window's, for layouts without folders and older ones
        const QJsonObject entry = tabEntries.value(t);
        applyView(p, entry.value("view"));   // the tab's own wins
        if (entry.contains("filter")) {   // a kept filter: open, pinned, without taking the focus; first, the rows saved are
                                          // those it shows
            p->openFilterBar(entry.value("filter").toString(), false);
            p->setFilterPinned(true);
        }
        if (entry.contains("current") || entry.contains("top"))
            p->selectRow(entry.value("current").toInt(-1), entry.value("top").toInt(-1), entry.value("topOffset").toInt());
    }
    if (o.contains("find")) l->findPanel()->setFields(o.value("find").toObject());

    // the window last: panes, toolbars and columns set the window's minimum size, and a window
    // sized before they change can end up wider (or taller) than the layout says
    if (QLayout* lay = l->layout()) lay->activate();   // the new minimum size now, not at the next event loop pass
    if (o.contains("geometry")) l->restoreGeometry(QByteArray::fromBase64(o.value("geometry").toString().toLatin1()));
    else if (o.contains("size")) l->resize(o.value("size")[0].toInt(800), o.value("size")[1].toInt(600));
    if (o.value("maximized").toBool()) l->showMaximized();
}

bool load(Window* l, const QString& name, bool newWindow)
{
    const QString n = existing(name);
    if (n.isEmpty()) { l->showMessage(QObject::tr("No layout \"%1\"").arg(name)); return false; }
    Window* target = newWindow ? Window::openNew(l->source() ? l->source()->path() : QDir::homePath()) : l;
    // its folder now holds the settings: every window gets them, first, so the toolbars exist
    // before the window state places them
    ToolbarBuilder::setCurrentLayout(n);
    applyChangedConfig(true);
    apply(target, UtilsJson::read(folderOf(n) + '/' + kLayoutFile));
    target->showMessage(QObject::tr("Layout \"%1\"").arg(n));
    return true;
}

QString sessionFile() { return ToolbarBuilder::configDir() + QStringLiteral("/session.json"); }

/// Saves the session: every open window (capture with its tabs) into sessionFile(), as
/// `{"windows": [...], "filterHistory": [...]}`, the window activated longest ago first and the SOURCE window
/// last, so that restoreSession, which activates them in this order, gives the same SOURCE and DEST windows
/// again; "filterHistory" holds the recent filters of the filter bar (FilePane::filterHistory).
/// Used by closeAllWindows (Quit), by Window::closeEvent when the last window closes, and when the
/// system ends the user's session (main).
void saveSession()
{
    QJsonArray windows;
    const QList<Window*> recent = Window::recentFirst();
    for (auto it = recent.crbegin(); it != recent.crend(); ++it)
        if ((*it)->isVisible()) windows << capture(*it, true);
    if (!windows.isEmpty())
        UtilsJson::write(sessionFile(), QJsonObject{{"windows", windows},
                                                    {"filterHistory", QJsonArray::fromStringList(FilePane::filterHistory())}});
}

/// Brings back the windows saveSession saved: the first one into `first`, each further one into a new
/// window; the last one opened is the SOURCE window; the recent filters come back too. A session of earlier
/// versions (one window: the window's entries themselves) still loads. Returns how many windows were brought
/// back, 0 if there is no session (`first` stays as it is).
int restoreSession(Window* first)
{
    const QJsonObject o = UtilsJson::read(sessionFile());
    if (o.contains("filterHistory")) {
        QStringList texts;
        for (const QJsonValue& v : o.value("filterHistory").toArray()) texts << v.toString();
        FilePane::setFilterHistory(texts);
    }
    QJsonArray windows = o.value("windows").toArray();
    if (windows.isEmpty() && o.contains("tabs")) windows << o;
    int n = 0;
    for (const QJsonValue& v : std::as_const(windows)) {
        const QJsonObject w = v.toObject();
        if (w.value("tabs").toArray().isEmpty()) continue;
        Window* l = n == 0 ? first : Window::openNew(QDir::homePath());
        apply(l, w);
        l->markActive();   // the order of activation: the last one is the SOURCE window
        ++n;
    }
    if (n > 0) {
        Window* src = Window::sourceWindow();
        src->raise();
        src->activateWindow();
    }
    return n;
}

/// Opens the windows of a start without a folder: one in the home folder, then what the last session
/// showed (restoreSession). Returns the SOURCE window. Used by main and, after a start in the notification
/// area only, by the tray icon (Tray::openSessionOnFirstWindow).
Window* openLastSession()
{
    Window* l = Window::openNew(QDir::homePath());
    restoreSession(l);
    return Window::sourceWindow() ? Window::sourceWindow() : l;
}

/// Ends with every window open: saves the session (all windows, not right after Reset Configuration), then
/// closes them one by one, each asking what it asks on closing (running jobs, unsaved text), without saving the
/// session again. Returns true when all of them closed. Used by Quit (Tray::quit) and the restart after a
/// language change.
bool closeAllWindows()
{
    if (!qApp->property("maestroNoStateSave").toBool()) saveSession();
    qApp->setProperty("maestroSessionSaved", true);
    QApplication::closeAllWindows();
    qApp->setProperty("maestroSessionSaved", false);   // a window stayed open: closing it later saves again
    for (Window* l : Window::all())
        if (l->isVisible()) return false;
    return true;
}

} // namespace Layouts

// ------------------------------------------------------------------ command handlers (see CommandList.h)

// {"name": "Work", "tabs": true} saves without asking
void CmdRun::WindowSaveLayout(Window* l, Args a)
{
    using namespace Layouts;
    QString name = a.value("name").toString();
    bool withTabs = a.value("tabs").toBool();
    if (name.isEmpty()) {
        SaveLayoutDialog dlg(l);
        if (dlg.exec() != QDialog::Accepted) return;
        name = dlg.name();
        withTabs = dlg.withTabs();
        if (!existing(name).isEmpty()
            && QMessageBox::question(l, QObject::tr("Save Layout"), QObject::tr("Replace the layout \"%1\"?").arg(name)) != QMessageBox::Yes)
            return;
    }
    if (!isValidName(name)) { l->showMessage(QObject::tr("\"%1\" cannot be a layout name (no \\ / : * ? \" < > |)").arg(name)); return; }
    if (save(name, capture(l, withTabs))) l->showMessage(QObject::tr("Layout \"%1\" saved").arg(name));
    else l->showMessage(QObject::tr("Could not write %1").arg(QDir::toNativeSeparators(folderOf(name))));
}

// {"name": "Work"} loads it; without a name a menu of the saved layouts appears; "newWindow": true
void CmdRun::WindowLoadLayout(Window* l, Args a)
{
    using namespace Layouts;
    const bool fresh = a.value("newWindow").toBool();
    const QString name = a.value("name").toString();
    if (!name.isEmpty()) { load(l, name, fresh); return; }
    const QStringList all = names();
    if (all.isEmpty()) { l->showMessage(QObject::tr("No layouts saved yet (Settings > Save Layout...)")); return; }
    QMenu m(l);
    for (const QString& n : all) m.addAction(n)->setData(n);
    if (QAction* chosen = m.exec(QCursor::pos())) load(l, chosen->data().toString(), fresh);
}

void CmdRun::WindowLayouts(Window* l, Args)
{
    using namespace Layouts;
    showSingle<LayoutsDialog>([l] { return new LayoutsDialog(l); });   // not modal, once
}

// ------------------------------------------------------------------ dialogs

SaveLayoutDialog::SaveLayoutDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Save Layout"));
    auto* lay = new QVBoxLayout(this);
    auto* info = new QLabel(tr("Saves the window size and position, the file columns (order, widths, sorting), the view mode (details, list, "
                               "small icons, thumbnails), "
                               "which toolbars are shown and where, and single or dual pane."));
    info->setWordWrap(true);
    lay->addWidget(info);
    auto* form = new QFormLayout;
    auto* name = new QComboBox;
    name->setObjectName("layoutName");
    name->setEditable(true);
    name->addItems(Layouts::names());
    name->setCurrentText(QString());
    name->lineEdit()->setPlaceholderText(tr("e.g. Photos, Work, Two Panes"));
    form->addRow(tr("Name"), name);
    auto* tabs = new QCheckBox(tr("Also save the open folders (tabs)"));
    tabs->setObjectName("layoutTabs");
    form->addRow(QString(), tabs);
    auto* note = new QLabel(tr("The layout gets its own folder with a copy of the current settings (toolbars, menus, "
                               "Preferences) and is then in use: later changes go into it. SFTP bookmarks and scripts "
                               "stay the same for every layout."));
    note->setObjectName("layoutNote");
    note->setWordWrap(true);
    form->addRow(QString(), note);
    lay->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    lay->addWidget(buttons);
    QPushButton* saveBtn = buttons->button(QDialogButtonBox::Save);
    saveBtn->setEnabled(false);
    connect(name, &QComboBox::currentTextChanged, this, [saveBtn](const QString& t) { saveBtn->setEnabled(Layouts::isValidName(t)); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

QString SaveLayoutDialog::name() const { return findChild<QComboBox*>("layoutName")->currentText().trimmed(); }
bool SaveLayoutDialog::withTabs() const { return findChild<QCheckBox*>("layoutTabs")->isChecked(); }

LayoutsDialog::LayoutsDialog(Window* l)
    : QDialog(l), m_window(l)
{
    setWindowTitle(tr("Layouts"));
    resize(420, 320);
    auto* lay = new QHBoxLayout(this);
    m_list = new QListWidget;
    m_list->setObjectName("layoutList");
    lay->addWidget(m_list, 1);
    auto* col = new QVBoxLayout;
    auto button = [&](const QString& text, const char* name) {
        auto* b = new QPushButton(text);
        b->setObjectName(QLatin1String(name));
        col->addWidget(b);
        return b;
    };
    QPushButton* load = button(tr("Load"), "layoutLoad");
    QPushButton* loadNew = button(tr("Load in New Window"), "layoutLoadNew");
    QPushButton* saveCur = button(tr("Save Current..."), "layoutSave");
    QPushButton* ren = button(tr("Rename..."), "layoutRename");
    QPushButton* del = button(tr("Delete"), "layoutDelete");
    col->addStretch(1);
    QPushButton* close = button(tr("Close"), "layoutClose");
    lay->addLayout(col);

    auto current = [this] { return m_list->currentItem() ? m_list->currentItem()->text() : QString(); };
    connect(load, &QPushButton::clicked, this, [this, current] { if (!current().isEmpty()) { Layouts::load(m_window, current()); accept(); } });
    connect(m_list, &QListWidget::itemDoubleClicked, load, &QPushButton::click);
    connect(loadNew, &QPushButton::clicked, this, [this, current] { if (!current().isEmpty()) { Layouts::load(m_window, current(), true); accept(); } });
    connect(saveCur, &QPushButton::clicked, this, [this] {
        SaveLayoutDialog dlg(this);
        if (dlg.exec() == QDialog::Accepted && Layouts::save(dlg.name(), Layouts::capture(m_window, dlg.withTabs())))
            refill(dlg.name());
    });
    connect(ren, &QPushButton::clicked, this, [this, current] {
        const QString from = current();
        if (from.isEmpty()) return;
        bool ok = false;
        const QString to = QInputDialog::getText(this, tr("Rename Layout"), tr("New name:"), QLineEdit::Normal, from, &ok);
        if (ok && Layouts::rename(from, to)) refill(to.trimmed());
    });
    connect(del, &QPushButton::clicked, this, [this, current] {
        const QString n = current();
        if (n.isEmpty()) return;
        const QString problem = Layouts::removeProblem(n);
        if (!problem.isEmpty()) { QMessageBox::information(this, tr("Delete Layout"), problem); return; }
        if (QMessageBox::question(this, tr("Delete Layout"), tr("Delete the layout \"%1\"?").arg(n)) == QMessageBox::Yes) {
            Layouts::remove(n);
            refill();
        }
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_list, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
    refill();
}

void LayoutsDialog::refill(const QString& select)
{
    m_list->clear();
    m_list->addItems(Layouts::names());
    const auto hits = m_list->findItems(select, Qt::MatchExactly);
    if (!hits.isEmpty()) m_list->setCurrentItem(hits.first());
    else if (m_list->count()) m_list->setCurrentRow(0);
    else m_list->setCurrentRow(-1);
    // the layout in use in bold
    const QString cur = Layouts::current();
    for (int i = 0; i < m_list->count(); ++i) {
        QListWidgetItem* it = m_list->item(i);
        if (it->text() != cur) continue;
        QFont f = it->font();
        f.setBold(true);
        it->setFont(f);
        it->setToolTip(tr("In use: changes to toolbars and settings go into this layout"));
    }
    updateButtons();
}

void LayoutsDialog::updateButtons()
{
    const QString n = m_list->currentItem() ? m_list->currentItem()->text() : QString();
    auto set = [this](const char* name, bool on) {
        if (auto* b = findChild<QPushButton*>(QLatin1String(name))) b->setEnabled(on);
    };
    set("layoutLoad", !n.isEmpty());
    set("layoutLoadNew", !n.isEmpty());
    set("layoutRename", !n.isEmpty() && n != QLatin1String("Default"));
    set("layoutDelete", !n.isEmpty() && Layouts::removeProblem(n).isEmpty());
}
