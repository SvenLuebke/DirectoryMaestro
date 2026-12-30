// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ToolbarEditor.h"
#include "CommandForm.h"
#include <QDir>
#include <QTimer>
#include <QFileDialog>
#include <QFileInfo>
#include "CommandRegistry.h"
#include "CommandCompleter.h"
#include "Icons.h"
#include "Window.h"
#include "ToolbarBuilder.h"
#include "ButtonEditDialog.h"
#include "SingleWindow.h"
#include "ContextMenu.h"
#include "ContextMenuEditor.h"
#include "DisplayConfig.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDragMoveEvent>
#include <QPainter>
#include <QTreeWidgetItemIterator>
#include <QDialogButtonBox>
#include <QTabWidget>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QKeySequenceEdit>
#include <QDropEvent>
#include <QLabel>
#include <QMimeData>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QMenu>
#include <QTextBlock>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QSet>
#include <QHash>
#include <functional>
#include <optional>
#include <QPointer>

/// The alternating rows as a faint grey: the style's own colour is too strong in some (Windows) styles.
/// 5 % of the text colour into the background: `#f3f3f3` on white, a touch lighter on dark themes.
static void softAlternateRows(QAbstractItemView* v)
{
    QPalette p = v->palette();
    for (QPalette::ColorGroup g : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        const QColor b = p.color(g, QPalette::Base), t = p.color(g, QPalette::Text);
        const qreal k = 0.05;
        p.setColor(g, QPalette::AlternateBase, QColor::fromRgbF(b.redF() + (t.redF() - b.redF()) * k,
                                                                b.greenF() + (t.greenF() - b.greenF()) * k,
                                                                b.blueF() + (t.blueF() - b.blueF()) * k));
    }
    v->setPalette(p);
    v->setAlternatingRowColors(true);
}

// ------------------------------------------------------------------ drag & drop widgets

/// The command list of Customize Toolbars (Function | Icon | Action name), sorted; its entries are dragged
/// out as copies (the list keeps them).
CommandList::CommandList(QWidget* parent)
    : QTreeWidget(parent)
{
    setColumnCount(3);
    setHeaderLabels({tr("Function"), tr("Icon"), tr("Action name")});
    setRootIsDecorated(false);
    setUniformRowHeights(true);
    setSortingEnabled(true);
    sortByColumn(0, Qt::AscendingOrder);
    softAlternateRows(this);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setDefaultDropAction(Qt::CopyAction);   // the list keeps its entries
}

/// The one drag format of the list: mimeFormat() (the command id).
QStringList CommandList::mimeTypes() const { return {mimeFormat()}; }

/// The drag data of the first dragged entry: its command id.
QMimeData* CommandList::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    if (items.isEmpty()) return nullptr;
    auto* m = new QMimeData;
    m->setData(mimeFormat(), items.first()->data(0, Qt::UserRole).toString().toUtf8());
    return m;
}

/// The Commands column: a label, the category and search fields, the list of every command, the add button
/// with addText. prefix names the widgets (see the class). Used by ToolbarEditor and ContextMenuPage.
CommandPicker::CommandPicker(const QString& addText, const QString& prefix, QWidget* parent)
    : QWidget(parent)
{
    auto name = [&prefix](const char* n) {   // "commandList" or "contextCommandList"
        const QString s = QLatin1String(n);
        return prefix.isEmpty() ? s.left(1).toLower() + s.mid(1) : prefix + s;
    };
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(new QLabel(tr("<b>Commands</b> (drag into the actions, or double-click)")));
    auto* filters = new QHBoxLayout;
    m_category = new QComboBox;
    m_category->setObjectName(name("CommandCategory"));
    m_category->addItem(tr("All"), QString());
    for (const QString& cat : CommandRegistry::categories()) m_category->addItem(cat, cat);
    m_search = new QLineEdit;
    m_search->setObjectName(name("CommandSearch"));
    m_search->setPlaceholderText(tr("Search"));
    m_search->setClearButtonEnabled(true);
    filters->addWidget(m_category, 1);
    filters->addWidget(m_search, 1);
    lay->addLayout(filters);
    m_list = new CommandList;
    m_list->setObjectName(name("CommandList"));
    m_list->setIconSize(QSize(18, 18));
    for (const Command* c : CommandRegistry::instance().all()) {
        auto* it = new QTreeWidgetItem(m_list, {c->text, QString(), c->id});
        it->setData(0, Qt::UserRole, c->id);
        it->setData(0, Qt::UserRole + 1, CommandRegistry::category(c->id));
        it->setToolTip(0, CommandRegistry::category(c->id));
        if (!c->iconName.isEmpty()) it->setIcon(1, Icons::get(c->iconName));
    }
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_list->header()->setStretchLastSection(false);
    lay->addWidget(m_list, 1);
    auto* add = new QPushButton(addText);
    add->setObjectName(name("AddCommand"));
    lay->addWidget(add);
    connect(m_category, &QComboBox::currentIndexChanged, this, &CommandPicker::filter);
    connect(m_search, &QLineEdit::textChanged, this, &CommandPicker::filter);
    connect(m_list, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* it) { emit chosen(it->data(0, Qt::UserRole).toString()); });
    connect(add, &QPushButton::clicked, this, [this] {
        if (QTreeWidgetItem* it = m_list->currentItem()) emit chosen(it->data(0, Qt::UserRole).toString());
    });
}

/// Shows only the commands of the chosen category whose function or action name contains the search text.
void CommandPicker::filter()
{
    const QString cat = m_category->currentData().toString();
    const QString text = m_search->text().trimmed();
    for (int i = 0; i < m_list->topLevelItemCount(); ++i) {
        QTreeWidgetItem* it = m_list->topLevelItem(i);
        const bool inCat = cat.isEmpty() || it->data(0, Qt::UserRole + 1).toString() == cat;
        const bool match = text.isEmpty() || it->text(0).contains(text, Qt::CaseInsensitive)
                           || it->text(2).contains(text, Qt::CaseInsensitive);
        it->setHidden(!(inCat && match));
    }
}

/// The item tree of one toolbar or context menu (Icon | Function name | Shortcut): reorders by drag & drop,
/// takes commands from CommandList; its check boxes switch entries on and off (entryToggled).
ItemTree::ItemTree(QWidget* parent)
    : QTreeWidget(parent)
{
    // Icon | Function name | Shortcut; the menu nesting is drawn in the name column.
    setColumnCount(3);
    setHeaderLabels({tr("Icon"), tr("Function name"), tr("Shortcut")});
    setTreePosition(1);
    header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    header()->setSectionResizeMode(1, QHeaderView::Stretch);
    header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    header()->setStretchLastSection(false);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);   // internal moves + commands from the list
    setDefaultDropAction(Qt::MoveAction);
    // the check box in front of an entry: unchecked = "disabled" (left out, kept in the file)
    connect(this, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* it, int column) {
        if (column != 0 || !(it->flags() & Qt::ItemIsUserCheckable)) return;
        QJsonObject o = QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap());
        const bool on = it->checkState(0) == Qt::Checked;
        if (ToolbarBuilder::isEnabled(o) == on) return;   // not a click (text or icon changed)
        ToolbarBuilder::setEnabled(o, on);
        it->setData(0, Qt::UserRole, o.toVariantMap());
        showEnabled(it);
        emit entryToggled(it);
    });
}

/// The check box of an entry (column 0) and its look, from its "disabled" (struck out and grey when off).
/// Call after the entry's text is set; a click on the box changes "disabled" and emits entryToggled.
void ItemTree::showEnabled(QTreeWidgetItem* it)
{
    const QJsonObject o = QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap());
    const bool on = ToolbarBuilder::isEnabled(o);
    QSignalBlocker block(it->treeWidget());
    if (DisplayConfig::expert()) {   // the check box only in expert mode
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        it->setToolTip(0, on ? tr("On: uncheck to leave this action out (it stays here)")
                             : tr("Off: left out of the menu or toolbar; check to use it again"));
    } else {
        it->setFlags(it->flags() & ~Qt::ItemIsUserCheckable);
        it->setData(0, Qt::CheckStateRole, QVariant());   // no check box drawn
        it->setToolTip(0, on ? QString() : tr("Off: left out of the menu or toolbar (Expert mode in Preferences > "
                                              "Appearance shows the switches)"));
    }
    // a locked action: a lock behind its name (grey outside Expert mode, where it can't be deleted)
    const bool expert = DisplayConfig::expert();
    const QString lockTip = expert ? tr("Locked: can be deleted and its command changed only in Expert mode") : ToolbarBuilder::lockedMessage();
    QString tip = it->toolTip(1);
    for (const QString& t : {tr("Locked: can be deleted and its command changed only in Expert mode"), ToolbarBuilder::lockedMessage()})
        tip.remove(QLatin1Char('\n') + t).remove(t);
    if (o.value("locked").toBool()) {
        const QIcon lock = Icons::get(QStringLiteral("builtin:lock"));
        QIcon shown;
        for (const QSize& s : lock.availableSizes().isEmpty() ? QList<QSize>{{16, 16}, {32, 32}} : lock.availableSizes())
            shown.addPixmap(lock.pixmap(s, expert ? QIcon::Normal : QIcon::Disabled));
        it->setIcon(1, shown);
        tip = tip.isEmpty() ? lockTip : tip + QLatin1Char('\n') + lockTip;
    } else {
        it->setIcon(1, QIcon());
    }
    it->setToolTip(1, tip);
    const QColor off = it->treeWidget() ? it->treeWidget()->palette().color(QPalette::Disabled, QPalette::Text) : QColor(Qt::gray);
    for (int c = 0; c < it->columnCount(); ++c) {
        QFont f = it->font(c);
        f.setStrikeOut(!on);
        it->setFont(c, f);
        it->setForeground(c, on ? QBrush() : QBrush(off));
    }
}

/// May it be removed: not locked ("locked", itself or an action inside it), or Expert mode
bool ItemTree::mayRemove(const QTreeWidgetItem* it)
{
    if (!it || DisplayConfig::expert()) return true;
    if (QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap()).value("locked").toBool()) return false;
    for (int i = 0; i < it->childCount(); ++i)
        if (!mayRemove(it->child(i))) return false;
    return true;
}

/// The item's entry as stored (without "items": what a menu holds are its child items).
QJsonObject ItemTree::entryOf(const QTreeWidgetItem* it)
{
    return QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap());
}

/// What differs between Customize Toolbars and its Context Menus tab: which entries hold others
/// (`holdsEntries`: menus, on toolbars also click buttons) and how an entry's icon and text are shown
/// (`showEntry`, called for new items and again wherever they are put).
void ItemTree::setEntryRules(std::function<bool(const QJsonObject&)> holdsEntries, std::function<void(QTreeWidgetItem*)> showEntry)
{
    m_holds = std::move(holdsEntries);
    m_show = std::move(showEntry);
}

/// Whether `entry` holds other entries (setEntryRules; without rules: menus).
bool ItemTree::holds(const QJsonObject& entry) const
{
    return m_holds ? m_holds(entry) : ToolbarBuilder::isMenu(entry);
}

/// A tree item for an entry, without what it holds (build adds that); only entries that hold others take drops.
QTreeWidgetItem* ItemTree::makeItem(const QJsonObject& entry) const
{
    auto* it = new QTreeWidgetItem;
    QJsonObject o = entry;
    o.remove("items");
    it->setData(0, Qt::UserRole, o.toVariantMap());
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (holds(o)) f |= Qt::ItemIsDropEnabled;
    it->setFlags(f);
    if (m_show) m_show(it);
    showEnabled(it);
    return it;
}

/// A tree item for an entry with everything it holds.
QTreeWidgetItem* ItemTree::build(const QJsonObject& entry) const
{
    QTreeWidgetItem* it = makeItem(entry);
    if (holds(entry))
        for (const QJsonValue& v : entry.value("items").toArray()) it->addChild(build(v.toObject()));
    return it;
}

/// Shows `entries` (a toolbar's or a context menu's, as stored), every menu open.
void ItemTree::load(const QJsonArray& entries)
{
    clear();
    for (const QJsonValue& v : entries) addTopLevelItem(build(v.toObject()));
    expandAll();
}

/// The entries under `parent` (nullptr: all) as stored, menus with their "items". What the page keeps.
QJsonArray ItemTree::entries(QTreeWidgetItem* parent) const
{
    QTreeWidgetItem* p = parent ? parent : invisibleRootItem();
    QJsonArray out;
    for (int i = 0; i < p->childCount(); ++i) out << entryWithItems(p->child(i));
    return out;
}

/// One item as stored, a menu with what it holds ("items").
QJsonObject ItemTree::entryWithItems(QTreeWidgetItem* it) const
{
    QJsonObject o = entryOf(it);
    if (holds(o)) o["items"] = entries(it);
    return o;
}

/// The selected items (in their order; one inside a selected menu goes with the menu) as stored, taken out of
/// the tree. `copy`: they stay, and the copies lose their keys. Locked items stay (outside Expert mode) unless
/// copied. What dropping them onto another toolbar or menu does (ContainerList::moveTo).
QJsonArray ItemTree::takeSelected(bool copy)
{
    QList<QTreeWidgetItem*> picked;
    for (QTreeWidgetItemIterator i(this); *i; ++i) {
        QTreeWidgetItem* it = *i;
        if (!it->isSelected()) continue;
        bool inside = false;
        for (QTreeWidgetItem* p = it->parent(); p && !inside; p = p->parent()) inside = p->isSelected();
        if (!inside && (copy || mayRemove(it))) picked << it;
    }
    QJsonArray out;
    for (QTreeWidgetItem* it : std::as_const(picked))
        out << (copy ? ToolbarBuilder::withoutKeys(entryWithItems(it)) : entryWithItems(it));
    if (!copy) qDeleteAll(picked);
    return out;
}

/// Puts `entries` (as stored) at the end of the tree, each as a new item (insertAt).
void ItemTree::appendAtEnd(const QJsonArray& entries)
{
    for (const QJsonValue& v : entries) insertAt(build(v.toObject()), nullptr, topLevelItemCount());
}

/// Selects the last `count` top-level items, the last one current, and scrolls to it.
void ItemTree::selectLast(int count)
{
    const int n = topLevelItemCount();
    if (count <= 0 || n == 0) return;
    setCurrentItem(topLevelItem(n - 1));
    for (int i = qMax(0, n - count); i < n; ++i) topLevelItem(i)->setSelected(true);
    scrollToItem(topLevelItem(n - 1));
}

/// A new item for the command `commandId` after the selected one (a double-click in the command list, its
/// add button).
void ItemTree::addCommand(const QString& commandId)
{
    insertAfterCurrent(makeItem({{"command", commandId}}));
}

/// Items put into the tree (loading, adding, moving) show their text again with what they hold, as the entry
/// rules say (setEntryRules): it can depend on where they are now (an entry of a click button shows LMB, RMB or
/// MMB; a clone lost its keys). Then itemsInserted tells the page.
void ItemTree::rowsInserted(const QModelIndex& parent, int start, int end)
{
    QTreeWidget::rowsInserted(parent, start, end);
    QTreeWidgetItem* p = parent.isValid() ? itemFromIndex(parent) : nullptr;
    std::function<void(QTreeWidgetItem*)> refresh = [&](QTreeWidgetItem* it) {
        if (m_show) m_show(it);
        showEnabled(it);   // after the text: the lock and the switched-off look
        for (int i = 0; i < it->childCount(); ++i) refresh(it->child(i));
    };
    for (int i = start; i <= end; ++i)
        if (QTreeWidgetItem* it = p ? p->child(i) : topLevelItem(i)) refresh(it);
    emit itemsInserted(p, start, end);
}

/// Advertising our format makes the view show its normal drop indicator (above / below / onto a menu).
QStringList ItemTree::mimeTypes() const { return QTreeWidget::mimeTypes() << CommandList::mimeFormat(); }

/// Where a drop at the mouse puts a new item: *parent (nullptr: top level) and *row. Onto a menu or a 3-click
/// button: at its end; elsewhere above or below the item under the mouse; on free space: at the end.
void ItemTree::dropTarget(QDropEvent* e, QTreeWidgetItem** parent, int* row)
{
    QTreeWidgetItem* item = itemAt(e->position().toPoint());
    *parent = nullptr;
    *row = topLevelItemCount();
    if (!item) return;
    auto rowOf = [this](QTreeWidgetItem* it) { return it->parent() ? it->parent()->indexOfChild(it) : indexOfTopLevelItem(it); };
    DropIndicatorPosition pos = dropIndicatorPosition();
    if (pos == OnItem && !(item->flags() & Qt::ItemIsDropEnabled)) pos = BelowItem;   // only menus take children
    switch (pos) {
    case OnItem:     *parent = item; *row = item->childCount(); break;
    case AboveItem:  *parent = item->parent(); *row = rowOf(item); break;
    default:         *parent = item->parent(); *row = rowOf(item) + 1; break;
    }
}

/// Takes the keys off an item and the items inside it (a copy must not take a key along, as on the bars).
static void dropKeys(QTreeWidgetItem* it)
{
    const QJsonObject o = QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap());
    it->setData(0, Qt::UserRole, ToolbarBuilder::withoutKeys(o).toVariantMap());
    for (int i = 0; i < it->childCount(); ++i) dropKeys(it->child(i));
}

/// While something is dragged over the list: where it would go, as a clear mark (the style's own is a thin
/// line, or none): a line between items, a frame around a menu or 3-click button it would go into, a line
/// after the last item over free space. The place is the one dropTarget takes.
void ItemTree::dragMoveEvent(QDragMoveEvent* e)
{
    QTreeWidget::dragMoveEvent(e);
    if (!e->isAccepted()) { setDropMark({}, false); return; }
    const int width = viewport()->width();
    auto rowRect = [&](QTreeWidgetItem* it) { QRect r = visualItemRect(it); r.setLeft(0); r.setRight(width - 1); return r; };
    auto lineAt = [&](int y) { return QRect(0, y - 1, width, 2); };
    QTreeWidgetItem* item = itemAt(e->position().toPoint());
    if (!item) {   // free space: after the last row shown
        QTreeWidgetItem* last = topLevelItemCount() ? topLevelItem(topLevelItemCount() - 1) : nullptr;
        while (last && last->isExpanded() && last->childCount()) last = last->child(last->childCount() - 1);
        setDropMark(last ? lineAt(rowRect(last).bottom() + 1) : lineAt(1), false);
        return;
    }
    DropIndicatorPosition pos = dropIndicatorPosition();
    if (pos == OnItem && !(item->flags() & Qt::ItemIsDropEnabled)) pos = BelowItem;
    const QRect r = rowRect(item);
    if (pos == OnItem) setDropMark(r, true);
    else setDropMark(lineAt(pos == AboveItem ? r.top() : r.bottom() + 1), false);
}

/// The drag left the list: no mark.
void ItemTree::dragLeaveEvent(QDragLeaveEvent* e)
{
    QTreeWidget::dragLeaveEvent(e);
    setDropMark({}, false);
}

/// Shows the drop mark at r (empty: none); onto: a frame, else a line.
void ItemTree::setDropMark(const QRect& r, bool onto)
{
    if (r == m_dropMark && onto == m_dropOnto) return;
    m_dropMark = r;
    m_dropOnto = onto;
    viewport()->update();
}

/// The list, then the drop mark over it in the highlight colour.
void ItemTree::paintEvent(QPaintEvent* e)
{
    QTreeWidget::paintEvent(e);
    if (m_dropMark.isEmpty()) return;
    QPainter p(viewport());
    const QColor c = palette().color(QPalette::Highlight);
    if (m_dropOnto) {
        p.setPen(QPen(c, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(m_dropMark.adjusted(1, 1, -1, -1));
    } else {
        p.fillRect(m_dropMark, c);
    }
}

/// Puts a clone of it (with the entries of a menu or 3-click button, without keys) under parent (nullptr: top
/// level) at row and selects it; returns the clone. What Ctrl+drop does. Example: tree->cloneTo(item, nullptr, 0)
QTreeWidgetItem* ItemTree::cloneTo(QTreeWidgetItem* it, QTreeWidgetItem* parent, int row)
{
    QTreeWidgetItem* copy = it->clone();
    dropKeys(copy);
    insertAt(copy, parent, row);
    return copy;
}

/// Puts a new item under parent (nullptr: top level) at row, then (after newItemPlaced) selects it. The one
/// way new items get into the tree: added from the buttons or the command list, dropped commands, clones.
void ItemTree::insertAt(QTreeWidgetItem* it, QTreeWidgetItem* parent, int row)
{
    if (parent) { parent->insertChild(row, it); parent->setExpanded(true); }
    else insertTopLevelItem(row, it);
    emit newItemPlaced(it);
    setCurrentItem(it);
}

/// Puts a new item after the selected one (into a selected menu or 3-click button: at its end; nothing
/// selected: at the end) and selects it.
void ItemTree::insertAfterCurrent(QTreeWidgetItem* it)
{
    QTreeWidgetItem* cur = currentItem();
    if (!cur) insertAt(it, nullptr, topLevelItemCount());
    else if (ToolbarBuilder::hasEntries(QJsonObject::fromVariantMap(cur->data(0, Qt::UserRole).toMap())))
        insertAt(it, cur, cur->childCount());
    else if (QTreeWidgetItem* par = cur->parent()) insertAt(it, par, par->indexOfChild(cur) + 1);
    else insertAt(it, nullptr, indexOfTopLevelItem(cur) + 1);
}

/// A command from the list becomes a new entry where it was dropped (onto a menu: inside it). Own items are moved; with Ctrl held at the drop the item is cloned there instead (with
/// the entries of a menu or 3-click button, without keys).
void ItemTree::dropEvent(QDropEvent* e)
{
    setDropMark({}, false);
    auto finish = [this, e] {
        e->setDropAction(Qt::CopyAction);
        e->accept();
        stopAutoScroll();
        setState(NoState);
        viewport()->update();
    };
    if (e->mimeData()->hasFormat(CommandList::mimeFormat())) {
        QTreeWidgetItem* parent = nullptr;
        int row = 0;
        dropTarget(e, &parent, &row);
        insertAt(makeItem({{"command", QString::fromUtf8(e->mimeData()->data(CommandList::mimeFormat()))}}), parent, row);
        finish();
        return;
    }
    if (e->source() == this && (e->modifiers() & Qt::ControlModifier) && currentItem()) {   // Ctrl: a clone
        QTreeWidgetItem* parent = nullptr;
        int row = 0;
        dropTarget(e, &parent, &row);
        cloneTo(currentItem(), parent, row);
        finish();
        return;
    }
    if (e->source() == this && e->dropAction() == Qt::CopyAction) e->setDropAction(Qt::MoveAction);   // moved
    QTreeWidget::dropEvent(e);
}

// ------------------------------------------------------------------ the list of toolbars or context menus

/// The list of toolbars or context menus: takes drops of entries from the item tree and of commands from the
/// command list (bind tells it which tree).
ContainerList::ContainerList(QWidget* parent) : QListWidget(parent)
{
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);   // drops arrive there, in the coordinates itemAt expects
}

/// The tree whose entries the rows hold, and `store`, which adds entries to a row that is not shown (the
/// toolbar's or menu's entries kept by the page). The row shown is the tree.
void ContainerList::bind(ItemTree* tree, Store store)
{
    m_tree = tree;
    m_store = std::move(store);
}

/// The selected entries of the tree go to the end of row `row`'s toolbar or menu (a menu with what it holds),
/// as dropping them onto that row does; `copy` (Ctrl at the drop): copies without keys, the entries stay.
/// Then that row is shown with them selected. Returns how many went; 0 for the row shown itself.
/// Example: barList->moveTo(2, false)
int ContainerList::moveTo(int row, bool copy)
{
    if (!m_tree || row < 0 || row >= count() || row == currentRow()) return 0;
    const QJsonArray entries = m_tree->takeSelected(copy);
    putAtEnd(row, entries);
    return int(entries.size());
}

/// An entry for the command `commandId` at the end of row `row`'s toolbar or menu, as dropping the command onto
/// that row does; then that row is shown with it selected.
void ContainerList::addTo(int row, const QString& commandId)
{
    if (!m_tree || row < 0 || row >= count() || commandId.isEmpty()) return;
    putAtEnd(row, {QJsonObject{{"command", commandId}}});
}

/// Puts `entries` at the end of row `row` (into the tree when it is the row shown, else through the store),
/// shows that row and selects them.
void ContainerList::putAtEnd(int row, const QJsonArray& entries)
{
    if (entries.isEmpty()) return;
    if (row == currentRow()) m_tree->appendAtEnd(entries);
    else {
        m_store(row, entries);
        setCurrentRow(row);   // the page takes the tree back into the row shown before, then shows this one
    }
    m_tree->selectLast(int(entries.size()));
}

/// The row a drag at the mouse would go to, or -1: a command may go to any row, entries from the item tree
/// only to another one than they are in. Anything else is not taken.
int ContainerList::rowFor(QDropEvent* e) const
{
    const bool command = e->mimeData()->hasFormat(CommandList::mimeFormat());
    if (!command && !qobject_cast<ItemTree*>(e->source())) return -1;
    const QListWidgetItem* it = itemAt(e->position().toPoint());
    const int r = it ? row(it) : -1;
    return r >= 0 && (command || r != currentRow()) ? r : -1;
}

/// A drag comes in: taken if it holds entries from the item tree or a command (where it may go: dragMoveEvent).
void ContainerList::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasFormat(CommandList::mimeFormat()) || qobject_cast<ItemTree*>(e->source())) e->accept();
    else e->ignore();
}

/// Marks the row under the mouse with a frame when the drag can go there.
void ContainerList::dragMoveEvent(QDragMoveEvent* e)
{
    const int r = rowFor(e);
    setDropRow(r);
    if (r < 0) { e->ignore(); return; }
    e->setDropAction((e->modifiers() & Qt::ControlModifier) ? Qt::CopyAction : Qt::MoveAction);
    e->accept();
}

/// The drag left the list: no mark.
void ContainerList::dragLeaveEvent(QDragLeaveEvent* e)
{
    setDropRow(-1);
    e->accept();
}

/// The drop onto the row under the mouse: moveTo (Ctrl: copy) or addTo. The drag source is told "copied" either
/// way, so the item tree removes nothing itself: moveTo does.
void ContainerList::dropEvent(QDropEvent* e)
{
    const int r = rowFor(e);
    setDropRow(-1);
    if (r < 0) { e->ignore(); return; }
    if (e->mimeData()->hasFormat(CommandList::mimeFormat()))
        addTo(r, QString::fromUtf8(e->mimeData()->data(CommandList::mimeFormat())));
    else
        moveTo(r, (e->modifiers() & Qt::ControlModifier) != 0);
    e->setDropAction(Qt::CopyAction);
    e->accept();
}

/// Marks row `row` as the drop target (-1: none).
void ContainerList::setDropRow(int r)
{
    if (r == m_dropRow) return;
    m_dropRow = r;
    viewport()->update();
}

/// The list, then a frame in the highlight colour around the row a drop would go to.
void ContainerList::paintEvent(QPaintEvent* e)
{
    QListWidget::paintEvent(e);
    if (m_dropRow < 0 || !item(m_dropRow)) return;
    QPainter p(viewport());
    p.setPen(QPen(palette().color(QPalette::Highlight), 2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(visualItemRect(item(m_dropRow)).adjusted(1, 1, -1, -1));
}

/// Builds Customize Toolbars: the Toolbars tab (toolbar list, toolbar settings, item tree, "Action
/// properties", command list), the Context Menus tab and the Shortcuts tab; loads the current configuration.
/// Opened through open().
ToolbarEditor::ToolbarEditor(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Customize Toolbars"));
    resize(1080, 640);

    auto* root = new QVBoxLayout(this);
    m_tabs = new QTabWidget;
    m_tabs->setObjectName("editorTabs");
    root->addWidget(m_tabs, 1);
    auto* barsPage = new QWidget;
    auto* cols = new QHBoxLayout(barsPage);
    m_tabs->addTab(barsPage, tr("Toolbars"));
    m_tabs->addTab(buildShortcutsPage(), tr("Shortcuts"));
    m_contextPage = new ContextMenuPage;
    m_contextPage->setObjectName("contextMenuPage");
    m_tabs->addTab(m_contextPage, tr("Context Menus"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int i) { if (i == 1) fillShortcuts(); });

    // ---- left: toolbars and their properties
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("<b>Toolbars</b>")));
    m_barList = new ContainerList;
    m_barList->setObjectName("barList");
    m_barList->setToolTip(tr("Drop an action onto a toolbar here to move it there (Ctrl: copy it). "
                             "Right-click: Restore Default, Delete"));
    m_barList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_barList, &QWidget::customContextMenuRequested, this, &ToolbarEditor::barListMenu);
    left->addWidget(m_barList, 1);
    auto* barButtons = new QHBoxLayout;
    auto* newBarBtn = new QPushButton(tr("New"));
    newBarBtn->setObjectName("newBar");
    auto* delBarBtn = new QPushButton(tr("Delete"));
    barButtons->addWidget(newBarBtn);
    barButtons->addWidget(delBarBtn);
    left->addLayout(barButtons);

    auto* barForm = new QFormLayout;
    m_barTitle = new QLineEdit;
    m_barTitle->setObjectName("barTitle");
    m_barArea = new QComboBox;
    m_barArea->addItems({"top", "left", "right", "bottom", "path"});
    m_barArea->setToolTip(tr("Where the bar is: at a side of the window, or \"path\": beside every path field "
                             "(each file display has its own)"));
    m_barStyle = new QComboBox;
    m_barStyle->addItems({"icon", "text", "textBesideIcon", "textUnderIcon"});
    m_barIconSize = new QSpinBox;
    m_barIconSize->setRange(8, 64);
    m_barBreak = new QCheckBox(tr("Start on a new row"));
    m_barVisible = new QCheckBox(tr("Shown"));
    m_barVisible->setObjectName("barVisible");
    m_barFile = new QLineEdit;
    m_barFile->setObjectName("barFile");
    m_barFile->setToolTip(tr("The toolbar's file in the configuration folder (.json is added).\n"
                             "Empty: named after the title. A changed name replaces the old file when saved."));
    barForm->addRow(tr("Title"), m_barTitle);
    barForm->addRow(tr("Position"), m_barArea);
    barForm->addRow(tr("Button style"), m_barStyle);
    barForm->addRow(tr("Icon size"), m_barIconSize);
    barForm->addRow(QString(), m_barBreak);
    barForm->addRow(QString(), m_barVisible);
    // the background colour: a swatch button (the colour dialog) and one to go back to the style's
    m_barBg = new QPushButton;
    m_barBg->setObjectName("barBackgroundButton");
    m_barBg->setToolTip(tr("The toolbar's background colour (also: Alt+click on a free place of the toolbar)"));
    m_barBgClear = new QToolButton;
    m_barBgClear->setObjectName("barBackgroundClear");
    m_barBgClear->setText(tr("Default"));
    m_barBgClear->setToolTip(tr("As the style draws it"));
    auto* bgRow = new QHBoxLayout;
    bgRow->addWidget(m_barBg, 1);
    bgRow->addWidget(m_barBgClear);
    barForm->addRow(tr("Background"), bgRow);
    connect(m_barBg, &QPushButton::clicked, this, [this] {
        if (m_cur < 0) return;
        const QString now = m_bars[m_cur].value("background").toString();
        const QColor c = QColorDialog::getColor(now.isEmpty() ? palette().color(QPalette::Window) : QColor(now), this,
                                                tr("Toolbar Background"));
        if (!c.isValid()) return;
        m_bars[m_cur]["background"] = c.name();
        showBarBackground();
    });
    connect(m_barBgClear, &QToolButton::clicked, this, [this] {
        if (m_cur < 0) return;
        m_bars[m_cur].remove("background");
        showBarBackground();
    });
    barForm->addRow(tr("File"), m_barFile);
    left->addLayout(barForm);
    cols->addLayout(left, 2);

    // ---- middle: items of the selected toolbar
    auto* mid = new QVBoxLayout;
    mid->addWidget(new QLabel(tr("<b>Actions</b> (drag to reorder; drop onto a menu to nest; drag commands in from the right)")));
    m_tree = new ItemTree;
    m_tree->setObjectName("itemTree");
    m_tree->setIconSize(QSize(20, 20));
    softAlternateRows(m_tree);
    mid->addWidget(m_tree, 1);

    auto* itemButtons = new QHBoxLayout;
    auto addSimple = [&](const QString& text, const QJsonObject& proto) {
        auto* b = new QPushButton(text);
        itemButtons->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, proto] { m_tree->insertAfterCurrent(m_tree->makeItem(proto)); });
    };
    addSimple(tr("+ Separator"), {{"type", "separator"}});
    addSimple(tr("+ Menu"), {{"type", "menu"}, {"label", tr("New Menu")}});
    addSimple(tr("+ 3-Click Button"), {{"type", "clicks"}});
    addSimple(tr("+ Spacer"), {{"type", "spacer"}});
    addSimple(tr("+ Drives"), {{"type", "drives"}});
    addSimple(tr("+ Network Drives"), {{"type", "networkDrives"}});
    addSimple(tr("+ SFTP Bookmarks"), {{"type", "serverBookmarks"}});
    m_itemRemove = new QPushButton(tr("Remove"));
    m_itemRemove->setObjectName("itemRemove");
    itemButtons->addWidget(m_itemRemove);
    mid->addLayout(itemButtons);

    m_itemBox = new QGroupBox(tr("Action properties"));
    m_itemForm = new CommandForm(QStringLiteral("item"));   // the same fields as the Command Editor
    m_itemForm->setEmptyCommandMessage(tr("A button needs a command: the previous one is kept"));
    (new QVBoxLayout(m_itemBox))->addWidget(m_itemForm);

    m_showLabel = new QCheckBox(tr("Show the label next to the icon"));
    m_showLabel->setObjectName("showLabel");
    m_showLabel->setToolTip(tr("On or off for this button only; unchanged buttons follow the toolbar's button style"));
    m_itemForm->addLabelExtra(m_showLabel);
    m_entryStyle = new QComboBox;
    m_entryStyle->setObjectName("entryStyle");
    m_entryStyle->addItem(tr("Icon and text"), QString());
    m_entryStyle->addItem(tr("Text only"), QStringLiteral("text"));
    m_entryStyle->addItem(tr("Icon only (text as tooltip)"), QStringLiteral("icon"));
    m_itemForm->addRow(tr("Actions show"), m_entryStyle);
    m_menuArrow = new QCheckBox(tr("Show a small down arrow (\u25be) after the label"));
    m_menuArrow->setObjectName("menuArrow");
    m_menuArrow->setToolTip(tr("Tells menu buttons from plain buttons; off by default in the menu bar"));
    m_itemForm->addRow(tr("Arrow"), m_menuArrow);
    m_click = new QComboBox;
    m_click->setObjectName("clickButton");
    m_click->addItem(tr("Left (LMB)"), QStringLiteral("left"));
    m_click->addItem(tr("Right (RMB)"), QStringLiteral("right"));
    m_click->addItem(tr("Middle (MMB)"), QStringLiteral("middle"));
    m_click->setToolTip(tr("The mouse button this action of the 3-click button is for; the button looks like its "
                           "left-click action"));
    m_itemForm->addRow(tr("Mouse button"), m_click);
    mid->addWidget(m_itemBox);
    cols->addLayout(mid, 4);

    // ---- right: available commands
    m_commands = new CommandPicker(tr("Add to toolbar"), QString());
    cols->addWidget(m_commands, 3);

    // ---- bottom
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel
                                         | QDialogButtonBox::RestoreDefaults);
    root->addWidget(buttons);

    // ---- wiring
    connect(m_barList, &QListWidget::currentRowChanged, this, &ToolbarEditor::selectBar);
    m_tree->setEntryRules(&ToolbarBuilder::hasEntries, [this](QTreeWidgetItem* it) { refreshItemText(it); });
    m_barList->bind(m_tree, [this](int row, const QJsonArray& entries) {
        for (const QJsonValue& v : entries) m_items[row].append(v);
    });
    connect(newBarBtn, &QPushButton::clicked, this, &ToolbarEditor::newBar);
    connect(delBarBtn, &QPushButton::clicked, this, &ToolbarEditor::deleteBar);
    connect(m_barTitle, &QLineEdit::textEdited, this, &ToolbarEditor::applyBarEdit);
    connect(m_barArea, &QComboBox::activated, this, &ToolbarEditor::applyBarEdit);
    connect(m_barStyle, &QComboBox::activated, this, &ToolbarEditor::applyBarEdit);
    connect(m_barIconSize, &QSpinBox::valueChanged, this, &ToolbarEditor::applyBarEdit);
    connect(m_barBreak, &QCheckBox::toggled, this, &ToolbarEditor::applyBarEdit);
    connect(m_barVisible, &QCheckBox::toggled, this, &ToolbarEditor::applyBarEdit);
    connect(m_barFile, &QLineEdit::textEdited, this, &ToolbarEditor::applyBarEdit);

    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ToolbarEditor::onItemSelected);
    connect(m_itemRemove, &QPushButton::clicked, this, [this] {
        if (!ItemTree::mayRemove(m_tree->currentItem())) return;   // locked
        delete m_tree->currentItem();
        onItemSelected();
    });
    connect(m_itemForm, &CommandForm::edited, this, &ToolbarEditor::applyItemEdit);
    connect(m_showLabel, &QCheckBox::toggled, this, &ToolbarEditor::applyItemEdit);
    connect(m_entryStyle, &QComboBox::currentIndexChanged, this, &ToolbarEditor::applyItemEdit);
    connect(m_menuArrow, &QCheckBox::toggled, this, &ToolbarEditor::applyItemEdit);
    connect(m_click, &QComboBox::currentIndexChanged, this, &ToolbarEditor::applyItemEdit);
    connect(m_tree, &ItemTree::itemsInserted, this, [this](QTreeWidgetItem* parent, int, int) {
        if (parent && ToolbarBuilder::isClickButton(ItemTree::entryOf(parent))) refreshItemText(parent);   // it looks like its left-click action
    });
    connect(m_tree, &ItemTree::newItemPlaced, this, &ToolbarEditor::assignClick);
    connect(m_commands, &CommandPicker::chosen, this, &ToolbarEditor::addCommand);

    connect(buttons, &QDialogButtonBox::accepted, this, [this] { if (save()) accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { save(); });
    buttons->button(QDialogButtonBox::RestoreDefaults)->setText(tr("Restore All Defaults..."));
    buttons->button(QDialogButtonBox::RestoreDefaults)->setToolTip(
        tr("All toolbars, or all context menus on that tab. For one of them: right-click it in the list."));
    connect(buttons->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, this, [this] {
        if (m_tabs->currentWidget() == m_contextPage) {   // only the context menus
            if (QMessageBox::question(this, tr("Restore Defaults"),
                                      tr("Replace all context menus in this editor with the built-in ones?\n"
                                         "Nothing is saved until you press OK or Apply.")) == QMessageBox::Yes)
                m_contextPage->restoreDefaults();
            return;
        }
        if (QMessageBox::question(this, tr("Restore Defaults"),
                                  tr("Replace all toolbars in this editor with the built-in defaults?\n"
                                     "Nothing is saved until you press OK or Apply.")) == QMessageBox::Yes)
        {
            const QJsonObject keep = m_other;   // only the toolbars are restored; other settings stay
            const QJsonArray keys = m_hotkeys;   // and the keys without a button
            const QJsonObject menus = m_contextPage->menus();
            loadFrom(ToolbarBuilder::defaultConfig());
            m_other = keep;
            m_contextPage->load(menus);
            m_hotkeys = keys;
            if (m_tabs->currentIndex() == 1) fillShortcuts();
        }
    });

    loadFrom(ToolbarBuilder::loadConfig());
}

// ------------------------------------------------------------------ data <-> UI

/// Fills every tab from a configuration (the toolbars, "contextMenus", "hotkeys"; the rest is kept as is).
void ToolbarEditor::loadFrom(const QJsonObject& cfg)
{
    m_loading = true;
    m_other = cfg;
    m_other.remove("toolbars");
    m_other.remove("contextMenus");   // edited on the Context Menus tab
    m_other.remove("hotkeys");        // the keys without a button: on the Shortcuts tab
    m_hotkeys = cfg.value("hotkeys").toArray();
    m_contextPage->load(cfg.value("contextMenus").toObject());
    m_bars.clear();
    m_items.clear();
    m_cur = -1;
    m_barList->clear();
    m_tree->clear();
    for (const QJsonValue& v : cfg.value("toolbars").toArray()) putBar(int(m_bars.size()), v.toObject());
    m_loading = false;
    if (!m_bars.isEmpty()) m_barList->setCurrentRow(0);
    else selectBar(-1);
}

/// the current bar is the menu bar ("menus")
bool ToolbarEditor::barIsMenuBar() const
{
    return m_cur >= 0 && m_cur < m_bars.size() && m_bars[m_cur].value("id").toString() == QLatin1String("menus");
}

/// the current bar's own style shows text
bool ToolbarEditor::barShowsLabels() const
{
    return m_cur >= 0 && m_cur < m_bars.size() && m_bars[m_cur].value("style").toString("icon") != "icon";
}

/// Opens on one item: bar id + index path ("3" = 4th item, "2/0" = first entry of the 3rd item's menu).
bool ToolbarEditor::selectItem(const QString& barId, const QString& path)
{
    int row = -1;
    for (int i = 0; i < m_bars.size(); ++i)
        if (m_bars[i].value("id").toString() == barId) row = i;
    if (row < 0) return false;
    m_barList->setCurrentRow(row);
    QTreeWidgetItem* it = m_tree->invisibleRootItem();
    for (const QString& part : path.split('/', Qt::SkipEmptyParts)) {
        const int i = part.toInt();
        if (!it || i < 0 || i >= it->childCount()) return false;
        it = it->child(i);
    }
    if (!it || it == m_tree->invisibleRootItem()) return false;
    m_tree->setCurrentItem(it);
    m_tree->scrollToItem(it);
    return true;
}

/// Takes the item tree back into the current toolbar's items (before another toolbar is shown or saved).
void ToolbarEditor::commitCurrentBar()
{
    if (m_cur >= 0 && m_cur < m_items.size()) m_items[m_cur] = m_tree->entries();
}

/// Shows toolbar row (its settings and items; -1 = none) after taking the shown one's tree back.
void ToolbarEditor::selectBar(int row)
{
    if (m_loading) return;
    commitCurrentBar();
    m_cur = row;

    m_loading = true;
    m_tree->clear();
    const bool valid = row >= 0 && row < m_bars.size();
    m_barTitle->setEnabled(valid); m_barArea->setEnabled(valid); m_barStyle->setEnabled(valid);
    m_barIconSize->setEnabled(valid); m_barBreak->setEnabled(valid); m_tree->setEnabled(valid);
    m_barVisible->setEnabled(valid);
    m_barBg->setEnabled(valid);
    m_barFile->setEnabled(valid);
    if (valid) {
        const QJsonObject& b = m_bars[row];
        m_barTitle->setText(b.value("title").toString());
        m_barArea->setCurrentText(b.value("area").toString("top"));
        m_barStyle->setCurrentText(b.value("style").toString("icon"));
        m_barIconSize->setValue(b.value("iconSize").toInt(22));
        m_barBreak->setChecked(b.value("break").toBool());
        m_barVisible->setChecked(b.value("visible").toBool(true));
        showBarBackground();
        m_barFile->setText(b.value("file").toString());
        m_barFile->setPlaceholderText(ToolbarBuilder::proposedFileName(b.value("title").toString()));
        m_barFile->setStyleSheet(QString());
        m_tree->load(m_items[row]);
    }
    m_loading = false;
    onItemSelected();
}

/// the Background button: swatch and name, or "Default"
/// The background button shows the bar's colour (a swatch and its name), or "Default"
void ToolbarEditor::showBarBackground()
{
    const QString c = m_cur >= 0 && m_cur < m_bars.size() ? m_bars[m_cur].value("background").toString() : QString();
    if (c.isEmpty()) {
        m_barBg->setIcon(QIcon());
        m_barBg->setText(tr("Default"));
    } else {
        QPixmap swatch(16, 16);
        swatch.fill(QColor(c));
        m_barBg->setIcon(QIcon(swatch));
        m_barBg->setText(c);
    }
    m_barBgClear->setEnabled(!c.isEmpty());
}

/// Takes the toolbar fields (title, area, style, icon size, break, visible, file) into the current toolbar.
/// A file name taken by another toolbar is refused (shown in the field); empty = named after the title.
void ToolbarEditor::applyBarEdit()
{
    if (m_loading || m_cur < 0) return;
    QJsonObject& b = m_bars[m_cur];
    b["title"] = m_barTitle->text();
    b["area"] = m_barArea->currentText();
    b["style"] = m_barStyle->currentText();
    b["iconSize"] = m_barIconSize->value();
    if (m_barBreak->isChecked()) b["break"] = true; else b.remove("break");
    b["visible"] = m_barVisible->isChecked();
    // the file: as typed (made safe), unless another bar has it; empty = named after the title when saved
    m_barFile->setPlaceholderText(ToolbarBuilder::proposedFileName(b.value("title").toString()));
    const QString typed = m_barFile->text().trimmed();
    const QString file = ToolbarBuilder::toolbarFileName(typed);
    bool taken = false;
    for (int i = 0; i < m_bars.size(); ++i)
        if (i != m_cur && m_bars[i].value("file").toString().compare(file, Qt::CaseInsensitive) == 0) taken = true;
    if (typed.isEmpty()) {
        b.remove("file");
        m_barFile->setStyleSheet(QString());
        m_barFile->setToolTip(QString());
    } else if (file.isEmpty() || taken) {
        m_barFile->setStyleSheet(QStringLiteral("QLineEdit{border:1px solid red;}"));   // the old name stays
        m_barFile->setToolTip(taken ? tr("Another toolbar uses %1").arg(file) : tr("Not a usable file name"));
    } else {
        b["file"] = file;
        m_barFile->setStyleSheet(QString());
        m_barFile->setToolTip(file == typed ? QString() : tr("Saved as %1").arg(file));
    }
    showBarLine(m_cur);
}

/// One toolbar (with its "items") into the editor: its settings, its items and its line in the list.
/// row == number of bars: appended. Loading, New and Restore Default all go through here.
void ToolbarEditor::putBar(int row, QJsonObject bar)
{
    const QJsonArray items = bar.value("items").toArray();
    bar.remove("items");
    if (row >= m_bars.size()) {
        row = int(m_bars.size());
        m_bars << bar;
        m_items << items;
        const bool was = m_loading;
        m_loading = true;   // adding the first line would select it
        m_barList->addItem(QString());
        m_loading = was;
    } else {
        m_bars[row] = bar;
        m_items[row] = items;
    }
    showBarLine(row);
}

/// Shows toolbar row's line in the toolbar list: "Title  (id)".
void ToolbarEditor::showBarLine(int row)
{
    const QJsonObject& b = m_bars[row];
    m_barList->item(row)->setText(QString("%1  (%2)").arg(b.value("title").toString(), b.value("id").toString()));
}

/// Adds a new empty toolbar ("New Toolbar", a free id) and shows it.
void ToolbarEditor::newBar()
{
    commitCurrentBar();
    QString id;
    for (int n = 1;; ++n) {
        id = QString("bar%1").arg(n);
        bool taken = false;
        for (const QJsonObject& b : std::as_const(m_bars)) taken |= b.value("id").toString() == id;
        if (!taken) break;
    }
    putBar(int(m_bars.size()), QJsonObject{{"id", id}, {"title", tr("New Toolbar")}, {"area", "top"}, {"style", "icon"},
                                           {"iconSize", 22}, {"break", true}, {"visible", true}});
    m_barList->setCurrentRow(m_bars.size() - 1);
}

/// Deletes the current toolbar after asking; one with a locked action only in Expert mode. Not saved yet.
void ToolbarEditor::deleteBar()
{
    const int row = m_cur;
    if (row < 0) return;
    if (!DisplayConfig::expert() && ToolbarBuilder::anyLocked(m_tree->entries())) {
        QMessageBox::information(this, tr("Delete Toolbar"), tr("This toolbar holds actions that can't be deleted "
                                                              "(only in Expert mode: Preferences > Appearance)."));
        return;
    }
    if (QMessageBox::question(this, tr("Delete Toolbar"),
                              tr("Delete toolbar \"%1\"?").arg(m_bars[row].value("title").toString())) != QMessageBox::Yes)
        return;
    m_loading = true;
    m_bars.removeAt(row);
    m_items.removeAt(row);
    delete m_barList->takeItem(row);
    m_cur = -1;
    m_loading = false;
    selectBar(m_bars.isEmpty() ? -1 : qMin(row, m_bars.size() - 1));
    if (!m_bars.isEmpty()) m_barList->setCurrentRow(m_cur);
}

/// The shipped version of toolbar id (with its items); empty for a toolbar of one's own.
static QJsonObject shippedBar(const QString& id)
{
    for (const QJsonValue& v : ToolbarBuilder::defaultConfig().value("toolbars").toArray())
        if (v.toObject().value("id").toString() == id) return v.toObject();
    return {};
}

/// the shipped version of that toolbar (by its id); not saved yet
void ToolbarEditor::restoreBar(int row)
{
    if (row < 0 || row >= m_bars.size()) return;
    const QJsonObject bar = shippedBar(m_bars[row].value("id").toString());
    if (bar.isEmpty()) return;   // a toolbar of one's own: nothing shipped to go back to
    commitCurrentBar();
    putBar(row, bar);   // as when the editor is opened
    m_cur = -1;   // shown again from what was just set, without taking the old tree back
    selectBar(row);
    m_barList->setCurrentRow(row);
}

/// The right-click menu of the toolbar list: Restore Default of the toolbar under the mouse (shipped ones
/// only), Delete...
/// The right-click menu of a list of bars or context menus (named name), starting with "Restore Default of
/// "title"" (actionName, tooltip tip) that runs restore; the caller adds more and shows it.
/// Used by barListMenu and the Context Menus tab.
QMenu* ToolbarEditor::restoreMenu(QWidget* parent, const char* name, const QString& title, const char* actionName,
                                  const QString& tip, std::function<void()> restore)
{
    auto* m = new QMenu(parent);
    m->setObjectName(QLatin1String(name));
    m->setToolTipsVisible(true);
    QAction* a = m->addAction(tr("Restore Default of \"%1\"").arg(title));
    a->setObjectName(QLatin1String(actionName));
    a->setToolTip(tip);
    QObject::connect(a, &QAction::triggered, parent, std::move(restore));
    return m;
}

void ToolbarEditor::barListMenu(const QPoint& at)
{
    QListWidgetItem* item = m_barList->itemAt(at);
    if (!item) return;
    const int row = m_barList->row(item);
    m_barList->setCurrentRow(row);
    QMenu* m = restoreMenu(this, "barListMenu", m_bars[row].value("title").toString(), "barRestoreDefault",
                           tr("Its buttons and settings as shipped (nothing is saved until OK or Apply)"),
                           [this, row] { restoreBar(row); });
    QAction* restore = m->actions().constFirst();
    if (shippedBar(m_bars[row].value("id").toString()).isEmpty()) {
        restore->setEnabled(false);
        restore->setToolTip(tr("A toolbar of your own: there is no shipped version of it"));
    }
    QAction* del = m->addAction(tr("Delete..."));
    del->setObjectName("barDelete");
    connect(del, &QAction::triggered, this, &ToolbarEditor::deleteBar);
    ContextMenu::exec(m);   // at the pointer
}

// ------------------------------------------------------------------ item tree

/// Shows the item's icon, name, shortcut and tooltip from its entry (commands, menus, separators, spacers,
/// drive and bookmark lists).
void ToolbarEditor::refreshItemText(QTreeWidgetItem* it)
{
    const QJsonObject o = ItemTree::entryOf(it);
    const QString type = o.value("type").toString();
    QIcon icon;
    QString text, shortcut, tip;
    if (type == "separator") {
        text = tr("\u2014\u2014\u2014 separator \u2014\u2014\u2014");
    } else if (type == "spacer") {
        text = tr("\u2194 flexible spacer");
    } else if (type == "drives") {
        text = o.value("removable").toBool(true) ? tr("\u25a4 local and removable drives (automatic)")
                                                 : tr("\u25a4 local drives (automatic)");
    } else if (type == "networkDrives") {
        text = tr("\u25a4 network drives (automatic)");
        icon = Icons::get("folder-remote");
    } else if (type == "serverBookmarks") {
        text = tr("\u2630 SFTP bookmarks (automatic)");
        icon = Icons::get("network-server");
    } else if (type == "menu") {
        text = tr("%1  (menu)").arg(o.value("label").toString());
        icon = Icons::get(o.value("icon").toString());
    } else if (type == "clicks") {   // looks like its left-click action
        text = tr("3-click button");
        for (int i = 0; i < it->childCount(); ++i)
            if (ToolbarBuilder::clickOf(ItemTree::entryOf(it->child(i))) == Qt::LeftButton) {
                text = tr("%1  (3-click button)").arg(ToolbarBuilder::actionName(ItemTree::entryOf(it->child(i))));
                icon = it->child(i)->icon(0);
                break;
            }
    } else {
        const QString id = o.value("command").toString();
        const Command* c = CommandRegistry::leadCommand(id);   // also one-line commands and multi-line functions
        const QString label = o.value("label").toString();
        const bool program = c && c->id == QLatin1String(Cmd::ItemExec);   // a program's command line: shown as typed
        text = label.isEmpty() ? (c && !program ? c->text : id.section(u'\n', 0, 0)) : label;
        if (c && CommandRegistry::isFunction(id)) {
            QList<CommandRegistry::FunctionLine> lines;
            CommandRegistry::parseFunction(id, &lines);
            if (lines.size() > 1) text += tr("   (%n commands)", nullptr, int(lines.size()));
        }
        if (!c) text += tr("   \u26a0 unknown command");
        shortcut = ToolbarBuilder::keyText(o);
        icon = Icons::get(o.value("icon").toString());
        if (icon.isNull() && c) icon = Icons::get(c->iconName);
        tip = commandText(o);   // the action name, with its arguments
        if (it->parent() && ToolbarBuilder::isClickButton(ItemTree::entryOf(it->parent()))) {   // LMB / RMB / MMB first
            const Qt::MouseButton b = ToolbarBuilder::clickOf(o);
            text = (b == Qt::RightButton ? tr("RMB") : b == Qt::MiddleButton ? tr("MMB") : tr("LMB")) + u' ' + text;
        }
    }
    it->setIcon(0, icon);
    it->setText(1, text);
    it->setText(2, shortcut);
    it->setToolTip(1, tip);
}

/// An action put into a click button gets the first mouse button not taken yet there (left, right, middle;
/// all taken: left). Nothing for other items or one that has a "click" already. On ItemTree::newItemPlaced.
void ToolbarEditor::assignClick(QTreeWidgetItem* it)
{
    QTreeWidgetItem* p = it ? it->parent() : nullptr;
    QJsonObject o = it ? ItemTree::entryOf(it) : QJsonObject();
    if (!p || !ToolbarBuilder::isClickButton(ItemTree::entryOf(p)) || o.contains("click") || !o.value("type").toString().isEmpty()) return;
    QSet<int> taken;
    for (int i = 0; i < p->childCount(); ++i)
        if (p->child(i) != it) taken.insert(ToolbarBuilder::clickOf(ItemTree::entryOf(p->child(i))));
    o["click"] = !taken.contains(Qt::LeftButton) ? "left" : !taken.contains(Qt::RightButton) ? "right"
               : !taken.contains(Qt::MiddleButton) ? "middle" : "left";
    it->setData(0, Qt::UserRole, o.toVariantMap());
    refreshItemText(it);
    refreshItemText(p);
}

/// Adds a button for command id after the selected item (a double-click in the command list).
void ToolbarEditor::addCommand(const QString& id)
{
    if (m_cur < 0) return;
    m_tree->addCommand(id);
}

/// Whether it is a button on the bar itself: a top-level item, or an action of a top-level click button.
/// Only those have a tooltip and their own label setting.
static bool onBar(const QTreeWidgetItem* it)
{
    const QTreeWidgetItem* p = it ? it->parent() : nullptr;
    return it && (!p || (!p->parent() && ToolbarBuilder::isClickButton(QJsonObject::fromVariantMap(p->data(0, Qt::UserRole).toMap()))));
}

/// Fills "Action properties" from the selected item: which fields apply (commands, menus, top-level
/// buttons, the mouse button of a click button's action), the lock, and whether it may be removed.
void ToolbarEditor::onItemSelected()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    m_loading = true;
    const QJsonObject o = it ? ItemTree::entryOf(it) : QJsonObject();
    const QString type = o.value("type").toString();
    const bool isCmd = it && type.isEmpty();
    const bool isMenuItem = it && ToolbarBuilder::isMenu(o);
    m_itemBox->setEnabled(isCmd || isMenuItem);
    m_itemForm->setCommandEditable(isCmd, isCmd || !isMenuItem ? QString() : tr("(menu)"));
    m_itemForm->load(o);
    m_itemForm->setLockAvailable(isCmd || isMenuItem);
    m_itemRemove->setEnabled(it && ItemTree::mayRemove(it));
    m_itemRemove->setToolTip(it && !m_itemRemove->isEnabled() ? ToolbarBuilder::lockedMessage() : QString());
    const bool topButton = isCmd && onBar(it);   // entries inside menus always show their text
    m_itemForm->setRowVisible(CommandForm::IconRow, isCmd || isMenuItem);
    m_itemForm->setRowVisible(CommandForm::TipRow, topButton);   // only the bar's own buttons show a tooltip
    m_itemForm->setRowVisible(CommandForm::ShortcutRow, isCmd);

    m_showLabel->setVisible(topButton);
    m_showLabel->setChecked(o.contains("showLabel") ? o.value("showLabel").toBool() : barShowsLabels());
    m_itemForm->formLayout()->setRowVisible(m_entryStyle, isMenuItem);
    m_itemForm->formLayout()->setRowVisible(m_menuArrow, isMenuItem && !it->parent());
    const bool clickEntry = isCmd && it->parent() && ToolbarBuilder::isClickButton(ItemTree::entryOf(it->parent()));
    m_itemForm->formLayout()->setRowVisible(m_click, clickEntry);
    m_click->setCurrentIndex(ToolbarBuilder::clickOf(o) == Qt::RightButton ? 1 : ToolbarBuilder::clickOf(o) == Qt::MiddleButton ? 2 : 0);
    m_menuArrow->setChecked(o.contains("arrow") ? o.value("arrow").toBool() : !barIsMenuBar());
    m_entryStyle->setCurrentIndex(qMax(0, m_entryStyle->findData(o.value("entryStyle").toString())));
    m_loading = false;
}

/// The command as one line of text: its own arguments written after it ("nav.goto D:\Projects"),
/// so they never have to be edited as JSON. Several lines (a function) are shown as they are.
/// Its counterpart is storeCommand.
QString ToolbarEditor::commandText(const QJsonObject& item)
{
    const QString cmd = item.value("command").toString();
    const QVariantMap args = item.value("args").toObject().toVariantMap();
    if (args.isEmpty() || CommandRegistry::isFunction(cmd)) return cmd;
    QString id;
    QVariantMap all;
    if (!CommandRegistry::parseLine(cmd, &id, &all)) return cmd;
    for (auto it = args.cbegin(); it != args.cend(); ++it) all.insert(it.key(), it.value());
    return CommandRegistry::formatLine(id, all);
}

/// What is typed goes back as "command" + "args" for a single built-in command (so the file stays as
/// before: {"command": "nav.goto", "args": {"path": ...}}); one-line commands and functions as typed.
/// Arguments that cannot be written on one line (formatLine leaves them out) are kept.
void ToolbarEditor::storeCommand(QJsonObject& item, const QString& text)
{
    QVariantMap kept;
    {
        const QVariantMap old = item.value("args").toObject().toVariantMap();
        QString oldId;
        QVariantMap oldAll;
        const QString oldCmd = item.value("command").toString();
        if (!CommandRegistry::isFunction(oldCmd) && CommandRegistry::parseLine(oldCmd, &oldId, &oldAll)) {
            for (auto it = old.cbegin(); it != old.cend(); ++it) oldAll.insert(it.key(), it.value());
            CommandRegistry::formatLine(oldId, oldAll, &kept);
        }
    }
    QString id;
    QVariantMap args;
    if (!CommandRegistry::isFunction(text) && CommandRegistry::parseLine(text, &id, &args) && id.contains(u'.')) {
        for (auto it = kept.cbegin(); it != kept.cend(); ++it) if (!args.contains(it.key())) args.insert(it.key(), it.value());
        item["command"] = id;
        if (args.isEmpty()) item.remove("args");
        else item["args"] = QJsonObject::fromVariantMap(args);
        return;
    }
    item["command"] = text;
    if (kept.isEmpty()) item.remove("args");
    else item["args"] = QJsonObject::fromVariantMap(kept);
}

/// Takes "Action properties" into the selected item: command (an empty or locked one keeps the old one),
/// label, tooltip, icon, shortcut, lock, entry style, menu arrow, per-button label.
void ToolbarEditor::applyItemEdit()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    if (!it || m_loading) return;
    QJsonObject o = ItemTree::entryOf(it);
    auto setOrRemove = [&o](const char* key, const QString& v) {
        if (v.isEmpty()) o.remove(key); else o[key] = v;
    };
    m_itemForm->store(o);   // command, label, tooltip, icon, shortcut, lock
    if (o.value("type").toString().isEmpty() && it->parent() && ToolbarBuilder::isClickButton(ItemTree::entryOf(it->parent())))
        o["click"] = m_click->currentData().toString();
    if (ToolbarBuilder::isMenu(o)) setOrRemove("entryStyle", m_entryStyle->currentData().toString());
    if (ToolbarBuilder::isMenu(o) && !it->parent()) {   // stored only where it differs from the bar's default
        if (m_menuArrow->isChecked() == !barIsMenuBar()) o.remove("arrow");
        else o["arrow"] = m_menuArrow->isChecked();
    }
    // per-button label: stored only where it differs from the toolbar's style
    if (onBar(it) && o.value("type").toString().isEmpty()) {
        if (m_showLabel->isChecked() == barShowsLabels()) o.remove("showLabel");
        else o["showLabel"] = m_showLabel->isChecked();
    }
    it->setData(0, Qt::UserRole, o.toVariantMap());
    refreshItemText(it);
    if (it->parent() && ToolbarBuilder::isClickButton(ItemTree::entryOf(it->parent()))) refreshItemText(it->parent());
    ItemTree::showEnabled(it);   // the lock behind the name
}

// ------------------------------------------------------------------ saving

/// The configuration as save() would write it: the toolbars with their items, the context menus, the keys
/// without a button and everything else as loaded. Also feeds the Shortcuts tab (unsaved edits included).
QJsonObject ToolbarEditor::currentConfig()
{
    commitCurrentBar();
    QJsonArray bars;
    QStringList files;
    for (const QJsonObject& b : std::as_const(m_bars)) files << b.value("file").toString();
    for (int i = 0; i < m_bars.size(); ++i) {
        QJsonObject b = m_bars[i];
        b["items"] = m_items[i];
        if (b.value("file").toString().isEmpty()) {   // a new bar: a file named after its title
            const QString base = ToolbarBuilder::proposedFileName(b.value("title").toString());
            QString f = base;
            for (int n = 2; files.contains(f, Qt::CaseInsensitive); ++n)
                f = QFileInfo(base).completeBaseName() + QStringLiteral("_%1.json").arg(n);
            files << f;
            b["file"] = f;
        }
        bars << b;
    }
    QJsonObject all = m_other;
    all["toolbars"] = bars;
    all["contextMenus"] = m_contextPage->menus();
    all["hotkeys"] = m_hotkeys;
    return all;
}

/// Customize Toolbars, not modal and once for the app (the open one comes to the front), optionally on
/// one entry; an open button editor (ButtonEditDialog) closes, as with its Advanced... button.
/// Example: ToolbarEditor::open(window, "main", "2/0")
ToolbarEditor* ToolbarEditor::open(Window* l, const QString& barId, const QString& path)
{
    if (ButtonEditDialog* small = findSingle<ButtonEditDialog>()) small->closeForEditor();
    ToolbarEditor* ed = showSingle<ToolbarEditor>([l] { return new ToolbarEditor(l); });
    if (!barId.isEmpty()) ed->selectItem(barId, path);
    return ed;
}

/// Writes the configuration (toolbars, context menus, keys without a button; the rest as it is on disk now)
/// and rebuilds every window's toolbars. False, with a message, when the file can't be written.
bool ToolbarEditor::save()
{
    // everything but the toolbars as it is on disk now: Preferences may have changed it meanwhile
    {
        QJsonObject now = ToolbarBuilder::loadConfig();
        now.remove("toolbars");
        now.remove("contextMenus");
        now.remove("hotkeys");
        m_other = now;
    }
    if (!ToolbarBuilder::saveUserConfig(currentConfig())) {
        QMessageBox::warning(this, tr("Customize Toolbars"),
                             tr("Could not write %1").arg(ToolbarBuilder::userConfigPath()));
        return false;
    }
    Window::reloadAllToolbars();
    return true;
}

// ------------------------------------------------------------------ the Shortcuts tab

/// Builds the Shortcuts tab: the filter, the table (Key | Action | Command | Where) and its buttons
/// New Shortcut..., Edit..., Clone..., Delete.
QWidget* ToolbarEditor::buildShortcutsPage()
{
    auto* page = new QWidget;
    auto* lay = new QVBoxLayout(page);
    m_keyFilter = new QLineEdit;
    m_keyFilter->setObjectName("shortcutFilter");
    m_keyFilter->setPlaceholderText(tr("Filter by key, action, command or place"));
    m_keyFilter->setClearButtonEnabled(true);
    lay->addWidget(m_keyFilter);
    m_keys = new QTreeWidget;
    m_keys->setObjectName("shortcutTable");
    m_keys->setRootIsDecorated(false);
    m_keys->setAlternatingRowColors(true);
    m_keys->setUniformRowHeights(true);
    m_keys->setHeaderLabels({tr("Key"), tr("Action"), tr("Command"), tr("Where")});
    m_keys->setSortingEnabled(true);
    m_keys->sortByColumn(0, Qt::AscendingOrder);
    m_keys->header()->setSectionResizeMode(QHeaderView::Interactive);
    lay->addWidget(m_keys, 1);
    m_keySummary = new QLabel;
    m_keySummary->setObjectName("shortcutSummary");
    m_keySummary->setWordWrap(true);
    lay->addWidget(m_keySummary);

    connect(m_keyFilter, &QLineEdit::textChanged, this, [this](const QString& text) {
        for (int i = 0; i < m_keys->topLevelItemCount(); ++i) {
            QTreeWidgetItem* it = m_keys->topLevelItem(i);
            bool match = text.isEmpty();
            for (int c = 0; c < m_keys->columnCount() && !match; ++c)
                match = it->text(c).contains(text, Qt::CaseInsensitive);
            it->setHidden(!match);
        }
    });
    // the entry's Command Editor (double-click, Edit...); New / Delete beside it
    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(tr("New Shortcut..."));
    add->setObjectName("shortcutNew");
    add->setToolTip(tr("A key that runs a command, without a button or menu entry"));
    m_keyEdit = new QPushButton(tr("Edit..."));
    m_keyEdit->setObjectName("shortcutEdit");
    m_keyEdit->setToolTip(tr("The Command Editor for this key and its command"));
    m_keyRemove = new QPushButton(tr("Delete"));
    m_keyRemove->setObjectName("shortcutRemove");
    m_keyRemove->setToolTip(tr("A key without a button goes; a button or menu entry only loses its key"));
    m_keyClone = new QPushButton(tr("Clone..."));
    m_keyClone->setObjectName("shortcutClone");
    m_keyClone->setToolTip(tr("A new key without a button for the same command: choose its key in the Command Editor"));
    row->addWidget(add);
    row->addWidget(m_keyEdit);
    row->addWidget(m_keyClone);
    row->addWidget(m_keyRemove);
    row->addStretch(1);
    lay->addLayout(row);
    auto updateButtons = [this] {
        const bool on = m_keys->currentItem() && !m_keys->currentItem()->isHidden();
        m_keyEdit->setEnabled(on);
        m_keyClone->setEnabled(on);
        m_keyRemove->setEnabled(on);
    };
    connect(m_keys, &QTreeWidget::currentItemChanged, this, updateButtons);
    connect(add, &QPushButton::clicked, this, [this] { newShortcut(); });
    connect(m_keyEdit, &QPushButton::clicked, this, [this] { editShortcut(m_keys->currentItem()); });
    connect(m_keyClone, &QPushButton::clicked, this, [this] { cloneShortcut(m_keys->currentItem()); });
    connect(m_keyRemove, &QPushButton::clicked, this, [this] { removeShortcut(m_keys->currentItem()); });
    connect(m_keys, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) { editShortcut(it); });
    connect(m_keys, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* row, int column) {
        if (column == 0) setShortcutEnabled(row, row->checkState(0) == Qt::Checked);
    });
    updateButtons();
    return page;
}

/// the Shortcuts tab: every key of the toolbars and menus in one table
void ToolbarEditor::showShortcuts()
{
    m_tabs->setCurrentIndex(1);
    fillShortcuts();
}

namespace {
/// one key: of a toolbar button / menu entry (bar + path) or of a key without a button (hotkey >= 0)
struct KeyRow {
    QString key, portable, action, command, where, bar, path;
    int hotkey = -1;
    bool keyOn = true;     // the row's check box: a key without a button not "disabled", a button's key not "keyDisabled"
    bool entryOn = true;   // the button or menu entry itself is on
    bool active() const { return keyOn && entryOn; }   // the key works (only these can clash)
};

/// Every key in cfg, one row each: toolbar buttons and menu entries, keys without a button, then the context
/// menus' entries (a toolbar key wins), with whether the key and its entry are on.
QList<KeyRow> keyRows(const QJsonObject& cfg)
{
    QList<KeyRow> rows;
    auto rowFor = [](const QJsonObject& o, const QString& where) -> std::optional<KeyRow> {
        const QKeySequence seq(o.value("shortcut").toString());
        if (seq.isEmpty()) return std::nullopt;
        const QString id = o.value("command").toString();
        QString command = ToolbarEditor::commandText(o).section(u'\n', 0, 0).trimmed();
        if (CommandRegistry::isFunction(id)) command += QStringLiteral(" …");
        KeyRow r;
        r.key = seq.toString(QKeySequence::NativeText);
        r.portable = seq.toString(QKeySequence::PortableText);
        r.action = ToolbarBuilder::actionName(o);
        r.command = command;
        r.where = where;
        r.entryOn = ToolbarBuilder::isEnabled(o);
        r.keyOn = ToolbarBuilder::isKeyEnabled(o);
        return r;
    };
    std::function<void(const QJsonArray&, const QString&, const QString&, const QString&, bool)> walk;
    walk = [&](const QJsonArray& items, const QString& bar, const QString& where, const QString& prefix, bool menuOn) {
        for (int i = 0; i < items.size(); ++i) {
            const QJsonObject o = items[i].toObject();
            const QString path = prefix.isEmpty() ? QString::number(i) : prefix + '/' + QString::number(i);
            if (ToolbarBuilder::isClickButton(o)) {   // its actions are on the bar itself
                walk(o.value("items").toArray(), bar, where, path, menuOn && ToolbarBuilder::isEnabled(o));
                continue;
            }
            if (ToolbarBuilder::isMenu(o)) {
                QString label = o.value("label").toString();
                label.remove(u'&');
                walk(o.value("items").toArray(), bar, where + QStringLiteral(" > ") + label, path,
                     menuOn && ToolbarBuilder::isEnabled(o));   // a menu switched off: all of its entries
                continue;
            }
            if (auto r = rowFor(o, where)) {
                r->bar = bar;
                r->path = path;
                r->entryOn = r->entryOn && menuOn;
                rows << *r;
            }
        }
    };
    for (const QJsonValue& v : cfg.value("toolbars").toArray()) {
        const QJsonObject b = v.toObject();
        walk(b.value("items").toArray(), b.value("id").toString(), b.value("title").toString(), QString(), true);
    }
    const QJsonArray keys = cfg.value("hotkeys").toArray();
    for (int i = 0; i < keys.size(); ++i)
        if (auto r = rowFor(keys[i].toObject(), QObject::tr("No button"))) {
            r->hotkey = i;
            r->keyOn = r->entryOn;   // a key without a button: its "disabled" is the key's switch
            r->entryOn = true;
            rows << *r;
        }
    // the context menus' entries: bar "@<menu id>" (they come after the toolbars: a toolbar key wins)
    const QJsonObject menus = cfg.value("contextMenus").toObject();
    for (const QString& id : ContextMenu::menuIds())
        walk(menus.value(id).toObject().value("items").toArray(), QStringLiteral("@") + id,
             QObject::tr("Context menu: %1").arg(ContextMenu::menuTitle(id)), QString(), true);
    return rows;
}
} // namespace

/// Who uses `key` in cfg (toolbars, menus and keys without a button), as "Action (where)", without the
/// entry at bar/path, or hotkey number skipHotkey
QStringList ToolbarEditor::keyUsers(const QJsonObject& cfg, const QString& portableKey, const QString& skipBar,
                                    const QString& skipPath, int skipHotkey)
{
    const QString want = QKeySequence(portableKey).toString(QKeySequence::PortableText);
    QStringList out;
    for (const KeyRow& r : keyRows(cfg)) {
        if (r.portable != want || !r.active()) continue;   // keys switched off clash with nothing
        if (r.hotkey >= 0 ? r.hotkey == skipHotkey : (r.bar == skipBar && r.path == skipPath)) continue;
        out << r.action + QStringLiteral(" (") + r.where + u')';
    }
    return out;
}

/// Fills the Shortcuts tab from the configuration being edited (unsaved edits too): every key, keys used
/// twice marked, keys that do nothing grey; the selected row stays selected.
void ToolbarEditor::fillShortcuts()
{
    const QList<KeyRow> rows = keyRows(currentConfig());   // includes edits not saved yet
    QHash<QString, QStringList> uses;   // key -> where it is used
    for (const KeyRow& r : rows)
        if (r.active()) uses[r.portable] << r.action + QStringLiteral(" (") + r.where + ')';

    // keep the selected row selected
    const QTreeWidgetItem* cur = m_keys->currentItem();
    const QString curBar = cur ? cur->data(0, Qt::UserRole).toString() : QString();
    const QString curPath = cur ? cur->data(0, Qt::UserRole + 1).toString() : QString();
    const int curHotkey = cur ? cur->data(0, Qt::UserRole + 3).toInt() : -2;

    m_keys->setSortingEnabled(false);
    m_keys->clear();
    QSet<QString> conflictKeys;
    QTreeWidgetItem* select = nullptr;
    for (const KeyRow& r : rows) {
        auto* it = new QTreeWidgetItem(QStringList{r.key, r.action, r.command, r.where});
        it->setData(0, Qt::UserRole, r.bar);
        it->setData(0, Qt::UserRole + 1, r.path);
        it->setData(0, Qt::UserRole + 3, r.hotkey);
        if (const Command* c = CommandRegistry::leadCommand(r.command)) it->setIcon(1, Icons::get(c->iconName));
        it->setToolTip(2, r.command);
        if (r.hotkey >= 0) {
            QFont f = it->font(3);
            f.setItalic(true);
            it->setFont(3, f);
        }
        // the check box: the key on or off (the entry stays); grey when the key does nothing
        if (DisplayConfig::expert()) {
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(0, r.keyOn ? Qt::Checked : Qt::Unchecked);
            it->setToolTip(0, !r.entryOn ? tr("The button or menu entry is switched off, so its key does nothing")
                              : r.keyOn ? tr("On: uncheck to switch the key off (it is kept)")
                                        : tr("Off: the key does nothing; check to use it again"));
        } else if (!r.active()) {   // no check box; grey below
            it->setToolTip(0, !r.entryOn ? tr("The button or menu entry is switched off, so its key does nothing")
                                         : tr("Off: the key does nothing (Expert mode in Preferences > Appearance "
                                              "shows the switches)"));
        }
        if (!r.active()) {
            const QColor grey = m_keys->palette().color(QPalette::Disabled, QPalette::Text);
            for (int c = 0; c < 4; ++c) {
                it->setForeground(c, grey);
                QFont f = it->font(c);
                f.setStrikeOut(true);
                it->setFont(c, f);
            }
        }
        if (r.active() && uses.value(r.portable).size() > 1) {
            conflictKeys.insert(r.portable);
            QStringList others = uses.value(r.portable);
            others.removeOne(r.action + QStringLiteral(" (") + r.where + ')');
            for (int c = 0; c < 4; ++c) {
                it->setForeground(c, QColor(0xC0, 0x20, 0x20));
                it->setToolTip(c, tr("%1 is also used by: %2").arg(r.key, others.join(QStringLiteral(", "))));
            }
            it->setData(0, Qt::UserRole + 2, true);   // a conflict
        }
        m_keys->addTopLevelItem(it);
        if (r.hotkey >= 0 ? r.hotkey == curHotkey : (curHotkey < 0 && r.bar == curBar && r.path == curPath && !curBar.isEmpty()))
            select = it;
    }
    const int conflicts = int(conflictKeys.size());
    m_keys->setSortingEnabled(true);
    for (int c = 0; c < 4; ++c) m_keys->resizeColumnToContents(c);
    if (select) m_keys->setCurrentItem(select);
    QString summary = tr("%n shortcut(s).", nullptr, int(rows.size()));
    if (conflicts)
        summary += QLatin1Char(' ') + tr("%n key(s) used more than once (red): only one of them works.", nullptr, conflicts);
    summary += QLatin1Char(' ') + tr("Double-click a row to edit it. Keys without a button say so under Where.");
    m_keySummary->setText(summary);
    emit m_keyFilter->textChanged(m_keyFilter->text());   // the filter typed before
}

/// The Shortcuts tab's New Shortcut...: the Command Editor (not modal) on a new key without a button; OK puts
/// it into this editor (saved with OK / Apply here).
ButtonEditDialog* ToolbarEditor::newShortcut()
{
    return editShortcut(nullptr);
}

/// The Shortcuts tab's Edit... (or a double-click): the Command Editor on the row's entry; OK puts the result
/// back here (saved with OK / Apply here). nullptr without a row.
ButtonEditDialog* ToolbarEditor::editShortcut(QTreeWidgetItem* row)
{
    return openShortcut(row, false);
}

/// Clone...: the Command Editor on a new key without a button with the row's command and name (no key)
ButtonEditDialog* ToolbarEditor::cloneShortcut(QTreeWidgetItem* row)
{
    return row ? openShortcut(row, true) : nullptr;
}

/// The entry of `row` (none: a new key); clone: a new key without a button with the row's command and name
ButtonEditDialog* ToolbarEditor::openShortcut(QTreeWidgetItem* row, bool clone)
{
    QString bar = row ? row->data(0, Qt::UserRole).toString() : QString();
    QString path = row ? row->data(0, Qt::UserRole + 1).toString() : QString();
    int hotkey = row ? row->data(0, Qt::UserRole + 3).toInt() : -1;
    if (bar.startsWith(u'@')) {   // a context menu entry: edited on the Context Menus tab
        m_tabs->setCurrentWidget(m_contextPage);
        if (m_contextPage->selectEntry(bar.mid(1), path))
            if (auto* key = m_contextPage->findChild<QWidget*>("contextShortcut")) key->setFocus();
        return nullptr;
    }
    QJsonObject item;
    if (!row) {
        item = QJsonObject();
    } else if (hotkey >= 0) {
        if (hotkey >= m_hotkeys.size()) return nullptr;
        item = m_hotkeys.at(hotkey).toObject();
    } else {
        m_tabs->blockSignals(true);   // stays on this tab; the entry is found through the Toolbars tab
        const bool found = selectItem(bar, path);
        m_tabs->blockSignals(false);
        if (!found || !m_tree->currentItem()) return nullptr;
        item = ItemTree::entryOf(m_tree->currentItem());
    }
    if (clone) {   // the command (and its name) only: the copy needs a key of its own
        QJsonObject copy;
        for (const char* k : {"command", "args", "label"})
            if (item.contains(k)) copy[k] = item.value(k);
        item = copy;
        bar.clear();
        path.clear();
        hotkey = -1;
    }
    const bool isNew = !row || clone;
    const auto kind = isNew || hotkey >= 0 ? ButtonEditDialog::Kind::Key : ButtonEditDialog::Kind::Button;
    auto* dlg = new ButtonEditDialog(nullptr, item, kind, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    QPointer<ToolbarEditor> self(this);
    dlg->setKeyCheck([self, bar, path, hotkey](const QString& key) {
        return self ? keyUsers(self->currentConfig(), key, bar, path, hotkey).join(QStringLiteral(", ")) : QString();
    });
    connect(dlg, &QDialog::accepted, this, [this, dlg, isNew, hotkey, bar, path] {
        const QJsonObject o = dlg->result();
        if (isNew) {
            m_hotkeys.append(o);
        } else if (hotkey >= 0) {
            if (hotkey < m_hotkeys.size()) m_hotkeys[hotkey] = o;
        } else if (selectItem(bar, path) && m_tree->currentItem()) {
            QTreeWidgetItem* it = m_tree->currentItem();
            it->setData(0, Qt::UserRole, o.toVariantMap());
            refreshItemText(it);
            onItemSelected();
            m_tabs->setCurrentIndex(1);
        }
        fillShortcuts();
        // the new or edited row selected
        for (int i = 0; i < m_keys->topLevelItemCount(); ++i) {
            QTreeWidgetItem* r = m_keys->topLevelItem(i);
            const int h = r->data(0, Qt::UserRole + 3).toInt();
            const bool match = isNew ? h == m_hotkeys.size() - 1
                             : hotkey >= 0 ? h == hotkey
                             : h < 0 && r->data(0, Qt::UserRole).toString() == bar && r->data(0, Qt::UserRole + 1).toString() == path;
            if (match) { m_keys->setCurrentItem(r); break; }
        }
    });
    dlg->setWindowModality(Qt::WindowModal);
    dlg->show();
    return dlg;
}

/// The row's check box: a key without a button on/off ("disabled"), a button's key on/off ("keyDisabled");
/// the table is filled again right after
void ToolbarEditor::setShortcutEnabled(QTreeWidgetItem* row, bool on)
{
    if (!row) return;
    if (const QString bar = row->data(0, Qt::UserRole).toString(); bar.startsWith(u'@')) {
        m_contextPage->setKeyEnabled(bar.mid(1), row->data(0, Qt::UserRole + 1).toString(), on);
        QTimer::singleShot(0, this, [this] { fillShortcuts(); });
        return;
    }
    const int hotkey = row->data(0, Qt::UserRole + 3).toInt();
    if (hotkey >= 0) {   // a key without a button: the whole entry
        if (hotkey >= m_hotkeys.size()) return;
        QJsonObject o = m_hotkeys.at(hotkey).toObject();
        if (ToolbarBuilder::isEnabled(o) == on) return;
        ToolbarBuilder::setEnabled(o, on);
        m_hotkeys[hotkey] = o;
    } else {             // a button or menu entry: only its key
        m_tabs->blockSignals(true);
        const bool found = selectItem(row->data(0, Qt::UserRole).toString(), row->data(0, Qt::UserRole + 1).toString());
        m_tabs->blockSignals(false);
        if (!found || !m_tree->currentItem()) return;
        QTreeWidgetItem* it = m_tree->currentItem();
        QJsonObject o = ItemTree::entryOf(it);
        if (ToolbarBuilder::isKeyEnabled(o) == on) return;
        ToolbarBuilder::setKeyEnabled(o, on);
        it->setData(0, Qt::UserRole, o.toVariantMap());
        refreshItemText(it);
        onItemSelected();
    }
    QTimer::singleShot(0, this, [this] { fillShortcuts(); });   // not inside the click on the row being replaced
}

/// a key without a button goes; a button only loses its key
void ToolbarEditor::removeShortcut(QTreeWidgetItem* row)
{
    if (!row) return;
    if (const QString bar = row->data(0, Qt::UserRole).toString(); bar.startsWith(u'@')) {
        if (m_contextPage->selectEntry(bar.mid(1), row->data(0, Qt::UserRole + 1).toString()))
            if (auto* key = m_contextPage->findChild<QKeySequenceEdit*>("contextShortcut")) key->clear();   // the entry stays
        fillShortcuts();
        return;
    }
    const int hotkey = row->data(0, Qt::UserRole + 3).toInt();
    if (hotkey >= 0) {
        if (hotkey < m_hotkeys.size()) m_hotkeys.removeAt(hotkey);
    } else {
        const QString bar = row->data(0, Qt::UserRole).toString();
        const QString path = row->data(0, Qt::UserRole + 1).toString();
        m_tabs->blockSignals(true);
        if (selectItem(bar, path) && m_tree->currentItem()) {
            QTreeWidgetItem* it = m_tree->currentItem();
            QJsonObject o = ItemTree::entryOf(it);
            o.remove("shortcut");   // the button stays
            it->setData(0, Qt::UserRole, o.toVariantMap());
            refreshItemText(it);
            onItemSelected();
        }
        m_tabs->blockSignals(false);
    }
    fillShortcuts();
}
