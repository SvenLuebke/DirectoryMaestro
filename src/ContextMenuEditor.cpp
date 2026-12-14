#include "ContextMenuEditor.h"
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
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

static bool isMenuItem(const QJsonObject& o) { return o.value("type").toString() == QLatin1String("menu"); }
static bool isSeparator(const QJsonObject& o) { return o.value("type").toString() == QLatin1String("separator"); }
static QJsonObject objOf(const QTreeWidgetItem* it) { return QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap()); }

QList<QStringList> ContextMenuPage::whenPresets()
{
    return {{}, {"file"}, {"folder"}, {"single"}, {"single", "file"}, {"single", "folder"}, {"multiple"}, {"anyFolder"}};
}

static QStringList whenTitles()
{
    return {ContextMenuPage::tr("Always"), ContextMenuPage::tr("Files"), ContextMenuPage::tr("Folders"),
            ContextMenuPage::tr("One item"), ContextMenuPage::tr("One file"), ContextMenuPage::tr("One folder"),
            ContextMenuPage::tr("Several items"), ContextMenuPage::tr("A folder among them")};
}

// The tokens without "clipboard", in a fixed order (so ["folder", "single"] finds its preset)
static QStringList conditions(const QJsonObject& o)
{
    QStringList w;
    for (const QJsonValue& v : o.value("when").toArray())
        if (v.toString() != QLatin1String("clipboard")) w << v.toString();
    std::sort(w.begin(), w.end());
    return w;
}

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
    left->addWidget(m_menuList, 1);
    m_explorer = new QCheckBox(tr("Show the Windows Explorer menu here"));
    m_explorer->setObjectName("contextExplorer");
    m_explorer->setToolTip(tr("Off: this list is the whole menu, also for local files and folders"));
    left->addWidget(m_explorer);
    auto* posRow = new QHBoxLayout;
    m_positionLabel = new QLabel(tr("These entries go"));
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
    mid->addWidget(new QLabel(tr("<b>Entries</b> (drag to reorder; drop onto a submenu to nest; drag commands in from the right)")));
    m_tree = new ItemTree;
    m_tree->setObjectName("contextItemTree");
    m_tree->setHeaderLabels({tr("Icon"), tr("Entry"), tr("Shown for")});
    m_tree->setIconSize(QSize(18, 18));
    mid->addWidget(m_tree, 1);
    auto* buttons = new QHBoxLayout;
    auto* addSep = new QPushButton(tr("+ Separator"));
    addSep->setObjectName("contextAddSeparator");
    auto* addMenu = new QPushButton(tr("+ Submenu"));
    addMenu->setObjectName("contextAddMenu");
    auto* remove = new QPushButton(tr("Remove"));
    remove->setObjectName("contextRemove");
    buttons->addWidget(addSep);
    buttons->addWidget(addMenu);
    buttons->addStretch(1);
    buttons->addWidget(remove);
    mid->addLayout(buttons);

    m_props = new QGroupBox(tr("Entry properties"));
    auto* form = new QFormLayout(m_props);
    m_command = new QLineEdit;
    m_command->setObjectName("contextCommand");
    m_command->setToolTip(tr("A command with its values, e.g. Go {target} NEWTAB or item.run notepad.exe.\n"
                             "{target} is the item the menu is for (the folder for the empty space, the drive's root\n"
                             "for a drive button), {targets} all of them."));
    m_label = new QLineEdit;
    m_label->setObjectName("contextLabel");
    m_label->setPlaceholderText(tr("(the command's name)"));
    m_icon = new QLineEdit;
    m_icon->setObjectName("contextIcon");
    m_icon->setPlaceholderText(tr("(the command's icon)"));
    m_when = new QComboBox;
    m_when->setObjectName("contextWhen");
    for (const QString& t : whenTitles()) m_when->addItem(t);
    m_clipboard = new QCheckBox(tr("Only when files are on the clipboard"));
    m_clipboard->setObjectName("contextClipboard");
    m_patterns = new QLineEdit;
    m_patterns->setObjectName("contextPatterns");
    m_patterns->setPlaceholderText(tr("e.g. *.txt;*.md (empty = every name)"));
    form->addRow(tr("Command"), m_command);
    form->addRow(tr("Label"), m_label);
    m_shortcut = new QKeySequenceEdit;
    m_shortcut->setObjectName("contextShortcut");
    m_shortcut->setToolTip(tr("A key for this entry: it runs the entry for what the menu would be for now\n"
                              "(Tabs: the current tab; Files: the selection; the others: the current folder)"));
    auto* clearKey = new QToolButton;
    clearKey->setText(tr("Clear"));
    auto* keyRow = new QHBoxLayout;
    keyRow->addWidget(m_shortcut, 1);
    keyRow->addWidget(clearKey);
    form->addRow(tr("Shortcut"), keyRow);
    connect(m_shortcut, &QKeySequenceEdit::keySequenceChanged, this, &ContextMenuPage::applyEdit);
    connect(clearKey, &QToolButton::clicked, m_shortcut, &QKeySequenceEdit::clear);
    form->addRow(tr("Icon"), m_icon);
    form->addRow(tr("Shown for"), m_when);
    form->addRow(QString(), m_clipboard);
    form->addRow(tr("Names"), m_patterns);
    mid->addWidget(m_props);
    cols->addLayout(mid, 4);

    // ---- right: the commands
    auto* right = new QVBoxLayout;
    right->addWidget(new QLabel(tr("<b>Commands</b> (drag into the entries, or double-click)")));
    m_search = new QLineEdit;
    m_search->setObjectName("contextCommandSearch");
    m_search->setPlaceholderText(tr("Search"));
    m_search->setClearButtonEnabled(true);
    right->addWidget(m_search);
    m_commands = new CommandList;
    m_commands->setObjectName("contextCommandList");
    m_commands->setIconSize(QSize(18, 18));
    for (const Command* c : CommandRegistry::instance().all()) {
        auto* it = new QTreeWidgetItem(m_commands, {c->text, QString(), c->id});
        it->setData(0, Qt::UserRole, c->id);
        if (!c->iconName.isEmpty()) it->setIcon(1, Icons::get(c->iconName));
    }
    m_commands->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_commands->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_commands->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_commands->header()->setStretchLastSection(false);
    right->addWidget(m_commands, 1);
    auto* addCmd = new QPushButton(tr("Add to menu"));
    addCmd->setObjectName("contextAddCommand");
    right->addWidget(addCmd);
    cols->addLayout(right, 3);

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
    connect(addSep, &QPushButton::clicked, this, [this] { insert(makeItem({{"type", "separator"}})); });
    connect(addMenu, &QPushButton::clicked, this, [this] {
        insert(makeItem({{"type", "menu"}, {"label", tr("New Menu")}}));
        m_label->setFocus();
        m_label->selectAll();
    });
    connect(remove, &QPushButton::clicked, this, [this] { delete m_tree->currentItem(); onSelected(); });
    connect(m_command, &QLineEdit::editingFinished, this, &ContextMenuPage::applyEdit);
    connect(m_label, &QLineEdit::editingFinished, this, &ContextMenuPage::applyEdit);
    connect(m_icon, &QLineEdit::editingFinished, this, &ContextMenuPage::applyEdit);
    connect(m_patterns, &QLineEdit::editingFinished, this, &ContextMenuPage::applyEdit);
    connect(m_when, &QComboBox::activated, this, &ContextMenuPage::applyEdit);
    connect(m_clipboard, &QCheckBox::toggled, this, &ContextMenuPage::applyEdit);
    connect(m_tree, &ItemTree::commandDropped, this, [this](const QString& id, QTreeWidgetItem* parent, int row) {
        QTreeWidgetItem* it = makeItem({{"command", id}});
        if (parent) { parent->insertChild(row, it); parent->setExpanded(true); }
        else m_tree->insertTopLevelItem(row, it);
        m_tree->setCurrentItem(it);
    });
    auto addCurrent = [this](QTreeWidgetItem* c) { if (c) insert(makeItem({{"command", c->data(0, Qt::UserRole).toString()}})); };
    connect(m_commands, &QTreeWidget::itemDoubleClicked, this, addCurrent);
    connect(addCmd, &QPushButton::clicked, this, [this, addCurrent] { addCurrent(m_commands->currentItem()); });
    connect(m_search, &QLineEdit::textChanged, this, &ContextMenuPage::filterCommands);
}

// ------------------------------------------------------------------ data <-> UI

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

QJsonObject ContextMenuPage::menus()
{
    commit();
    return m_menus;
}

void ContextMenuPage::restoreDefaults()
{
    m_cur.clear();   // nothing of the shown menu is kept
    load(ToolbarBuilder::defaultConfig().value("contextMenus").toObject());
}

bool ContextMenuPage::selectMenu(const QString& id)
{
    const int row = int(m_ids.indexOf(id));
    if (row < 0) return false;
    m_menuList->setCurrentRow(row);
    return true;
}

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

void ContextMenuPage::commit()
{
    if (m_cur.isEmpty()) return;
    QJsonObject d = m_menus.value(m_cur).toObject();
    d["items"] = treeToJson(nullptr);
    m_menus[m_cur] = d;
}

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

void ContextMenuPage::populate(QTreeWidgetItem* parent, const QJsonArray& items)
{
    for (const QJsonValue& v : items) {
        QTreeWidgetItem* it = makeItem(v.toObject());
        if (parent) parent->addChild(it); else m_tree->addTopLevelItem(it);
        if (isMenuItem(v.toObject())) populate(it, v.toObject().value("items").toArray());
    }
}

QJsonArray ContextMenuPage::treeToJson(QTreeWidgetItem* parent) const
{
    QJsonArray out;
    const int n = parent ? parent->childCount() : m_tree->topLevelItemCount();
    for (int i = 0; i < n; ++i) {
        QTreeWidgetItem* it = parent ? parent->child(i) : m_tree->topLevelItem(i);
        QJsonObject o = objOf(it);
        if (isMenuItem(o)) o["items"] = treeToJson(it);
        out << o;
    }
    return out;
}

QTreeWidgetItem* ContextMenuPage::makeItem(const QJsonObject& o)
{
    QJsonObject own = o;
    own.remove("items");
    auto* it = new QTreeWidgetItem;
    it->setData(0, Qt::UserRole, own.toVariantMap());
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (isMenuItem(o)) f |= Qt::ItemIsDropEnabled;
    it->setFlags(f);
    refreshText(it);
    ItemTree::showEnabled(it);
    return it;
}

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
    if (isMenuItem(o)) text += QStringLiteral("  ▸");
    const QString key = QKeySequence(o.value("shortcut").toString()).toString(QKeySequence::NativeText);
    if (!key.isEmpty())
        text += QStringLiteral("    ") + (ToolbarBuilder::isKeyEnabled(o) ? key : ToolbarEditor::tr("%1 (off)").arg(key));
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

void ContextMenuPage::insert(QTreeWidgetItem* it)
{
    QTreeWidgetItem* cur = m_tree->currentItem();
    if (cur && isMenuItem(objOf(cur))) { cur->addChild(it); cur->setExpanded(true); }
    else if (cur && cur->parent()) cur->parent()->insertChild(cur->parent()->indexOfChild(cur) + 1, it);
    else if (cur) m_tree->insertTopLevelItem(m_tree->indexOfTopLevelItem(cur) + 1, it);
    else m_tree->addTopLevelItem(it);
    m_tree->setCurrentItem(it);
}

void ContextMenuPage::onSelected()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    const QJsonObject o = it ? objOf(it) : QJsonObject();
    const bool entry = it && !isSeparator(o);
    m_props->setEnabled(entry);
    m_loading = true;
    const QSignalBlocker b1(m_command), b2(m_label), b3(m_icon), b4(m_when), b5(m_clipboard), b6(m_patterns), b7(m_shortcut);
    m_shortcut->setKeySequence(QKeySequence(o.value("shortcut").toString()));
    m_shortcut->setEnabled(entry && !isMenuItem(o));
    m_command->setText(entry && !isMenuItem(o) ? ToolbarEditor::commandText(o) : QString());
    m_command->setEnabled(entry && !isMenuItem(o));
    m_label->setText(o.value("label").toString());
    m_icon->setText(o.value("icon").toString());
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

void ContextMenuPage::applyEdit()
{
    if (m_loading) return;
    QTreeWidgetItem* it = m_tree->currentItem();
    if (!it) return;
    QJsonObject o = objOf(it);
    if (isSeparator(o)) return;
    if (!isMenuItem(o)) {
        const QString typed = m_command->text().trimmed();
        if (typed != ToolbarEditor::commandText(o)) {
            o.remove("command");
            o.remove("args");
            o.remove("id");   // a different command: the old object name no longer fits
            if (!typed.isEmpty()) ToolbarEditor::storeCommand(o, typed);
        }
    }
    auto setOrRemove = [&o](const char* key, const QString& v) {
        if (v.trimmed().isEmpty()) o.remove(QLatin1String(key)); else o[QLatin1String(key)] = v.trimmed();
    };
    setOrRemove("label", m_label->text());
    setOrRemove("icon", m_icon->text());
    setOrRemove("patterns", m_patterns->text());
    if (!isMenuItem(o))   // only the first chord, as for toolbar items
        setOrRemove("shortcut", m_shortcut->keySequence().toString(QKeySequence::PortableText).section(u',', 0, 0));
    QStringList when = m_when->currentIndex() < whenTitles().size() ? whenPresets().value(m_when->currentIndex()) : conditions(o);
    if (m_clipboard->isChecked()) when << QStringLiteral("clipboard");
    if (when.isEmpty()) o.remove("when"); else o["when"] = QJsonArray::fromStringList(when);
    it->setData(0, Qt::UserRole, o.toVariantMap());
    refreshText(it);
}

void ContextMenuPage::filterCommands()
{
    const QString text = m_search->text().trimmed();
    for (int i = 0; i < m_commands->topLevelItemCount(); ++i) {
        QTreeWidgetItem* it = m_commands->topLevelItem(i);
        it->setHidden(!text.isEmpty() && !it->text(0).contains(text, Qt::CaseInsensitive)
                      && !it->text(2).contains(text, Qt::CaseInsensitive));
    }
}
