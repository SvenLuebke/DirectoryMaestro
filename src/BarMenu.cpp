// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "BarMenu.h"
#include "CommandRegistry.h"
#include "ContextMenu.h"
#include "Window.h"
#include "ToolbarBuilder.h"
#include "ToolbarEditor.h"
#include "ButtonEditDialog.h"
#include "Icons.h"
#include "SingleWindow.h"

#include <QAction>
#include <QColorDialog>
#include <QDir>
#include <QFrame>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QScreen>
#include <QVBoxLayout>
#include <QApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QMenu>
#include <QToolButton>
#include <QMimeData>
#include <QMouseEvent>
#include <QDrag>
#include <QPainter>
#include <QDropEvent>
#include <QPointer>
#include <QTimer>
#include <QToolBar>
#include <QToolTip>
#include <QCursor>
#include <functional>

namespace BarMenu {

void tag(QAction* a, const QString& barId, const QString& path)
{
    if (!a) return;
    a->setProperty("cfgBar", barId);
    a->setProperty("cfgPath", path);
}

// ------------------------------------------------------------------ config edits

// Runs fn on the items array that holds the entry and the entry's index in it.
static bool withItem(QJsonObject& cfg, const QString& barId, const QString& path,
                     const std::function<void(QJsonArray&, int)>& fn)
{
    const QStringList parts = path.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty()) return false;
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (int b = 0; b < bars.size(); ++b) {
        QJsonObject bar = bars.at(b).toObject();
        if (bar.value("id").toString() != barId) continue;
        // walk down, rebuilding the nested arrays on the way back up
        std::function<bool(QJsonArray&, int)> walk = [&](QJsonArray& items, int level) -> bool {
            bool ok = false;
            const int i = parts.at(level).toInt(&ok);
            if (!ok || i < 0 || i >= items.size()) return false;
            if (level == parts.size() - 1) { fn(items, i); return true; }
            QJsonObject sub = items.at(i).toObject();
            QJsonArray subItems = sub.value("items").toArray();
            if (!walk(subItems, level + 1)) return false;
            sub["items"] = subItems;
            items[i] = sub;
            return true;
        };
        QJsonArray items = bar.value("items").toArray();
        if (!walk(items, 0)) return false;
        bar["items"] = items;
        bars[b] = bar;
        cfg["toolbars"] = bars;
        return true;
    }
    return false;
}

static bool editAndSave(const QString& barId, const QString& path, const std::function<void(QJsonArray&, int)>& fn)
{
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    if (!withItem(cfg, barId, path, fn)) return false;
    if (!ToolbarBuilder::saveUserConfig(cfg)) return false;
    // Deferred: the click that asked for this lives in a bar that is about to be rebuilt.
    QTimer::singleShot(0, qApp, [] { Window::reloadAllToolbars(); });
    return true;
}

bool removeItem(const QString& barId, const QString& path)
{
    return editAndSave(barId, path, [](QJsonArray& items, int i) { items.removeAt(i); });
}

bool insertAfter(const QString& barId, const QString& path, const QString& type)
{
    return insertAfter(barId, path, QJsonObject{{"type", type}});
}

bool insertAfter(const QString& barId, const QString& path, const QJsonObject& entry)
{
    return editAndSave(barId, path, [entry](QJsonArray& items, int i) { items.insert(i + 1, entry); });
}

QString appendItem(const QString& barId, const QJsonObject& entry)
{
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (int b = 0; b < bars.size(); ++b) {
        QJsonObject bar = bars.at(b).toObject();
        if (bar.value("id").toString() != barId) continue;
        QJsonArray items = bar.value("items").toArray();
        items.append(entry);
        bar["items"] = items;
        bars[b] = bar;
        cfg["toolbars"] = bars;
        if (!ToolbarBuilder::saveUserConfig(cfg)) return QString();
        QTimer::singleShot(0, qApp, [] { Window::reloadAllToolbars(); });   // the click came from that bar
        return QString::number(items.size() - 1);
    }
    return QString();
}


// ------------------------------------------------------------------ dragging buttons (Alt+drag)

/// The entry of the bar a button stands for: for an action of a 3-click button ("3/1") that button ("3"),
/// else path itself. Dragging and dropping on a bar work with these.
static QString barEntryOf(const QString& barId, const QString& path)
{
    const QString parent = path.section(u'/', 0, -2);
    return path.contains(u'/') && ToolbarBuilder::isClickButton(item(barId, parent)) ? parent : path;
}

bool moveItem(const QString& fromBar, const QString& fromPath, const QString& toBar, int toIndex, bool copy)
{
    bool ok = false;
    const int from = fromPath.toInt(&ok);
    if (!ok || fromPath.contains('/')) return false;
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    QJsonArray bars = cfg.value("toolbars").toArray();
    int fb = -1, tb = -1;
    for (int b = 0; b < bars.size(); ++b) {
        const QString id = bars.at(b).toObject().value("id").toString();
        if (id == fromBar) fb = b;
        if (id == toBar) tb = b;
    }
    if (fb < 0 || tb < 0) return false;
    QJsonObject src = bars.at(fb).toObject();
    QJsonArray srcItems = src.value("items").toArray();
    if (from < 0 || from >= srcItems.size()) return false;
    QJsonObject entry = srcItems.at(from).toObject();
    if (copy) entry = ToolbarBuilder::withoutKeys(entry);
    if (fb == tb) {
        if (!copy) {
            if (toIndex == from || toIndex == from + 1) return true;   // dropped where it is: nothing changes
            srcItems.removeAt(from);
            if (toIndex > from) --toIndex;
        }
        srcItems.insert(qBound(0, toIndex, int(srcItems.size())), entry);
        src["items"] = srcItems;
        bars[fb] = src;
    } else {
        if (!copy) {
            srcItems.removeAt(from);
            src["items"] = srcItems;
            bars[fb] = src;
        }
        QJsonObject dst = bars.at(tb).toObject();
        QJsonArray dstItems = dst.value("items").toArray();
        dstItems.insert(qBound(0, toIndex, int(dstItems.size())), entry);
        dst["items"] = dstItems;
        bars[tb] = dst;
    }
    cfg["toolbars"] = bars;
    if (!ToolbarBuilder::saveUserConfig(cfg)) return false;
    QTimer::singleShot(0, qApp, [] { Window::reloadAllToolbars(); });   // the drag came from a bar being rebuilt
    return true;
}

int dropIndex(QToolBar* tb, const QPoint& pos, QRect* line)
{
    // the bar's top-level entries in order, each with the room its buttons take (a drive group: several)
    QList<QPair<int, QRect>> entries;
    for (QAction* a : tb->actions()) {
        const QString path = barEntryOf(tb->objectName(), a->property("cfgPath").toString());
        bool ok = false;
        const int index = path.toInt(&ok);
        QWidget* w = tb->widgetForAction(a);
        if (!ok || path.contains('/') || !w || !w->isVisible()) continue;
        if (!entries.isEmpty() && entries.last().first == index) entries.last().second |= w->geometry();
        else entries.append({index, w->geometry()});
    }
    const bool across = tb->orientation() == Qt::Horizontal;
    auto lineAt = [&](int at) {
        return across ? QRect(at - 2, 2, 4, qMax(4, tb->height() - 4)) : QRect(2, at - 2, qMax(4, tb->width() - 4), 4);
    };
    for (const auto& e : std::as_const(entries)) {
        const QRect& r = e.second;
        if (across ? pos.x() < r.center().x() : pos.y() < r.center().y()) {
            if (line) *line = lineAt(across ? r.left() - 1 : r.top() - 1);
            return e.first;
        }
    }
    if (entries.isEmpty()) {   // an empty bar: at its start
        if (line) *line = lineAt(4);
        return 0;
    }
    const QRect& last = entries.last().second;
    if (line) *line = lineAt(across ? last.right() + 2 : last.bottom() + 2);
    return entries.last().first + 1;
}

QString barBackground(const QString& barId)
{
    for (const QJsonValue& v : ToolbarBuilder::loadConfig().value("toolbars").toArray())
        if (v.toObject().value("id").toString() == barId) return v.toObject().value("background").toString();
    return QString();
}

bool setBarBackground(const QString& barId, const QString& color)
{
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    QJsonArray bars = cfg.value("toolbars").toArray();
    for (int b = 0; b < bars.size(); ++b) {
        QJsonObject bar = bars.at(b).toObject();
        if (bar.value("id").toString() != barId) continue;
        if (color.isEmpty()) bar.remove("background");
        else bar["background"] = QColor(color).name();
        bars[b] = bar;
        cfg["toolbars"] = bars;
        if (!ToolbarBuilder::saveUserConfig(cfg)) return false;
        QTimer::singleShot(0, qApp, [] { Window::reloadAllToolbars(); });
        return true;
    }
    return false;
}

void chooseBarBackground(Window* l, const QString& barId)
{
    const QString now = barBackground(barId);
    const QColor c = QColorDialog::getColor(now.isEmpty() ? l->palette().color(QPalette::Window) : QColor(now), l,
                                            QObject::tr("Toolbar Background"));
    if (c.isValid()) setBarBackground(barId, c.name());
}

static QJsonObject newMenuEntry()
{
    return QJsonObject{{"type", "menu"}, {"label", QObject::tr("New Menu")}, {"items", QJsonArray()}};
}

// The path of the entry right after `path` on the same level ("2/0" -> "2/1").
static QString nextPath(const QString& path)
{
    const int slash = path.lastIndexOf('/');
    return path.left(slash + 1) + QString::number(path.mid(slash + 1).toInt() + 1);
}

QJsonObject item(const QString& barId, const QString& path)
{
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    QJsonObject out;
    withItem(cfg, barId, path, [&out](QJsonArray& items, int i) { out = items.at(i).toObject(); });
    return out;
}

bool replaceItem(const QString& barId, const QString& path, const QJsonObject& entry)
{
    return editAndSave(barId, path, [entry](QJsonArray& items, int i) { items[i] = entry; });
}

QString itemType(const QString& barId, const QString& path)
{
    QJsonObject cfg = ToolbarBuilder::loadConfig();
    QString type;
    if (!withItem(cfg, barId, path, [&type](QJsonArray& items, int i) {
            type = items.at(i).toObject().value("type").toString(QStringLiteral(""));
        }))
        return QString();
    return type;
}

// ------------------------------------------------------------------ menus

static QString barTitle(Window* l, const QString& barId)
{
    for (QToolBar* tb : l->findChildren<QToolBar*>())
        if (tb->objectName() == barId) return tb->windowTitle();
    return barId;
}

/// Customize Toolbars on the entry at path of bar barId, after the click that asked for it.
static void openEditor(Window* l, const QString& barId, const QString& path)
{
    QPointer<Window> guard(l);
    QTimer::singleShot(0, l, [guard, barId, path] {
        if (guard) ToolbarEditor::open(guard, barId, path);
    });
}

void editButton(Window* l, const QString& barId, const QString& path, const QString& removeOnCancel)
{
    QPointer<Window> guard(l);
    QTimer::singleShot(0, l, [guard, barId, path, removeOnCancel] {   // after the click: its bar may be rebuilt
        if (!guard) return;
        // a menu, separator, drives, or Customize Toolbars is open anyway: the full editor, on that entry
        if (!itemType(barId, path).isEmpty() || findSingle<ToolbarEditor>()) {
            if (!itemType(barId, path).isNull()) ToolbarEditor::open(guard, barId, path);
            return;
        }
        // one button editor at a time: another button's replaces it (unsaved edits there are dropped)
        if (ButtonEditDialog* open = findSingle<ButtonEditDialog>()) {
            if (open->barId() == barId && open->path() == path) { bringToFront(open); return; }
            open->reject();
        }
        ButtonEditDialog* d = showSingle<ButtonEditDialog>([&] { return new ButtonEditDialog(guard, barId, path); });
        if (d && !removeOnCancel.isEmpty()) d->removeOnCancel(removeOnCancel);
    });
}

/// Fills addMenu, the Add menu of a bar: Button..., Menu..., 3-Click Button..., Spacer, Separator. A new entry
/// goes after the entry at `at` (a path), or at the end of the bar when at is empty. Button..., Menu... and
/// 3-Click Button... make the entry at once (a menu or 3-click button with one new button in it) and open the
/// Command Editor on that button; Cancel there removes the new entry again. The 3-click button and the spacer
/// only in a bar, not inside a drop-down menu. Used by editMenu (on a button) and contextMenu (free space).
static void fillAddMenu(QMenu* addMenu, Window* l, const QString& barId, const QString& at)
{
    const QPointer<Window> guard(l);
    auto put = [barId, at](const QJsonObject& entry) {   // the new entry's path ("" = not saved)
        if (at.isEmpty()) return appendItem(barId, entry);
        return insertAfter(barId, at, entry) ? nextPath(at) : QString();
    };
    // makes entry, then the Command Editor on its new button (inside: the button's place in it, "" = itself)
    auto putAndEdit = [guard, barId, put](const QJsonObject& entry, const QString& inside) {
        const QString path = put(entry);
        if (guard && !path.isEmpty()) editButton(guard, barId, path + inside, path);
    };
    const QJsonObject button{{"label", QObject::tr("New Button")}};
    auto addTo = [addMenu](const QString& text, const char* name, auto fn) {
        QAction* a = addMenu->addAction(text);
        a->setObjectName(QLatin1String(name));
        QObject::connect(a, &QAction::triggered, addMenu, fn);
    };
    addTo(QObject::tr("Button..."), "barAddButton", [putAndEdit, button] { putAndEdit(button, QString()); });
    addTo(QObject::tr("Menu..."), "barAddMenu", [putAndEdit, button] {
        QJsonObject menu = newMenuEntry();
        menu["items"] = QJsonArray{button};
        putAndEdit(menu, QStringLiteral("/0"));
    });
    if (!at.contains(u'/')) {
        addTo(QObject::tr("3-Click Button..."), "barAddClickButton",
              [putAndEdit, button] {
                  putAndEdit(QJsonObject{{"type", "clicks"}, {"items", QJsonArray{button}}}, QStringLiteral("/0"));
              });
        addTo(QObject::tr("Spacer"), "barAddSpacer", [put] { put(QJsonObject{{"type", "spacer"}}); });
    }
    addTo(QObject::tr("Separator"), "barAddSeparator", [put] { put(QJsonObject{{"type", "separator"}}); });
}

QMenu* editMenu(Window* l, const QString& barId, const QString& path, QWidget* parent)
{
    auto* m = new QMenu(parent);
    m->setObjectName("barEditMenu");
    const QString type = itemType(barId, path);
    if (type.isNull()) return m;   // the entry is gone (config changed meanwhile)
    auto addTo = [m](QMenu* to, const QString& text, const char* name, auto fn) {
        QAction* a = to->addAction(text);
        a->setObjectName(QLatin1String(name));
        QObject::connect(a, &QAction::triggered, m, fn);
        return a;
    };
    auto add = [&](const QString& text, const char* name, auto fn) { return addTo(m, text, name, fn); };
    const QString what = type == "menu" ? QObject::tr("Menu") : type == "drives" ? QObject::tr("Drive Buttons")
                       : type == "networkDrives" ? QObject::tr("Network Drive Buttons")
                       : type == "separator" ? QObject::tr("Separator") : type == "spacer" ? QObject::tr("Spacer")
                       : QObject::tr("Button");
    add(QObject::tr("Edit %1...").arg(what), "barEdit", [=] { editButton(l, barId, path); });
    // Add: a new entry right after this one; on an action of a 3-click button: after that button on the bar
    const QString parentPath = path.section(u'/', 0, -2);
    const QString at = path.contains(u'/') && ToolbarBuilder::isClickButton(item(barId, parentPath)) ? parentPath : path;
    QMenu* addMenu = m->addMenu(QObject::tr("Add"));
    addMenu->menuAction()->setObjectName("barAdd");
    fillAddMenu(addMenu, l, barId, at);
    QAction* del = add(QObject::tr("Delete %1").arg(what), "barDelete", [=] { removeItem(barId, path); });
    if (!ToolbarBuilder::mayDelete(item(barId, path))) {   // locked: only in Expert mode
        del->setEnabled(false);
        del->setToolTip(ToolbarBuilder::lockedMessage());
        m->setToolTipsVisible(true);
    }
    m->addSeparator();
    add(QObject::tr("Hide Toolbar “%1”").arg(barTitle(l, barId)), "barHide", [barId] {
        ToolbarBuilder::setToolbarVisible(barId, false);
        for (Window* other : Window::all())
            for (QToolBar* tb : other->findChildren<QToolBar*>())
                if (tb->objectName() == barId) { tb->setProperty("cfgVisible", false); tb->hide(); }
    });
    add(QObject::tr("Customize Toolbars..."), "barCustomize", [=] { openEditor(l, barId, path); });
    return m;
}

static bool hasBar(const QString& barId)
{
    for (const QJsonValue& v : ToolbarBuilder::loadConfig().value("toolbars").toArray())
        if (v.toObject().value("id").toString() == barId) return true;
    return false;
}

bool contextMenu(Window* l, const QPoint& globalPos, bool alt)
{
    QWidget* w = l->childAt(l->mapFromGlobal(globalPos));
    QToolBar* tb = nullptr;
    for (; w && w != l; w = w->parentWidget())
        if ((tb = qobject_cast<QToolBar*>(w))) break;
    if (!tb) return false;
    QAction* a = tb->actionAt(tb->mapFromGlobal(globalPos));
    if (!alt) {
        if (a && a->property("isDrive").toBool())
            ContextMenu::showForDrive(l, a->property("driveRoot").toString());
        else if (!a || a->isSeparator() || !qobject_cast<QToolButton*>(tb->widgetForAction(a))) {
            // free space (a spacer and a separator count as such): the bars to show, Lock, Customize Toolbars
            if (QMenu* m = l->createPopupMenu()) {
                m->setObjectName("barMenu");
                ContextMenu::exec(m);
            }
        }
        return true;   // nothing on buttons
    }
    if (a && a->property("cfgBar").isValid())
        ContextMenu::exec(editMenu(l, a->property("cfgBar").toString(), a->property("cfgPath").toString(), l));
    else if (QMenu* m = l->createPopupMenu()) {
        // free space: Add (at the end of this bar), which bars are shown, Customize Toolbars
        if (hasBar(tb->objectName())) {
            QAction* first = m->actions().value(0);
            QMenu* addMenu = new QMenu(QObject::tr("Add"), m);
            addMenu->menuAction()->setObjectName("barAdd");
            m->insertMenu(first, addMenu);
            m->insertSeparator(first);
            const QString barId = tb->objectName();
            QPointer<Window> guard(l);
            fillAddMenu(addMenu, l, barId, QString());   // at the end of this bar
            QAction* bg = new QAction(QObject::tr("Background Colour..."), m);
            bg->setObjectName("barBackground");
            QObject::connect(bg, &QAction::triggered, m, [guard, barId] { if (guard) chooseBarBackground(guard, barId); });
            m->insertAction(first, bg);
            if (!barBackground(barId).isEmpty()) {
                QAction* plain = new QAction(QObject::tr("Default Background"), m);
                plain->setObjectName("barBackgroundDefault");
                QObject::connect(plain, &QAction::triggered, m, [barId] { setBarBackground(barId, QString()); });
                m->insertAction(first, plain);
            }
            m->insertSeparator(first);
        }
        ContextMenu::exec(m);
    }
    return true;
}

// ------------------------------------------------------------------ Shift+Alt+click: what a button is

namespace {
QString esc(const QString& s) { return s.toHtmlEscaped(); }

// A popup that closes on a click outside (Qt::Popup) and on Esc
class InfoPopup : public QFrame
{
public:
    InfoPopup() : QFrame(nullptr, Qt::Popup)
    {
        setObjectName("buttonInfo");
        setAttribute(Qt::WA_DeleteOnClose);
        setFrameShape(QFrame::Box);
    }

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Escape) close();
        else QFrame::keyPressEvent(e);
    }
};
}

QString describe(const QString& barId, const QString& path)
{
    const QJsonObject o = item(barId, path);
    if (o.isEmpty()) return {};
    const QString type = o.value("type").toString();
    QStringList rows;
    const auto row = [&rows](const QString& name, const QString& html) {
        rows << QStringLiteral("<tr><td style='padding-right:10px'><b>%1</b></td><td>%2</td></tr>").arg(esc(name), html);
    };
    row(QObject::tr("Label"), o.value("label").toString().isEmpty() ? QObject::tr("<i>none</i>") : esc(o.value("label").toString()));
    if (!type.isEmpty()) row(QObject::tr("Type"), esc(type));
    if (type == QLatin1String("menu"))
        row(QObject::tr("Entries"), QString::number(o.value("items").toArray().size()));
    // a 3-click button (or one of its actions, as hovered): what each mouse button does
    const QString parentPath = path.section(u'/', 0, -2);
    const QJsonObject clicks = ToolbarBuilder::isClickButton(o) ? o
                               : path.contains(u'/') && ToolbarBuilder::isClickButton(item(barId, parentPath)) ? item(barId, parentPath)
                                                                                                             : QJsonObject();
    if (!clicks.isEmpty()) {
        QStringList lines;
        for (Qt::MouseButton b : {Qt::LeftButton, Qt::RightButton, Qt::MiddleButton})
            for (const QJsonValue& v : clicks.value("items").toArray()) {
                const QJsonObject e = v.toObject();
                if (ToolbarBuilder::clickOf(e) != b || !ToolbarBuilder::isActive(e)) continue;
                QString what = esc(ToolbarBuilder::clickText(b, ToolbarBuilder::actionName(e)));
                if (const QString cmd = ToolbarEditor::commandText(e); !cmd.isEmpty())
                    what += QStringLiteral(" <span style='color:gray'>(%1)</span>").arg(esc(cmd.section(u'\n', 0, 0)));
                lines << what;
                break;
            }
        row(QObject::tr("3-click button"), lines.join(QStringLiteral("<br>")));
    }

    if (const QString cmd = ToolbarEditor::commandText(o); !cmd.isEmpty()) {
        row(QObject::tr("Command"), QStringLiteral("<pre style='margin:0'>%1</pre>").arg(esc(cmd)));
        QString error;
        if (const Command* c = CommandRegistry::leadCommand(cmd, &error))
            row(QObject::tr("Runs"), QStringLiteral("%1 <span style='color:gray'>(%2)</span>").arg(esc(c->text), esc(c->id)));
        else if (!error.isEmpty())
            row(QObject::tr("Problem"), QStringLiteral("<span style='color:#b00020'>%1</span>").arg(esc(error)));
    }
    if (const QString key = o.value("shortcut").toString(); !key.isEmpty())
        row(QObject::tr("Shortcut"), esc(QKeySequence(key).toString(QKeySequence::NativeText)));
    if (const QString tip = o.value("tip").toString(); !tip.isEmpty()) row(QObject::tr("Tooltip"), esc(tip));
    if (const QString icon = o.value("icon").toString(); !icon.isEmpty()) {
        QString html = esc(icon);
        if (Icons::isFile(icon)) {
            const QString file = Icons::resolveFile(icon);
            if (file.isEmpty()) html += QStringLiteral(" <span style='color:#b00020'>%1</span>").arg(esc(QObject::tr("(file not found)")));
            else {
                if (file != icon) html += QStringLiteral("<br><span style='color:gray'>%1</span>").arg(esc(QDir::toNativeSeparators(file)));
                if (Icons::loadFile(file).isNull())
                    html += QStringLiteral("<br><span style='color:#b00020'>%1</span>").arg(esc(QObject::tr("cannot be shown (is this picture format supported here?)")));
            }
        } else if (Icons::get(icon).isNull()) {
            html += QStringLiteral(" <span style='color:#b00020'>%1</span>").arg(esc(QObject::tr("(no such icon)")));
        }
        row(QObject::tr("Icon"), html);
    }
    if (o.contains("showLabel")) row(QObject::tr("Label shown"), o.value("showLabel").toBool() ? QObject::tr("yes") : QObject::tr("no"));
    row(QObject::tr("Where"), esc(QObject::tr("bar \"%1\", entry %2").arg(barId, path)));

    // everything else the entry holds, as stored
    QJsonObject rest = o;
    for (const char* k : {"label", "type", "command", "args", "shortcut", "tip", "icon", "showLabel", "items"}) rest.remove(QLatin1String(k));
    if (!rest.isEmpty())
        row(QObject::tr("Other settings"), QStringLiteral("<pre style='margin:0'>%1</pre>")
                                               .arg(esc(QString::fromUtf8(QJsonDocument(rest).toJson(QJsonDocument::Indented)).trimmed())));
    return QStringLiteral("<table cellspacing='2'>%1</table>").arg(rows.join(QString()));
}

QWidget* showInfo(const QString& barId, const QString& path, const QPoint& globalPos)
{
    const QString html = describe(barId, path);
    if (html.isEmpty()) return nullptr;
    auto* popup = new InfoPopup;
    auto* lay = new QVBoxLayout(popup);
    lay->setContentsMargins(8, 6, 8, 6);
    auto* label = new QLabel(html, popup);
    label->setObjectName("buttonInfoText");
    label->setTextFormat(Qt::RichText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);   // the command can be copied
    lay->addWidget(label);
    popup->adjustSize();
    // below and right of the click, kept on the screen
    QRect r(globalPos + QPoint(8, 12), popup->sizeHint());
    if (const QScreen* s = QGuiApplication::screenAt(globalPos)) {
        const QRect area = s->availableGeometry();
        if (r.right() > area.right()) r.moveRight(area.right());
        if (r.bottom() > area.bottom()) r.moveBottom(globalPos.y() - 4);
        if (r.left() < area.left()) r.moveLeft(area.left());
        if (r.top() < area.top()) r.moveTop(area.top());
    }
    popup->move(r.topLeft());
    popup->show();
    return popup;
}

namespace {
// Alt+right-click on an entry of an open drop-down menu: close the menus, then show the edit menu.
// The Alt key alone is taken from the menu: QMenu closes itself on it (menu-bar keyboard navigation),
// so Alt+click on an entry would never be reached.
class MenuWatcher : public QObject
{
public:
    MenuWatcher(QMenu* m, Window* l) : QObject(m), m_menu(m), m_window(l) { m->installEventFilter(this); }

protected:
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::KeyPress || e->type() == QEvent::KeyRelease) {
            const int key = static_cast<QKeyEvent*>(e)->key();
            return key == Qt::Key_Alt || key == Qt::Key_AltGr;
        }
        if (e->type() != QEvent::MouseButtonPress && e->type() != QEvent::MouseButtonRelease) return false;
        auto* me = static_cast<QMouseEvent*>(e);
        const bool right = me->button() == Qt::RightButton, left = me->button() == Qt::LeftButton;
        if (!(right || left) || !(me->modifiers() & Qt::AltModifier)) return false;
        if (e->type() == QEvent::MouseButtonPress) return true;
        QAction* a = m_menu->actionAt(me->position().toPoint());
        if (!a || !a->property("cfgBar").isValid()) return true;
        const QString bar = a->property("cfgBar").toString(), path = a->property("cfgPath").toString();
        while (QWidget* p = QApplication::activePopupWidget()) p->close();
        QPointer<Window> l(m_window);
        if (left && (me->modifiers() & Qt::ShiftModifier)) showInfo(bar, path, me->globalPosition().toPoint());   // Shift+Alt+click: what it is
        else if (left) editButton(l, bar, path);   // Alt+click: the entry's editor
        else QTimer::singleShot(0, l, [l, bar, path] { if (l) ContextMenu::exec(editMenu(l, bar, path, l)); });
        return true;
    }

private:
    QMenu* m_menu;
    QPointer<Window> m_window;
};
}

void watchMenu(QMenu* m, Window* l) { new MenuWatcher(m, l); }

namespace {
/// The line where a dragged button would go: light blue, with round ends.
class DropLine : public QWidget
{
public:
    explicit DropLine(QWidget* bar)
        : QWidget(bar, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus)
    {
        setObjectName("toolbarDropLine");
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);   // the round ends: the corners stay see-through
        QPalette pal = palette();
        pal.setColor(QPalette::Window, QColor(0x5a, 0xb4, 0xff));   // light blue
        setPalette(pal);
    }

protected:
    /// The rounded line in the colour of the palette's Window role.
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Window));
        const qreal radius = qMin(width(), height()) / 2.0;
        p.drawRoundedRect(QRectF(rect()), radius, radius);
    }
};

// Alt+click on a toolbar button: its editor instead of running it (press and release are both taken)
class AltClick : public QObject
{
protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        const QEvent::Type t = e->type();
        if (t == QEvent::DragEnter || t == QEvent::DragMove || t == QEvent::DragLeave || t == QEvent::Drop)
            return dragEvent(o, e);
        // Alt+press on a button, then moving: the button is dragged (a click without moving opens its editor)
        if (t == QEvent::MouseMove && m_pending) {
            auto* me = static_cast<QMouseEvent*>(e);
            if (!(me->buttons() & Qt::LeftButton)) m_pending = false;
            else if ((me->globalPosition().toPoint() - m_pressAt).manhattanLength() >= QApplication::startDragDistance()) {
                m_pending = false;
                startDrag();
                return true;
            }
        }
        // Alt held over a button or menu entry: its settings as a tooltip, without clicking
        if (t == QEvent::MouseMove && o->isWidgetType()) {
            auto* me = static_cast<QMouseEvent*>(e);
            hover(static_cast<QWidget*>(o), me->globalPosition().toPoint(), me->modifiers());
            return false;
        }
        if (t == QEvent::KeyPress || t == QEvent::KeyRelease) {
            auto* ke = static_cast<QKeyEvent*>(e);
            if (ke->key() == Qt::Key_Shift || ke->key() == Qt::Key_Alt) {
                const QPoint at = QCursor::pos();
                hover(QApplication::widgetAt(at), at, ke->modifiers());
            }
            return false;
        }
        if (t == QEvent::ToolTip && m_hoverShown) return true;   // the button's own tooltip would replace it
        if (t != QEvent::MouseButtonPress && t != QEvent::MouseButtonRelease && t != QEvent::MouseButtonDblClick) return false;
        auto* me = static_cast<QMouseEvent*>(e);
        if (me->button() != Qt::LeftButton || !o->isWidgetType()) return false;
        if (t == QEvent::MouseButtonRelease && m_swallowRelease) { m_swallowRelease = false; return true; }
        if (t == QEvent::MouseButtonRelease && m_pending) {   // Alt+click without moving: the editor
            m_pending = false;
            if (m_pendWindow) editButton(m_pendWindow, m_pendBar, m_pendPath);
            return true;
        }
        if (!(me->modifiers() & Qt::AltModifier)) return false;
        QToolBar* tb = nullptr;
        for (auto* w = static_cast<QWidget*>(o); w && !tb; w = w->parentWidget()) tb = qobject_cast<QToolBar*>(w);
        auto* l = tb ? qobject_cast<Window*>(tb->window()) : nullptr;
        if (!l) return false;
        QAction* a = tb->actionAt(tb->mapFromGlobal(me->globalPosition().toPoint()));
        // (not inside a drop-down menu of the bar: a menu is a window of its own, see MenuWatcher)
        const bool onBar = static_cast<QWidget*>(o)->window() == tb->window()
                           && tb->rect().contains(tb->mapFromGlobal(me->globalPosition().toPoint()));
        if (!a && onBar && hasBar(tb->objectName()) && !(me->modifiers() & Qt::ShiftModifier)) {
            // free space: the bar's menu, as with Alt+right-click (Add, Background Colour, the bars, Customize)
            m_swallowRelease = t != QEvent::MouseButtonRelease;
            if (t == QEvent::MouseButtonPress) {
                QPointer<Window> guard(l);
                const QPoint at = me->globalPosition().toPoint();
                QTimer::singleShot(0, l, [guard, at] { if (guard) contextMenu(guard, at, true); });
            }
            return true;
        }
        if (!a || !a->property("cfgBar").isValid()) return false;
        m_swallowRelease = t != QEvent::MouseButtonRelease;
        const QString bar = a->property("cfgBar").toString(), path = a->property("cfgPath").toString();
        if (me->modifiers() & Qt::ShiftModifier)   // Shift+Alt+click: what the button is, instead of the editor
            showInfo(bar, path, me->globalPosition().toPoint());
        else if (t != QEvent::MouseButtonRelease && onBar && !barEntryOf(bar, path).contains('/')
                 && itemType(bar, path) != QLatin1String("drives")) {
            // wait: released where it was = the editor, moved = dragged
            m_swallowRelease = false;
            m_pending = true;
            m_pendWindow = l;
            m_pendBar = bar;
            m_pendPath = path;
            m_pendToolbar = tb;
            m_pendAction = a;
            m_pressAt = me->globalPosition().toPoint();
        } else
            editButton(l, bar, path);
        return true;
    }

    static bool held(Qt::KeyboardModifiers m)
    {
        return m.testFlag(Qt::AltModifier);
    }
    // the configured entry under the mouse: a toolbar button or an entry of an open menu
    static QAction* entryAt(QWidget* w, const QPoint& globalPos)
    {
        for (; w; w = w->parentWidget()) {
            QAction* a = nullptr;
            if (auto* tb = qobject_cast<QToolBar*>(w)) a = tb->actionAt(tb->mapFromGlobal(globalPos));
            else if (auto* m = qobject_cast<QMenu*>(w)) a = m->actionAt(m->mapFromGlobal(globalPos));
            else continue;
            return a && a->property("cfgBar").isValid() ? a : nullptr;
        }
        return nullptr;
    }
    void hover(QWidget* w, const QPoint& globalPos, Qt::KeyboardModifiers mods)
    {
        QAction* a = held(mods) ? entryAt(w, globalPos) : nullptr;
        if (!a) {
            if (m_hoverShown) QToolTip::hideText();
            m_hoverShown = false;
            m_hoverKey.clear();
            return;
        }
        const QString bar = a->property("cfgBar").toString(), path = a->property("cfgPath").toString();
        const QString key = bar + '|' + path;
        if (key == m_hoverKey && QToolTip::isVisible()) return;
        const QString text = describe(bar, path);
        if (text.isEmpty()) return;
        QToolTip::showText(globalPos, text, w);
        m_hoverShown = true;
        m_hoverKey = key;
    }

    void startDrag()
    {
        QToolBar* tb = m_pendToolbar;
        QAction* a = m_pendAction;
        if (!tb || !a) return;
        QToolTip::hideText();
        m_hoverShown = false;
        auto* mime = new QMimeData;
        mime->setData(kItemMime, QJsonDocument(QJsonObject{{"bar", m_pendBar}, {"path", barEntryOf(m_pendBar, m_pendPath)}}).toJson(QJsonDocument::Compact));
        auto* drag = new QDrag(tb);
        drag->setMimeData(mime);
        if (QWidget* w = tb->widgetForAction(a)) {   // a picture of the button follows the mouse
            drag->setPixmap(w->grab());
            drag->setHotSpot(w->mapFromGlobal(m_pressAt));
        }
        drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
        hideLine();
    }

    // the bar under a point of the window (a configured one)
    static QToolBar* barAt(Window* l, const QPoint& pos)
    {
        for (QWidget* w = l->childAt(pos); w && w != l; w = w->parentWidget())
            if (auto* tb = qobject_cast<QToolBar*>(w)) return hasBar(tb->objectName()) ? tb : nullptr;
        return nullptr;
    }
    // The line where a dragged button would go: a small window of its own over the bar (r in the bar's
    // coordinates), not a part of the bar: during a drag Windows runs its own loop, and the bar's own painting
    // did not reach the screen there (only the first place showed). Input passes through it.
    void showLine(QToolBar* tb, const QRect& r)
    {
        if (!m_line || m_line->parentWidget() != tb) {
            delete m_line;
            m_line = new DropLine(tb);
        }
        m_line->setGeometry(QRect(tb->mapToGlobal(r.topLeft()), r.size()));
        m_line->show();
        m_line->raise();
    }
    void hideLine() { if (m_line) m_line->hide(); }

    // a dragged button over a window: over one of its bars a line shows where it goes; the drop moves
    // it there (Ctrl: a copy). Anywhere else it cannot be dropped.
    bool dragEvent(QObject* o, QEvent* e)
    {
        if (e->type() == QEvent::DragLeave) { hideLine(); return false; }
        auto* de = static_cast<QDropEvent*>(e);
        if (!de->mimeData() || !de->mimeData()->hasFormat(kItemMime)) return false;
        // (a real drag first reaches the window's QWidgetWindow, which hands it to the widget under the
        // mouse: only widgets are judged here)
        if (!o->isWidgetType()) return false;
        auto* l = qobject_cast<Window*>(o);
        if (!l) {   // a file view, a field, ...: not a place for a button
            if (e->type() != QEvent::DragEnter) hideLine();
            de->ignore();
            return true;
        }
        const QPoint pos = de->position().toPoint();
        QToolBar* tb = barAt(l, pos);
        if (!tb) {
            hideLine();
            if (e->type() == QEvent::DragEnter) de->accept();   // (so the moves over the window keep coming)
            else de->ignore();
            return true;
        }
        QRect line;
        const int index = dropIndex(tb, tb->mapFrom(l, pos), &line);
        const bool copy = de->modifiers().testFlag(Qt::ControlModifier);
        de->setDropAction(copy ? Qt::CopyAction : Qt::MoveAction);
        de->accept();
        if (e->type() != QEvent::Drop) { showLine(tb, line); return true; }
        hideLine();
        const QJsonObject from = QJsonDocument::fromJson(de->mimeData()->data(kItemMime)).object();
        moveItem(from.value("bar").toString(), from.value("path").toString(), tb->objectName(), index, copy);
        return true;
    }

private:
    bool m_swallowRelease = false;
    bool m_hoverShown = false;
    QString m_hoverKey;
    bool m_pending = false;            // Alt+pressed on a button: a click (editor) or a drag, not known yet
    QPointer<Window> m_pendWindow;
    QPointer<QToolBar> m_pendToolbar;
    QPointer<QAction> m_pendAction;
    QString m_pendBar, m_pendPath;
    QPoint m_pressAt;
    QPointer<QWidget> m_line;          // where a dragged button would go
};
}

void installAltClick()
{
    static AltClick* filter = nullptr;
    if (filter) return;
    filter = new AltClick;
    filter->setParent(qApp);
    qApp->installEventFilter(filter);
}

} // namespace BarMenu
