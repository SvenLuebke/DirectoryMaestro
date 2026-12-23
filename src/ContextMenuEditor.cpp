// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ContextMenuEditor.h"
#include "CommandForm.h"
#include "CommandRegistry.h"
#include "ContextMenu.h"
#include "Icons.h"
#include "ToolbarBuilder.h"
#include "ToolbarEditor.h"   // ItemTree, CommandList, commandText / storeCommand

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>
#include <functional>

/// Whether a context menu entry is a separator.
static bool isSeparator(const QJsonObject& o) { return o.value("type").toString() == QLatin1String("separator"); }
/// The entry a tree item stands for (without its submenu's entries).
static QJsonObject objOf(const QTreeWidgetItem* it) { return QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap()); }

/// "when" presets of the editor: index -> tokens ("clipboard" is a checkbox of its own)
QList<QStringList> ContextMenuPage::whenPresets()
{
    return {{}, {"file"}, {"folder"}, {"single"}, {"single", "file"}, {"single", "folder"}, {"multiple"}, {"anyFolder"}, {"results"}};
}

/// The names of the "when" presets in the editor, in the order of whenPresets().
static QStringList whenTitles()
{
    return {ContextMenuPage::tr("Always"), ContextMenuPage::tr("Files"), ContextMenuPage::tr("Folders"),
            ContextMenuPage::tr("One item"), ContextMenuPage::tr("One file"), ContextMenuPage::tr("One folder"),
            ContextMenuPage::tr("Several items"), ContextMenuPage::tr("A folder among them"),
            ContextMenuPage::tr("In find results")};
}

/// The tokens without "clipboard", in a fixed order (so ["folder", "single"] finds its preset)
static QStringList conditions(const QJsonObject& o)
{
    QStringList w;
    for (const QJsonValue& v : o.value("when").toArray())
        if (v.toString() != QLatin1String("clipboard")) w << v.toString();
    std::sort(w.begin(), w.end());
    return w;
}

/// The index of the "when" preset an entry uses (clipboard left aside); -1: written by hand (shown as it is).
static int presetOf(const QJsonObject& o)
{
    const QStringList w = conditions(o);
    const QList<QStringList> presets = ContextMenuPage::whenPresets();
    for (int i = 0; i < presets.size(); ++i) {
        QStringList p = presets[i];
        std::sort(p.begin(), p.end());
        if (p == w) return i;
    }
    return -1;   // written by hand: shown as it is
}

/// Builds the Context Menus tab: the menu list, the entries of the selected menu, its options (Explorer menu,
/// position of Windows additions), the entry's "Action properties" with its "when" condition and patterns,
/// and the command list.
ContextMenuPage::ContextMenuPage(QWidget* parent)
    : QWidget(parent)
{
    auto* cols = new QHBoxLayout(this);

    // ---- left: the menus
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("<b>Menus</b>")));
    m_menuList = new QListWidget;
    m_menuList->setObjectName("contextMenuList");
    for (const QString& id : ContextMenu::menuIds()) {
#ifndef Q_OS_WIN
        if (ContextMenu::isWindowsAddition(id)) continue;   // there is no Explorer menu to add to
#endif
        m_ids << id;
        m_menuList->addItem(ContextMenu::menuTitle(id));
    }
    m_menuList->setToolTip(tr("Right-click: Restore Default"));
    m_menuList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_menuList, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QListWidgetItem* item = m_menuList->itemAt(at);
        if (!item) return;
        const QString id = m_ids.value(m_menuList->row(item));
        m_menuList->setCurrentItem(item);
        ContextMenu::exec(ToolbarEditor::restoreMenu(this, "contextMenuListMenu", ContextMenu::menuTitle(id),
                                                     "contextRestoreDefault",
                                                     tr("Its actions as shipped (nothing is saved until OK or Apply)"),
                                                     [this, id] { restoreMenu(id); }));   // at the pointer
    });
    left->addWidget(m_menuList, 1);
    m_explorer = new QCheckBox(tr("Show the Windows Explorer menu here"));
    m_explorer->setObjectName("contextExplorer");
    m_explorer->setToolTip(tr("Off: this list is the whole menu, also for local files and folders"));
    left->addWidget(m_explorer);
    auto* posRow = new QHBoxLayout;
    m_positionLabel = new QLabel(tr("These actions go"));
    posRow->addWidget(m_positionLabel);
    m_position = new QComboBox;
    m_position->setObjectName("contextPosition");
    m_position->addItem(tr("above Explorer's"), QStringLiteral("top"));
    m_position->addItem(tr("below Explorer's"), QStringLiteral("bottom"));
    posRow->addWidget(m_position, 1);
    left->addLayout(posRow);
    m_menuInfo = new QLabel;
    m_menuInfo->setObjectName("contextMenuInfo");
    m_menuInfo->setWordWrap(true);
    left->addWidget(m_menuInfo);
    cols->addLayout(left, 2);

    // ---- middle: the entries
    auto* mid = new QVBoxLayout;
    mid->addWidget(new QLabel(tr("<b>Actions</b> (drag to reorder; drop onto a submenu to nest; drag commands in from the right)")));
    m_tree = new ItemTree;
    m_tree->setObjectName("contextItemTree");
    m_tree->setHeaderLabels({tr("Icon"), tr("Action"), tr("Shown for")});
    m_tree->setIconSize(QSize(18, 18));
    mid->addWidget(m_tree, 1);
    auto* buttons = new QHBoxLayout;
    auto* addSep = new QPushButton(tr("+ Separator"));
    addSep->setObjectName("contextAddSeparator");
    auto* addMenu = new QPushButton(tr("+ Submenu"));
    addMenu->setObjectName("contextAddMenu");
    auto* remove = new QPushButton(tr("Remove"));
    remove->setObjectName("contextRemove");
    m_remove = remove;
    buttons->addWidget(addSep);
    buttons->addWidget(addMenu);
    buttons->addStretch(1);
    buttons->addWidget(remove);
    mid->addLayout(buttons);

    m_props = new QGroupBox(tr("Action properties"));
    m_form = new CommandForm(QStringLiteral("context"));   // the same fields as the Command Editor
    (new QVBoxLayout(m_props))->addWidget(m_form);
    m_form->setCommandToolTip(tr("A command with its values, e.g. Go {target} NEWTAB or item.run notepad.exe.\n"
                                 "{target} is the item the menu is for (the folder for the empty space, the drive's root\n"
                                 "for a drive button), {targets} all of them, {targetDir} the folder {target} is in.\nSeveral lines run one after the other; "
                                 "the action takes its name and icon from the first."));
    m_form->setEmptyCommandMessage(tr("An action needs a command: the previous one is kept"));
    m_form->setShortcutToolTip(tr("A key for this action: it runs it for what the menu would be for now\n"
                                  "(Tabs: the current tab; Files: the selection; the others: the current folder)"));
    m_form->setRowVisible(CommandForm::TipRow, false);   // menu entries show no tooltip
    m_when = new QComboBox;
    m_when->setObjectName("contextWhen");
    for (const QString& t : whenTitles()) m_when->addItem(t);
    m_clipboard = new QCheckBox(tr("Only when files are on the clipboard"));
    m_clipboard->setObjectName("contextClipboard");
    m_patterns = new QLineEdit;
    m_patterns->setObjectName("contextPatterns");
    m_patterns->setPlaceholderText(tr("e.g. *.txt;*.md (empty = every name)"));
    m_form->addRow(tr("Shown for"), m_when);
    m_form->addRow(QString(), m_clipboard);
    m_form->addRow(tr("Names"), m_patterns);
    mid->addWidget(m_props);
    cols->addLayout(mid, 4);

    // ---- right: the commands
    m_commands = new CommandPicker(tr("Add to menu"), QStringLiteral("context"));
    cols->addWidget(m_commands, 3);

    // ---- wiring
    connect(m_menuList, &QListWidget::currentRowChanged, this, &ContextMenuPage::showMenu);
    connect(m_explorer, &QCheckBox::toggled, this, [this](bool on) {
        if (m_loading || m_cur.isEmpty()) return;
        QJsonObject d = m_menus.value(m_cur).toObject();
        if (on) d.remove("explorer"); else d["explorer"] = false;
        m_menus[m_cur] = d;
    });
    connect(m_position, &QComboBox::activated, this, [this] {
        if (m_loading || m_cur.isEmpty()) return;
        QJsonObject d = m_menus.value(m_cur).toObject();
        d["position"] = m_position->currentData().toString();
        m_menus[m_cur] = d;
    });
    connect(m_tree, &QTreeWidget::currentItemChanged, this, &ContextMenuPage::onSelected);
    connect(addSep, &QPushButton::clicked, this, [this] { m_tree->insertAfterCurrent(makeItem({{"type", "separator"}})); });
    connect(addMenu, &QPushButton::clicked, this, [this] {
        m_tree->insertAfterCurrent(makeItem({{"type", "menu"}, {"label", tr("New Menu")}}));
        m_form->focusLabel();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (!ItemTree::mayRemove(m_tree->currentItem())) return;   // locked
        delete m_tree->currentItem();
        onSelected();
    });
    connect(m_form, &CommandForm::edited, this, &ContextMenuPage::applyEdit);
    connect(m_patterns, &QLineEdit::editingFinished, this, &ContextMenuPage::applyEdit);
    connect(m_when, &QComboBox::activated, this, &ContextMenuPage::applyEdit);
    connect(m_clipboard, &QCheckBox::toggled, this, &ContextMenuPage::applyEdit);
    connect(m_tree, &ItemTree::itemsInserted, this, [this](QTreeWidgetItem* parent, int first, int last) {
        std::function<void(QTreeWidgetItem*)> refresh = [&](QTreeWidgetItem* it) {   // a clone lost its keys
            refreshText(it);
            ItemTree::showEnabled(it);   // after the text: the lock and the switched-off look
            for (int i = 0; i < it->childCount(); ++i) refresh(it->child(i));
        };
        for (int i = first; i <= last; ++i)
            if (QTreeWidgetItem* it = parent ? parent->child(i) : m_tree->topLevelItem(i)) refresh(it);
    });
    connect(m_tree, &ItemTree::commandDropped, this, [this](const QString& id, QTreeWidgetItem* parent, int row) {
        m_tree->insertAt(makeItem({{"command", id}}), parent, row);
    });
    connect(m_commands, &CommandPicker::chosen, this, [this](const QString& id) {
        m_tree->insertAfterCurrent(makeItem({{"command", id}}));
    });
}

// ------------------------------------------------------------------ data <-> UI

/// the config's "contextMenus"; missing menus get the built-in ones
void ContextMenuPage::load(const QJsonObject& menus)
{
    const QJsonObject defaults = ToolbarBuilder::defaultConfig().value("contextMenus").toObject();
    m_menus = menus;
    for (const QString& id : ContextMenu::menuIds())
        if (!m_menus.contains(id)) m_menus[id] = defaults.value(id);
    m_cur.clear();
    const int row = qMax(0, m_menuList->currentRow());
    m_menuList->setCurrentRow(-1);
    m_menuList->setCurrentRow(row);
}

/// The menus as shown now (the shown menu's edits taken back first): what save writes as "contextMenus".
QJsonObject ContextMenuPage::menus()
{
    commit();
    return m_menus;
}

/// Shows the built-in menus (not saved yet).
void ContextMenuPage::restoreDefaults()
{
    m_cur.clear();   // nothing of the shown menu is kept
    load(ToolbarBuilder::defaultConfig().value("contextMenus").toObject());
}

/// Shows the built-in version of menu id; the other menus keep their changes (not saved yet).
void ContextMenuPage::restoreMenu(const QString& id)
{
    QJsonObject all = menus();   // the shown one taken back first, so the others keep their changes
    all[id] = ToolbarBuilder::defaultConfig().value("contextMenus").toObject().value(id);
    m_cur.clear();
    load(all);
}

/// Shows menu id ("folder", "file", "tab", ...); false if there is no such menu.
bool ContextMenuPage::selectMenu(const QString& id)
{
    const int row = int(m_ids.indexOf(id));
    if (row < 0) return false;
    m_menuList->setCurrentRow(row);
    return true;
}

/// Shows menu id with the entry at path selected (indexes, "2/0" = the first entry of the 3rd); false when
/// there is no such entry. Example: page->selectEntry("tab", "0")
bool ContextMenuPage::selectEntry(const QString& id, const QString& path)
{
    if (!selectMenu(id)) return false;
    QTreeWidgetItem* it = nullptr;
    for (const QString& n : path.split(u'/')) {
        const int i = n.toInt();
        if (it ? i >= it->childCount() : i >= m_tree->topLevelItemCount()) return false;
        it = it ? it->child(i) : m_tree->topLevelItem(i);
    }
    if (!it) return false;
    m_tree->setCurrentItem(it);
    return true;
}

/// Switches the key of the entry at path in menu id on or off (its "keyDisabled"; the Shortcuts tab's box).
void ContextMenuPage::setKeyEnabled(const QString& id, const QString& path, bool on)
{
    if (!selectEntry(id, path)) return;
    QTreeWidgetItem* it = m_tree->currentItem();
    QJsonObject o = objOf(it);
    ToolbarBuilder::setKeyEnabled(o, on);
    it->setData(0, Qt::UserRole, o.toVariantMap());
    refreshText(it);
    commit();
}

/// Takes the tree back into the shown menu's entries (before another menu is shown or saved).
void ContextMenuPage::commit()
{
    if (m_cur.isEmpty()) return;
    QJsonObject d = m_menus.value(m_cur).toObject();
    d["items"] = treeToJson(nullptr);
    m_menus[m_cur] = d;
}

/// Shows menu row of the list: its entries and the options that apply to it (Explorer menu on Windows, the
/// position of a Windows addition), with a line on where it appears.
void ContextMenuPage::showMenu(int row)
{
    commit();
    m_loading = true;
    m_cur = row >= 0 && row < m_ids.size() ? m_ids[row] : QString();
    m_tree->clear();
    const QJsonObject d = m_menus.value(m_cur).toObject();
    populate(nullptr, d.value("items").toArray());
    m_tree->expandAll();
    const bool addition = ContextMenu::isWindowsAddition(m_cur);
#ifdef Q_OS_WIN
    const bool explorerMenu = !addition && m_cur != QLatin1String("tab") && !m_cur.isEmpty();
#else
    const bool explorerMenu = false;
#endif
    m_explorer->setVisible(explorerMenu);
    m_explorer->setChecked(d.value("explorer").toBool(true));
    m_position->setVisible(addition);
    m_positionLabel->setVisible(addition);
    m_position->setCurrentIndex(d.value("position").toString() == QLatin1String("bottom") ? 1 : 0);
    if (addition)
        m_menuInfo->setText(tr("Added to the Windows Explorer menu (right-click with the Explorer menu on). Empty: "
                               "Explorer's menu as it is."));
    else if (m_cur == QLatin1String("tab"))
        m_menuInfo->setText(tr("Right-click on a tab (Preferences > Mouse > Tab)."));
    else if (m_cur == QLatin1String("folderTree"))
        m_menuInfo->setText(explorerMenu ? tr("Right-click on a folder in the Folder Tree (Window > Folder Tree), with the Explorer menu "
                                              "off. {target} is that folder; a command without it works on the list's selection.")
                                         : tr("Right-click on a folder in the Folder Tree (Window > Folder Tree). {target} is that "
                                              "folder; a command without it works on the list's selection."));
    else
        m_menuInfo->setText(explorerMenu ? tr("Directory Maestro's own menu: used for SFTP folders, with the Explorer menu off, and "
                                              "for the command with {\"native\": false}.")
                                         : tr("Directory Maestro's own menu."));
    m_loading = false;
    onSelected();
}

/// Adds the entries items (with their submenus' entries) under parent (nullptr: top level).
void ContextMenuPage::populate(QTreeWidgetItem* parent, const QJsonArray& items)
{
    for (const QJsonValue& v : items) {
        QTreeWidgetItem* it = makeItem(v.toObject());
        if (parent) parent->addChild(it); else m_tree->addTopLevelItem(it);
        if (ToolbarBuilder::isMenu(v.toObject())) populate(it, v.toObject().value("items").toArray());
    }
}

/// The entries under parent (nullptr: the whole menu) as stored, submenus with their "items".
QJsonArray ContextMenuPage::treeToJson(QTreeWidgetItem* parent) const
{
    QJsonArray out;
    const int n = parent ? parent->childCount() : m_tree->topLevelItemCount();
    for (int i = 0; i < n; ++i) {
        QTreeWidgetItem* it = parent ? parent->child(i) : m_tree->topLevelItem(i);
        QJsonObject o = objOf(it);
        if (ToolbarBuilder::isMenu(o)) o["items"] = treeToJson(it);
        out << o;
    }
    return out;
}

/// A tree item for an entry (without its submenu's entries: populate adds them); only submenus accept drops.
QTreeWidgetItem* ContextMenuPage::makeItem(const QJsonObject& o)
{
    QJsonObject own = o;
    own.remove("items");
    auto* it = new QTreeWidgetItem;
    it->setData(0, Qt::UserRole, own.toVariantMap());
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (ToolbarBuilder::isMenu(o)) f |= Qt::ItemIsDropEnabled;
    it->setFlags(f);
    refreshText(it);
    ItemTree::showEnabled(it);
    return it;
}

/// Shows an entry's icon, name (with its key; "▸" for submenus) and its condition ("when", clipboard,
/// patterns) from its entry.
void ContextMenuPage::refreshText(QTreeWidgetItem* it)
{
    const QJsonObject o = objOf(it);
    if (isSeparator(o)) {
        it->setText(1, QStringLiteral("————  ") + tr("separator"));
        it->setIcon(0, QIcon());
        it->setText(2, QString());
        return;
    }
    const QString cmd = ToolbarEditor::commandText(o);
    const Command* c = CommandRegistry::instance().find(o.value("command").toString());
    QString text = o.value("label").toString();
    if (text.isEmpty()) text = c ? c->text : cmd.section(u'\n', 0, 0);
    if (ToolbarBuilder::isMenu(o)) text += QStringLiteral("  ▸");
    if (const QString key = ToolbarBuilder::keyText(o); !key.isEmpty()) text += QStringLiteral("    ") + key;
    it->setText(1, text);
    it->setToolTip(1, cmd);
    QIcon icon = Icons::get(o.value("icon").toString());
    if (icon.isNull() && c) icon = Icons::get(c->iconName);
    it->setIcon(0, icon);
    QStringList when;
    const int preset = presetOf(o);
    if (preset > 0) when << whenTitles().value(preset);
    else if (preset < 0) when << conditions(o).join(u'+');
    if (o.value("when").toArray().contains(QJsonValue("clipboard"))) when << tr("clipboard");
    if (!o.value("patterns").toString().isEmpty()) when << o.value("patterns").toString();
    it->setText(2, when.join(QStringLiteral(", ")));
}

/// Fills "Action properties" and the condition fields from the selected entry, the lock, and whether it may
/// be removed; a condition written by hand gets an entry of its own in the "when" list.
void ContextMenuPage::onSelected()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    const QJsonObject o = it ? objOf(it) : QJsonObject();
    const bool entry = it && !isSeparator(o);
    m_props->setEnabled(entry);
    m_loading = true;
    const QSignalBlocker b4(m_when), b5(m_clipboard), b6(m_patterns);
    const bool command = entry && !ToolbarBuilder::isMenu(o);
    m_form->setCommandEditable(command, command || !entry ? QString() : tr("(menu)"));
    m_form->load(o);
    m_form->setRowVisible(CommandForm::ShortcutRow, command);
    m_remove->setEnabled(it && ItemTree::mayRemove(it));
    m_remove->setToolTip(it && !m_remove->isEnabled() ? ToolbarBuilder::lockedMessage() : QString());
    const int preset = presetOf(o);
    if (m_when->count() > whenTitles().size()) m_when->removeItem(whenTitles().size());   // the "written by hand" entry
    if (preset < 0) {
        m_when->addItem(conditions(o).join(u'+'));
        m_when->setCurrentIndex(m_when->count() - 1);
    } else {
        m_when->setCurrentIndex(preset);
    }
    m_clipboard->setChecked(o.value("when").toArray().contains(QJsonValue("clipboard")));
    m_patterns->setText(o.value("patterns").toString());
    m_loading = false;
}

/// Takes "Action properties" and the condition fields into the selected entry (command, label, icon,
/// shortcut, when, clipboard, patterns, lock); separators have nothing to take.
void ContextMenuPage::applyEdit()
{
    if (m_loading) return;
    QTreeWidgetItem* it = m_tree->currentItem();
    if (!it) return;
    QJsonObject o = objOf(it);
    if (isSeparator(o)) return;
    m_form->store(o);   // command, label, icon, shortcut, lock
    if (const QString p = m_patterns->text().trimmed(); p.isEmpty()) o.remove("patterns"); else o["patterns"] = p;
    QStringList when = m_when->currentIndex() < whenTitles().size() ? whenPresets().value(m_when->currentIndex()) : conditions(o);
    if (m_clipboard->isChecked()) when << QStringLiteral("clipboard");
    if (when.isEmpty()) o.remove("when"); else o["when"] = QJsonArray::fromStringList(when);
    it->setData(0, Qt::UserRole, o.toVariantMap());
    refreshText(it);
    ItemTree::showEnabled(it);   // the lock behind the name
}

