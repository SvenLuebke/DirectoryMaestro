// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ContextMenu.h"
#include "Archive.h"
#include "CommandRegistry.h"
#include "DisplayConfig.h"
#include "FileClipboard.h"
#include "FilePane.h"
#include "FolderTab.h"
#include "Icons.h"
#include "Window.h"
#include "ShellMenu.h"
#include "TabArea.h"
#include "ToolbarBuilder.h"
#include "Sftp.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QMenu>
#include <QPointer>

namespace ContextMenu {

static std::function<void(QMenu*)>& testHook()
{
    static std::function<void(QMenu*)> h;
    return h;
}

void setTestHook(std::function<void(QMenu*)> hook) { testHook() = std::move(hook); }

// ------------------------------------------------------------------ the definitions

QStringList menuIds()
{
    return {"files", "background", "drive", "folderTree", "tab", "windowsFiles", "windowsBackground", "windowsDrive", "windowsFolderTree"};
}

QString menuTitle(const QString& id)
{
    if (id == QLatin1String("files")) return QCoreApplication::translate("ContextMenu", "Files and folders");
    if (id == QLatin1String("background")) return QCoreApplication::translate("ContextMenu", "Empty space in a file display");
    if (id == QLatin1String("drive")) return QCoreApplication::translate("ContextMenu", "Drive buttons");
    if (id == QLatin1String("folderTree")) return QCoreApplication::translate("ContextMenu", "Folder Tree");
    if (id == QLatin1String("tab")) return QCoreApplication::translate("ContextMenu", "Tabs");
    if (id == QLatin1String("windowsFiles")) return QCoreApplication::translate("ContextMenu", "Windows menu: files and folders");
    if (id == QLatin1String("windowsBackground")) return QCoreApplication::translate("ContextMenu", "Windows menu: empty space");
    if (id == QLatin1String("windowsDrive")) return QCoreApplication::translate("ContextMenu", "Windows menu: drive buttons");
    if (id == QLatin1String("windowsFolderTree")) return QCoreApplication::translate("ContextMenu", "Windows menu: Folder Tree");
    return id;
}

bool isWindowsAddition(const QString& id) { return id.startsWith(QLatin1String("windows")); }

QJsonObject definition(const QString& id)
{
    const QJsonObject all = ToolbarBuilder::loadConfig().value("contextMenus").toObject();
    if (all.contains(id)) return all.value(id).toObject();
    return ToolbarBuilder::defaultConfig().value("contextMenus").toObject().value(id).toObject();
}

// ------------------------------------------------------------------ building

namespace {

struct Target
{
    Window* window = nullptr;
    QStringList paths;      // what the menu is for
    QList<bool> folders;    // per path
};

bool holds(const QJsonObject& o, const Target& t)
{
    if (!ToolbarBuilder::isActive(o)) return false;   // switched off, or for another system
    const int n = int(t.paths.size());
    const bool allFolders = n > 0 && !t.folders.contains(false);
    const bool allFiles = n > 0 && !t.folders.contains(true);
    for (const QJsonValue& v : o.value("when").toArray()) {
        const QString w = v.toString();
        bool ok = true;
        if (w == QLatin1String("file")) ok = allFiles;
        else if (w == QLatin1String("folder")) ok = allFolders;
        else if (w == QLatin1String("anyFolder")) ok = t.folders.contains(true);
        else if (w == QLatin1String("single")) ok = n == 1;
        else if (w == QLatin1String("multiple")) ok = n > 1;
        else if (w == QLatin1String("clipboard")) ok = !FileClipboard::current().paths.isEmpty();
        else if (w == QLatin1String("remote")) ok = n > 0 && Remote::isRemote(t.paths.first());
        else if (w == QLatin1String("local")) ok = n > 0 && !Remote::isRemote(t.paths.first());
        else if (w == QLatin1String("connected"))   // an SFTP path whose server has an open connection (Disconnect)
            ok = n > 0 && Remote::isRemote(t.paths.first())
                 && Remote::Connection::existing(Remote::Location::parse(t.paths.first())) != nullptr;
        else if (w == QLatin1String("results")) ok = t.window && t.window->source() && t.window->source()->isResults();
        if (!ok) return false;
    }
    const QString patterns = o.value("patterns").toString().trimmed();
    if (!patterns.isEmpty()) {
        if (t.paths.isEmpty()) return false;
        DisplayConfig::FileType type;
        type.patterns = patterns.split(u';', Qt::SkipEmptyParts);
        for (const QString& p : t.paths)
            if (!type.matches(QFileInfo(p).fileName())) return false;
    }
    return true;
}

// "{target}" / "{targets}" / "{targetDir}" in the arguments
QVariant expand(const QVariant& v, const Target& t)
{
    if (v.typeId() == QMetaType::QString) {
        const QString s = v.toString();
        if (s == QLatin1String("{targets}")) return t.paths;
        if (!s.contains(QLatin1String("{target"))) return v;
        QString out = s;
        out.replace(QLatin1String("{targets}"), t.paths.join(u' '));
        out.replace(QLatin1String("{targetDir}"), t.paths.isEmpty() ? QString() : Vfs::parentOf(t.paths.first()));
        out.replace(QLatin1String("{target}"), t.paths.value(0));
        return out;
    }
    if (v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList) {
        QVariantList out;
        for (const QVariant& e : v.toList()) {
            const QVariant x = expand(e, t);
            if (x.typeId() == QMetaType::QStringList) for (const QString& s : x.toStringList()) out << s;
            else out << x;
        }
        return out;
    }
    if (v.typeId() == QMetaType::QVariantMap) {
        QVariantMap out = v.toMap();
        for (auto it = out.begin(); it != out.end(); ++it) it.value() = expand(it.value(), t);
        return out;
    }
    return v;
}

// The registered command a command text starts with (a plain id, a one-line command or a function)
const Command* leadCommand(const QString& text)
{
    CommandRegistry& reg = CommandRegistry::instance();
    if (const Command* c = reg.find(text)) return c;
    if (CommandRegistry::isFunction(text)) {
        QList<CommandRegistry::FunctionLine> lines;
        if (CommandRegistry::parseFunction(text, &lines) && !lines.isEmpty()) return reg.find(lines.first().id);
        return nullptr;
    }
    QString id;
    QVariantMap args;
    return CommandRegistry::parseLine(text, &id, &args) ? reg.find(id) : nullptr;
}

QString uiText(const QString& s)
{
    return s.isEmpty() ? s : QCoreApplication::translate("Toolbars", s.toUtf8().constData());
}

// Entries left out by "when" can leave separators at the ends or next to each other
void tidySeparators(QMenu* m)
{
    bool lastSep = true;   // none at the start
    QAction* prev = nullptr;
    for (QAction* a : m->actions()) {
        if (a->isSeparator() && lastSep) { m->removeAction(a); delete a; continue; }
        lastSep = a->isSeparator();
        prev = a;
    }
    if (prev && prev->isSeparator()) { m->removeAction(prev); delete prev; }
}

void fill(QMenu* m, const QJsonArray& items, const Target& t)
{
    QPointer<Window> window(t.window);
    for (const QJsonValue& v : items) {
        const QJsonObject o = v.toObject();
        if (!holds(o, t)) continue;
        const QString type = o.value("type").toString();
        if (type == QLatin1String("separator")) { m->addSeparator(); continue; }
        if (type == QLatin1String("menu")) {
            QMenu* sub = m->addMenu(Icons::get(o.value("icon").toString()), uiText(o.value("label").toString()));
            sub->menuAction()->setObjectName(o.value("id").toString());
            fill(sub, o.value("items").toArray(), t);
            if (sub->isEmpty()) { m->removeAction(sub->menuAction()); delete sub; }
            continue;
        }
        const QString cmd = o.value("command").toString();
        if (cmd.trimmed().isEmpty()) continue;
        const Command* lead = leadCommand(cmd);
        QString text = uiText(o.value("label").toString());
        if (text.isEmpty() && lead && lead->id == QLatin1String(Cmd::ItemExec))   // a program: its name
            text = QFileInfo(CommandRegistry::externalProgram(cmd)).completeBaseName();
        if (text.isEmpty()) text = lead ? lead->text : cmd.section(u'\n', 0, 0).trimmed();
        if (o.value("label").toString().isEmpty() && lead && lead->id == QLatin1String(Cmd::EditCopyPath) && t.paths.size() > 1)
            text = QCoreApplication::translate("ContextMenu", "Copy Paths");
        QIcon icon = Icons::get(o.value("icon").toString());
        if (icon.isNull() && lead) icon = Icons::get(lead->iconName);
        const QString key = o.value("shortcut").toString();
        if (!key.isEmpty() && ToolbarBuilder::isKeyEnabled(o))   // shown only: the window's action has the key
            text += u'\t' + QKeySequence(key).toString(QKeySequence::NativeText);
        QAction* a = m->addAction(icon, text);
        a->setObjectName(o.contains("id") ? o.value("id").toString() : cmd);
        if (!lead) {
            a->setEnabled(false);
            a->setToolTip(QCoreApplication::translate("ContextMenu", "Unknown command: %1").arg(cmd));
            continue;
        }
        const QVariantMap args = expand(o.value("args").toObject().toVariantMap(), t).toMap();
        QObject::connect(a, &QAction::triggered, t.window, [window, cmd, args] { if (window) window->runCommand(cmd, args); });
    }
    tidySeparators(m);
}

QMenu* buildFor(const QString& id, const Target& t, QWidget* parent)
{
    auto* m = new QMenu(parent);
    m->setObjectName(id + QStringLiteral("ContextMenu"));
    fill(m, definition(id).value("items").toArray(), t);
    return m;
}

} // namespace

QMenu* buildMenu(Window* l, const QString& id, const QStringList& targets, QWidget* parent)
{
    // the empty space and drive buttons are for a folder; files and folders are asked
    const bool folders = id == QLatin1String("background") || id == QLatin1String("windowsBackground")
                      || id == QLatin1String("drive") || id == QLatin1String("windowsDrive");
    Target t;
    t.window = l;
    t.paths = targets;
    const FilePane* pane = l ? l->source() : nullptr;
    for (const QString& p : targets) t.folders << (folders || (pane ? pane->isFolder(p) : QFileInfo(p).isDir()));
    return buildFor(id, t, parent);
}

QMenu* build(Window* l, const QStringList& paths, bool background, QWidget* parent)
{
    return buildMenu(l, background ? QStringLiteral("background") : QStringLiteral("files"), paths, parent);
}

QMenu* buildForDrive(Window* l, const QString& root, QWidget* parent)
{
    return buildMenu(l, QStringLiteral("drive"), {root}, parent);
}

// The tab menu: entries that can do nothing for this tab are shown disabled
QMenu* buildForTab(Window* l, FolderTab* tab, QWidget* parent)
{
    Target t;
    t.window = l;
    if (tab && tab->pane()) { t.paths = {tab->pane()->path()}; t.folders = {true}; }
    QMenu* m = buildFor(QStringLiteral("tab"), t, parent);
    m->setObjectName("tabContextMenu");
    const int n = l->tabs()->count(), i = tab ? l->tabs()->indexOf(tab) : -1;
    const bool locked = tab && tab->isLocked();
    const QList<QAction*> all = m->findChildren<QAction*>();
    for (QAction* a : all) {
        const QString id = a->objectName();
        if (id == QLatin1String(Cmd::TabResetName)) a->setEnabled(tab && !tab->label().isEmpty());
        else if (id == QLatin1String(Cmd::TabLock)) { a->setCheckable(true); a->setChecked(locked); }
        else if (id == QLatin1String(Cmd::TabClose)) a->setEnabled(!locked);
        else if (id == QLatin1String(Cmd::TabCloseOthers)) a->setEnabled(n > 1);
        else if (id == QLatin1String(Cmd::TabCloseRight)) a->setEnabled(i >= 0 && i < n - 1);
    }
    return m;
}

// The keys of the context menu entries: they run the entry for what the menu would be for now
void registerKeys(Window* l)
{
    QPointer<Window> window(l);
    std::function<void(const QString&, const QJsonArray&)> walk = [&](const QString& id, const QJsonArray& items) {
        for (const QJsonValue& v : items) {
            const QJsonObject o = v.toObject();
            if (!ToolbarBuilder::isActive(o)) continue;   // switched off (a menu: with all of its entries)
            if (ToolbarBuilder::isMenu(o)) { walk(id, o.value("items").toArray()); continue; }
            const QString key = o.value("shortcut").toString();
            const QString cmd = o.value("command").toString();
            if (key.isEmpty() || cmd.trimmed().isEmpty() || !ToolbarBuilder::isKeyEnabled(o)) continue;
            auto* a = new QAction(l);
            a->setObjectName(QStringLiteral("contextKey.") + id + u'.' + (o.contains("id") ? o.value("id").toString() : cmd));
            l->registerAction(a);
            l->claimShortcut(a, key);   // a toolbar or menu entry with the same key wins (claimed first)
            QObject::connect(a, &QAction::triggered, l, [window, id, o, cmd] {
                FilePane* p = window ? window->source() : nullptr;
                if (!p) return;
                Target t;
                t.window = window;
                if (id == QLatin1String("files") || id == QLatin1String("windowsFiles")) {   // the selection
                    t.paths = p->selectedOrCurrentPaths();
                    for (const QString& s : std::as_const(t.paths)) t.folders << p->isFolder(s);
                } else {   // the tab, the empty space, a drive, the folder tree: the current folder
                    t.paths = {p->path()};
                    t.folders = {true};
                }
                if (!holds(o, t)) return;   // its "when" does not hold now: as if it were not in the menu
                if (id == QLatin1String("tab") && window->currentTab() && window->currentTab()->isLocked()
                    && cmd == QLatin1String(Cmd::TabClose))
                    return;   // the menu shows Close disabled for a locked tab
                window->runCommand(cmd, expand(o.value("args").toObject().toVariantMap(), t).toMap());
            });
        }
    };
    const QJsonObject all = ToolbarBuilder::loadConfig().value("contextMenus").toObject();
    const QJsonObject builtIn = ToolbarBuilder::defaultConfig().value("contextMenus").toObject();
    for (const QString& id : menuIds())
        walk(id, (all.contains(id) ? all : builtIn).value(id).toObject().value("items").toArray());
}

void exec(QMenu* m)
{
    if (testHook()) testHook()(m);
    else m->exec(QCursor::pos());
    m->deleteLater();
}

// ------------------------------------------------------------------ the Explorer menu

static bool extended() { return QApplication::queryKeyboardModifiers() & Qt::ShiftModifier; }

namespace {
// Directory Maestro's additions to the Explorer menu: the entries of a QMenu built from the definition, as
// ShellMenu::Extra, numbered so the one picked can be triggered afterwards
class Additions
{
public:
    Additions(Window* l, const QString& id, const QStringList& targets)
    {
        const QJsonObject def = definition(id);
        if (def.value("items").toArray().isEmpty()) return;
        m_menu = buildMenu(l, id, targets, nullptr);
        m_extras.top = def.value("position").toString() != QLatin1String("bottom");
        m_extras.items = convert(m_menu, l ? l->devicePixelRatioF() : 1.0);
    }
    ~Additions() { delete m_menu; }   // the bitmaps are freed by ShellMenu
    Additions(const Additions&) = delete;
    Additions& operator=(const Additions&) = delete;

    ShellMenu::Extras* get() { return m_extras.items.empty() ? nullptr : &m_extras; }
    void run()
    {
        if (m_extras.chosen > 0 && m_extras.chosen <= m_actions.size()) m_actions[m_extras.chosen - 1]->trigger();
    }

private:
    std::vector<ShellMenu::Extra> convert(QMenu* m, qreal dpr)
    {
        std::vector<ShellMenu::Extra> out;
        for (QAction* a : m->actions()) {
            ShellMenu::Extra e;
            if (!a->isSeparator()) {
                e.text = a->text().toStdWString();
                e.enabled = a->isEnabled();
                e.checked = a->isChecked();
                if (a->menu()) e.sub = convert(a->menu(), dpr);
                else { m_actions << a; e.id = int(m_actions.size()); }
#ifdef Q_OS_WIN
                if (!a->icon().isNull()) {
                    const int px = qRound(16 * dpr);
                    e.bitmap = a->icon().pixmap(QSize(px, px)).toImage()
                                   .convertToFormat(QImage::Format_ARGB32_Premultiplied).toHBITMAP();
                }
#endif
            }
            out.push_back(std::move(e));
        }
        return out;
    }

    QMenu* m_menu = nullptr;
    QList<QAction*> m_actions;   // Extra::id - 1
    ShellMenu::Extras m_extras;
};

// "explorer": false in an own menu's definition: never the Explorer menu there
bool useExplorer(const QString& ownId) { return definition(ownId).value("explorer").toBool(true); }
}

void showForSelection(Window* l, bool native)
{
    FilePane* p = l->source();
    if (!p) return;
    QStringList paths = p->selectedOrCurrentPaths();
    if (paths.isEmpty()) { showForFolder(l, native); return; }
    if (p->isRemote() && !p->isResults()) native = false;   // Explorer knows nothing about sftp:// (find results are local files)
    if (native && !testHook() && useExplorer(QStringLiteral("files"))) {
        // Explorer's menu works on items of one folder: in the recursive view a selection can span
        // several, then the menu is for the selected items in the clicked item's folder.
        const QString anchor = QFileInfo(p->currentItemPath().isEmpty() ? paths.first() : p->currentItemPath()).absolutePath();
        std::vector<std::wstring> items;
        QStringList used;
        for (const QString& s : std::as_const(paths))
            if (QFileInfo(s).absolutePath() == anchor) { items.push_back(QDir::toNativeSeparators(s).toStdWString()); used << s; }
        Additions add(l, QStringLiteral("windowsFiles"), used);
        if (ShellMenu::showForItems(reinterpret_cast<void*>(l->winId()), items, extended(), add.get())) { add.run(); return; }
    }
    exec(build(l, paths, false, l));
}

void showForFolder(Window* l, bool native)
{
    FilePane* p = l->source();
    if (!p) return;
    if (p->isRemote()) native = false;
    if (native && !testHook() && useExplorer(QStringLiteral("background"))) {
        Additions add(l, QStringLiteral("windowsBackground"), {p->path()});
        if (ShellMenu::showForFolder(reinterpret_cast<void*>(l->winId()), QDir::toNativeSeparators(p->path()).toStdWString(),
                                     extended(), add.get())) {
            add.run();
            return;
        }
    }
    exec(build(l, {p->path()}, true, l));
}

void showForTreeFolder(Window* l, const QString& path, bool native)
{
    if (path.isEmpty()) return;
    if (QDir(path).isRoot()) { showForDrive(l, path, native); return; }   // a drive: the same as its button
    if (native && !testHook() && useExplorer(QStringLiteral("folderTree"))) {
        Additions add(l, QStringLiteral("windowsFolderTree"), {path});
        if (ShellMenu::showForItems(reinterpret_cast<void*>(l->winId()), {QDir::toNativeSeparators(path).toStdWString()},
                                    extended(), add.get())) {
            add.run();
            return;
        }
    }
    exec(buildMenu(l, QStringLiteral("folderTree"), {path}, l));
}

void showForDrive(Window* l, const QString& root, bool native)
{
    if (root.isEmpty()) return;
    if (native && !testHook() && useExplorer(QStringLiteral("drive"))) {
        Additions add(l, QStringLiteral("windowsDrive"), {root});
        if (ShellMenu::showForItems(reinterpret_cast<void*>(l->winId()), {QDir::toNativeSeparators(root).toStdWString()},
                                    extended(), add.get())) {
            add.run();
            return;
        }
    }
    exec(buildForDrive(l, root, l));
}

} // namespace ContextMenu
