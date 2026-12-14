#include "ToolbarEditor.h"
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

// The alternating rows as a faint grey: the style's own colour is too strong in some (Windows) styles.
// 5 % of the text colour into the background: #f3f3f3 on white, a touch lighter on dark themes.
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

QStringList CommandList::mimeTypes() const { return {mimeFormat()}; }

QMimeData* CommandList::mimeData(const QList<QTreeWidgetItem*>& items) const
{
    if (items.isEmpty()) return nullptr;
    auto* m = new QMimeData;
    m->setData(mimeFormat(), items.first()->data(0, Qt::UserRole).toString().toUtf8());
    return m;
}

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

void ItemTree::showEnabled(QTreeWidgetItem* it)
{
    const QJsonObject o = QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap());
    const bool on = ToolbarBuilder::isEnabled(o);
    QSignalBlocker block(it->treeWidget());
    if (DisplayConfig::expert()) {   // the check box only in expert mode
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        it->setToolTip(0, on ? tr("On: uncheck to leave this entry out (it stays here)")
                             : tr("Off: left out of the menu or toolbar; check to use it again"));
    } else {
        it->setFlags(it->flags() & ~Qt::ItemIsUserCheckable);
        it->setData(0, Qt::CheckStateRole, QVariant());   // no check box drawn
        it->setToolTip(0, on ? QString() : tr("Off: left out of the menu or toolbar (Expert mode in Preferences > "
                                              "Appearance shows the switches)"));
    }
    const QColor off = it->treeWidget() ? it->treeWidget()->palette().color(QPalette::Disabled, QPalette::Text) : QColor(Qt::gray);
    for (int c = 0; c < it->columnCount(); ++c) {
        QFont f = it->font(c);
        f.setStrikeOut(!on);
        it->setFont(c, f);
        it->setForeground(c, on ? QBrush() : QBrush(off));
    }
}

// Advertising our format makes the view show its normal drop indicator (above / below / onto a menu).
QStringList ItemTree::mimeTypes() const { return QTreeWidget::mimeTypes() << CommandList::mimeFormat(); }

void ItemTree::dropEvent(QDropEvent* e)
{
    if (e->mimeData()->hasFormat(CommandList::mimeFormat())) {
        const QString id = QString::fromUtf8(e->mimeData()->data(CommandList::mimeFormat()));
        QTreeWidgetItem* item = itemAt(e->position().toPoint());
        QTreeWidgetItem* parent = nullptr;
        int row = topLevelItemCount();
        auto rowOf = [this](QTreeWidgetItem* it) {
            return it->parent() ? it->parent()->indexOfChild(it) : indexOfTopLevelItem(it);
        };
        if (item) {
            DropIndicatorPosition pos = dropIndicatorPosition();
            if (pos == OnItem && !(item->flags() & Qt::ItemIsDropEnabled)) pos = BelowItem;   // only menus take children
            switch (pos) {
            case OnItem:     parent = item; row = item->childCount(); break;
            case AboveItem:  parent = item->parent(); row = rowOf(item); break;
            default:         parent = item->parent(); row = rowOf(item) + 1; break;
            }
        }
        emit commandDropped(id, parent, row);
        e->setDropAction(Qt::CopyAction);
        e->accept();
        stopAutoScroll();
        setState(NoState);
        viewport()->update();
        return;
    }
    // Reordering our own items: a Ctrl-drag must not duplicate them.
    if (e->source() == this && e->dropAction() == Qt::CopyAction) e->setDropAction(Qt::MoveAction);
    QTreeWidget::dropEvent(e);
}

static bool isMenu(const QJsonObject& o) { return o.value("type").toString() == "menu"; }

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
    m_barList = new QListWidget;
    m_barList->setObjectName("barList");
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
    m_barArea->addItems({"top", "left", "right", "bottom"});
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
    mid->addWidget(new QLabel(tr("<b>Items</b> (drag to reorder; drop onto a menu to nest; drag commands in from the right)")));
    m_tree = new ItemTree;
    m_tree->setObjectName("itemTree");
    m_tree->setIconSize(QSize(20, 20));
    softAlternateRows(m_tree);
    mid->addWidget(m_tree, 1);

    auto* itemButtons = new QHBoxLayout;
    auto addSimple = [&](const QString& text, const QJsonObject& proto) {
        auto* b = new QPushButton(text);
        itemButtons->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, proto] { insertItem(makeItem(proto)); });
    };
    addSimple(tr("+ Separator"), {{"type", "separator"}});
    addSimple(tr("+ Menu"), {{"type", "menu"}, {"label", tr("New Menu")}});
    addSimple(tr("+ Spacer"), {{"type", "spacer"}});
    addSimple(tr("+ Drives"), {{"type", "drives"}});
    addSimple(tr("+ Network Drives"), {{"type", "networkDrives"}});
    addSimple(tr("+ SFTP Bookmarks"), {{"type", "serverBookmarks"}});
    auto* removeBtn = new QPushButton(tr("Remove"));
    itemButtons->addWidget(removeBtn);
    mid->addLayout(itemButtons);

    m_itemBox = new QGroupBox(tr("Item properties"));
    m_itemForm = new QFormLayout(m_itemBox);
    m_itemCmd = new QPlainTextEdit;
    m_itemCmd->setObjectName("commandEdit");
    m_itemCmd->setTabChangesFocus(true);
    m_itemCmd->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_itemCmd->setFixedHeight(m_itemCmd->fontMetrics().lineSpacing() * 4 + 12);
    m_itemCmd->setPlaceholderText(tr("A command, or one per line (run top to bottom; comments: // or /* */)"));
    m_itemCmd->setToolTip(tr("A command, with its value after it: nav.goto D:\\Projects, item.run notepad.exe {path},\n"
                             "view.sortBy size order=descending, or a one-line command (Copy D:\\Backup MOVE).\n"
                             "Several lines run one after the other; the button takes its name and icon from the first.\n"
                             "// comments to the end of the line, /* ... */ also over several lines\n"
                             "(at the start of a line or after a blank, not inside quotes).\n"
                             "A program with its arguments also works: echo.exe {F!}  (on the PATH, or its full path).\n"
                             "Codes for the selection: {f} the first file, {F} all files, {d} {D} folders, {o} {O} both;\n"
                             "{f!} needs one (else nothing runs), {f?} may be missing.")
                          + u'\n' + CommandCompleter::hint());
    CommandCompleter::attach(m_itemCmd);
    m_itemCmdStatus = new QLabel;
    m_itemCmdStatus->setObjectName("commandStatus");
    m_itemCmdStatus->setWordWrap(true);
    m_itemCmdStatus->setStyleSheet(QStringLiteral("color:#c0392b;"));
    m_itemCmdStatus->hide();
    m_itemCmdHint = new QLabel;   // what may follow the command's name (an example line)
    m_itemCmdHint->setObjectName("commandHint");
    m_itemCmdHint->setWordWrap(true);
    m_itemCmdHint->setEnabled(false);   // drawn gray
    m_itemCmdHint->hide();
    m_label = new QLineEdit;
    m_label->setObjectName("labelEdit");
    m_label->setPlaceholderText(tr("(default)"));
    m_icon = new QLineEdit;
    m_icon->setObjectName("iconEdit");
    // an icon of its own: a picture file (always used) or a theme icon name
    m_iconRow = new QWidget;
    auto* iconLayout = new QHBoxLayout(m_iconRow);
    iconLayout->setContentsMargins(0, 0, 0, 0);
    m_iconPreview = new QLabel;
    m_iconPreview->setObjectName("iconPreview");
    m_iconPreview->setFixedSize(26, 26);
    m_iconPreview->setAlignment(Qt::AlignCenter);
    auto* browseIcon = new QToolButton;
    browseIcon->setObjectName("iconBrowse");
    browseIcon->setText(tr("Browse..."));
    browseIcon->setToolTip(tr("Use a picture file (PNG, ICO, SVG, ...) as this button's icon"));
    auto* clearIcon = new QToolButton;
    clearIcon->setObjectName("iconClear");
    clearIcon->setText(tr("Default"));
    clearIcon->setToolTip(tr("Back to the command's own icon"));
    iconLayout->addWidget(m_iconPreview);
    iconLayout->addWidget(m_icon, 1);
    iconLayout->addWidget(browseIcon);
    iconLayout->addWidget(clearIcon);
    m_iconStatus = new QLabel;
    m_iconStatus->setObjectName("iconStatus");
    m_iconStatus->setWordWrap(true);
    connect(browseIcon, &QToolButton::clicked, this, [this] {
        QString start = Icons::resolveFile(m_icon->text().trimmed());
        if (start.isEmpty()) { QDir().mkpath(Icons::userFolder()); start = Icons::userFolder(); }
        const QString f = QFileDialog::getOpenFileName(this, tr("Icon File"), start,
                                                       tr("Pictures (%1)").arg(Icons::fileFilters().join(' '))
                                                           + QStringLiteral(";;") + tr("All files (*)"));
        if (f.isEmpty()) return;
        m_icon->setText(QDir::toNativeSeparators(Icons::storedName(f)));
        applyItemEdit();
    });
    connect(clearIcon, &QToolButton::clicked, this, [this] { m_icon->clear(); applyItemEdit(); });
    connect(m_icon, &QLineEdit::textChanged, this, &ToolbarEditor::showIconState);
    m_shortcut = new QKeySequenceEdit;
    m_shortcut->setObjectName("shortcutEdit");
    auto* clearShortcut = new QToolButton;
    clearShortcut->setText(tr("Clear"));
    m_shortcutRow = new QWidget;   // a widget, so the whole row can be hidden with setRowVisible
    auto* shortcutLayout = new QHBoxLayout(m_shortcutRow);
    shortcutLayout->setContentsMargins(0, 0, 0, 0);
    shortcutLayout->addWidget(m_shortcut, 1);
    shortcutLayout->addWidget(clearShortcut);

    auto* cmdRow = new QHBoxLayout;
    cmdRow->setContentsMargins(0, 0, 0, 0);
    cmdRow->addWidget(m_itemCmd, 1);
    cmdRow->addWidget(codesButton(m_itemCmd), 0, Qt::AlignTop);
    m_itemForm->addRow(tr("Command"), cmdRow);
    m_itemForm->addRow(QString(), m_itemCmdStatus);
    m_itemForm->addRow(QString(), m_itemCmdHint);
    m_itemForm->addRow(tr("Label"), m_label);
    m_itemForm->addRow(tr("Icon"), m_iconRow);
    m_itemForm->addRow(QString(), m_iconStatus);
    m_itemForm->addRow(tr("Shortcut"), m_shortcutRow);

    m_showLabel = new QCheckBox(tr("Show the label next to the icon"));
    m_showLabel->setObjectName("showLabel");
    m_showLabel->setToolTip(tr("On or off for this button only; unchanged buttons follow the toolbar's button style"));
    m_itemForm->addRow(tr("Label"), m_showLabel);
    m_entryStyle = new QComboBox;
    m_entryStyle->setObjectName("entryStyle");
    m_entryStyle->addItem(tr("Icon and text"), QString());
    m_entryStyle->addItem(tr("Text only"), QStringLiteral("text"));
    m_entryStyle->addItem(tr("Icon only (text as tooltip)"), QStringLiteral("icon"));
    m_itemForm->addRow(tr("Entries show"), m_entryStyle);
    m_menuArrow = new QCheckBox(tr("Show a small down arrow (\u25be) after the label"));
    m_menuArrow->setObjectName("menuArrow");
    m_menuArrow->setToolTip(tr("Tells menu buttons from plain buttons; off by default in the menu bar"));
    m_itemForm->addRow(tr("Arrow"), m_menuArrow);
    mid->addWidget(m_itemBox);
    cols->addLayout(mid, 4);

    // ---- right: available commands
    auto* right = new QVBoxLayout;
    right->addWidget(new QLabel(tr("<b>Commands</b> (drag into the items, or double-click)")));
    auto* cmdFilter = new QHBoxLayout;
    m_cmdCategory = new QComboBox;
    m_cmdCategory->setObjectName("commandCategory");
    m_cmdCategory->addItem(tr("All"), QString());
    for (const QString& cat : CommandRegistry::categories()) m_cmdCategory->addItem(cat, cat);
    m_cmdSearch = new QLineEdit;
    m_cmdSearch->setObjectName("commandSearch");
    m_cmdSearch->setPlaceholderText(tr("Search"));
    m_cmdSearch->setClearButtonEnabled(true);
    cmdFilter->addWidget(m_cmdCategory, 1);
    cmdFilter->addWidget(m_cmdSearch, 1);
    right->addLayout(cmdFilter);
    m_cmdList = new CommandList;
    m_cmdList->setObjectName("commandList");
    m_cmdList->setIconSize(QSize(18, 18));
    for (const Command* c : CommandRegistry::instance().all()) {
        auto* it = new QTreeWidgetItem(m_cmdList, {c->text, QString(), c->id});
        it->setData(0, Qt::UserRole, c->id);
        it->setData(0, Qt::UserRole + 1, CommandRegistry::category(c->id));
        it->setToolTip(0, CommandRegistry::category(c->id));
        if (!c->iconName.isEmpty()) it->setIcon(1, Icons::get(c->iconName));
    }
    m_cmdList->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_cmdList->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_cmdList->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_cmdList->header()->setStretchLastSection(false);
    connect(m_cmdCategory, &QComboBox::currentIndexChanged, this, &ToolbarEditor::filterCommands);
    connect(m_cmdSearch, &QLineEdit::textChanged, this, &ToolbarEditor::filterCommands);
    right->addWidget(m_cmdList, 1);
    auto* addCmdBtn = new QPushButton(tr("Add to toolbar"));
    right->addWidget(addCmdBtn);
    cols->addLayout(right, 3);

    // ---- bottom
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel
                                         | QDialogButtonBox::RestoreDefaults);
    root->addWidget(buttons);

    // ---- wiring
    connect(m_barList, &QListWidget::currentRowChanged, this, &ToolbarEditor::selectBar);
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
    connect(removeBtn, &QPushButton::clicked, this, [this] {
        delete m_tree->currentItem();
        onItemSelected();
    });
    connect(m_itemCmd, &QPlainTextEdit::textChanged, this, &ToolbarEditor::applyItemEdit);
    connect(m_label, &QLineEdit::editingFinished, this, &ToolbarEditor::applyItemEdit);
    connect(m_icon, &QLineEdit::editingFinished, this, &ToolbarEditor::applyItemEdit);

    connect(m_shortcut, &QKeySequenceEdit::keySequenceChanged, this, &ToolbarEditor::applyItemEdit);
    connect(m_showLabel, &QCheckBox::toggled, this, &ToolbarEditor::applyItemEdit);
    connect(m_entryStyle, &QComboBox::currentIndexChanged, this, &ToolbarEditor::applyItemEdit);
    connect(m_menuArrow, &QCheckBox::toggled, this, &ToolbarEditor::applyItemEdit);
    connect(clearShortcut, &QToolButton::clicked, this, [this] { m_shortcut->clear(); applyItemEdit(); });

    connect(m_tree, &ItemTree::commandDropped, this, [this](const QString& id, QTreeWidgetItem* parent, int row) {
        QTreeWidgetItem* it = makeItem({{"command", id}});
        if (parent) { parent->insertChild(row, it); parent->setExpanded(true); }
        else m_tree->insertTopLevelItem(row, it);
        m_tree->setCurrentItem(it);
    });
    connect(m_cmdList, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem* it) { addCommand(it->data(0, Qt::UserRole).toString()); });
    connect(addCmdBtn, &QPushButton::clicked, this, [this] {
        if (auto* it = m_cmdList->currentItem()) addCommand(it->data(0, Qt::UserRole).toString());
    });

    connect(buttons, &QDialogButtonBox::accepted, this, [this] { if (save()) accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { save(); });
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
    for (const QJsonValue& v : cfg.value("toolbars").toArray()) {
        QJsonObject o = v.toObject();
        m_items << o.value("items").toArray();
        o.remove("items");
        m_bars << o;
        m_barList->addItem(QString("%1  (%2)").arg(o.value("title").toString(), o.value("id").toString()));
    }
    m_loading = false;
    if (!m_bars.isEmpty()) m_barList->setCurrentRow(0);
    else selectBar(-1);
}

bool ToolbarEditor::barIsMenuBar() const
{
    return m_cur >= 0 && m_cur < m_bars.size() && m_bars[m_cur].value("id").toString() == QLatin1String("menus");
}

bool ToolbarEditor::barShowsLabels() const
{
    return m_cur >= 0 && m_cur < m_bars.size() && m_bars[m_cur].value("style").toString("icon") != "icon";
}

void ToolbarEditor::filterCommands()
{
    const QString cat = m_cmdCategory->currentData().toString();
    const QString text = m_cmdSearch->text().trimmed();
    for (int i = 0; i < m_cmdList->topLevelItemCount(); ++i) {
        QTreeWidgetItem* it = m_cmdList->topLevelItem(i);
        const bool inCat = cat.isEmpty() || it->data(0, Qt::UserRole + 1).toString() == cat;
        const bool match = text.isEmpty() || it->text(0).contains(text, Qt::CaseInsensitive)
                           || it->text(2).contains(text, Qt::CaseInsensitive);
        it->setHidden(!(inCat && match));
    }
}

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

void ToolbarEditor::focusCommands()
{
    m_cmdList->setFocus();
    if (m_cmdList->topLevelItemCount()) m_cmdList->setCurrentItem(m_cmdList->topLevelItem(0));
}

void ToolbarEditor::commitCurrentBar()
{
    if (m_cur >= 0 && m_cur < m_items.size()) m_items[m_cur] = treeToJson();
}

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
        populateTree(nullptr, m_items[row]);
        m_tree->expandAll();
    }
    m_loading = false;
    onItemSelected();
}

// The background button shows the bar's colour (a swatch and its name), or "Default"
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
    m_barList->item(m_cur)->setText(QString("%1  (%2)").arg(b.value("title").toString(), b.value("id").toString()));
}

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
    QJsonObject b{{"id", id}, {"title", tr("New Toolbar")}, {"area", "top"}, {"style", "icon"},
                  {"iconSize", 22}, {"break", true}, {"visible", true}};
    m_bars << b;
    m_items << QJsonArray();
    m_loading = true;
    m_barList->addItem(QString("%1  (%2)").arg(b.value("title").toString(), id));
    m_loading = false;
    m_barList->setCurrentRow(m_bars.size() - 1);
}

void ToolbarEditor::deleteBar()
{
    const int row = m_cur;
    if (row < 0) return;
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

// ------------------------------------------------------------------ item tree

QJsonObject ToolbarEditor::itemObj(const QTreeWidgetItem* it) const
{
    return QJsonObject::fromVariantMap(it->data(0, Qt::UserRole).toMap());
}

QTreeWidgetItem* ToolbarEditor::makeItem(const QJsonObject& obj)
{
    auto* it = new QTreeWidgetItem;
    QJsonObject o = obj;
    o.remove("items");
    it->setData(0, Qt::UserRole, o.toVariantMap());
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
    if (isMenu(o)) f |= Qt::ItemIsDropEnabled;   // only menus can contain other items
    it->setFlags(f);
    refreshItemText(it);
    ItemTree::showEnabled(it);
    return it;
}

void ToolbarEditor::populateTree(QTreeWidgetItem* parent, const QJsonArray& items)
{
    for (const QJsonValue& v : items) {
        const QJsonObject o = v.toObject();
        QTreeWidgetItem* it = makeItem(o);
        if (parent) parent->addChild(it); else m_tree->addTopLevelItem(it);
        if (isMenu(o)) populateTree(it, o.value("items").toArray());
    }
}

QJsonArray ToolbarEditor::treeToJson(QTreeWidgetItem* parent) const
{
    QTreeWidgetItem* p = parent ? parent : m_tree->invisibleRootItem();
    QJsonArray out;
    for (int i = 0; i < p->childCount(); ++i) {
        QTreeWidgetItem* c = p->child(i);
        QJsonObject o = itemObj(c);
        if (isMenu(o)) o["items"] = treeToJson(c);
        out << o;
    }
    return out;
}

void ToolbarEditor::refreshItemText(QTreeWidgetItem* it)
{
    const QJsonObject o = itemObj(it);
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
        shortcut = QKeySequence(o.value("shortcut").toString()).toString(QKeySequence::NativeText);
        if (!shortcut.isEmpty() && !ToolbarBuilder::isKeyEnabled(o)) shortcut = tr("%1 (off)").arg(shortcut);
        icon = Icons::get(o.value("icon").toString());
        if (icon.isNull() && c) icon = Icons::get(c->iconName);
        tip = commandText(o);   // the action name, with its arguments
    }
    it->setIcon(0, icon);
    it->setText(1, text);
    it->setText(2, shortcut);
    it->setToolTip(1, tip);
}

void ToolbarEditor::insertItem(QTreeWidgetItem* it)
{
    QTreeWidgetItem* cur = m_tree->currentItem();
    if (cur && isMenu(itemObj(cur))) {
        cur->addChild(it);
        cur->setExpanded(true);
    } else if (cur) {
        if (QTreeWidgetItem* par = cur->parent()) par->insertChild(par->indexOfChild(cur) + 1, it);
        else m_tree->insertTopLevelItem(m_tree->indexOfTopLevelItem(cur) + 1, it);
    } else {
        m_tree->addTopLevelItem(it);
    }
    m_tree->setCurrentItem(it);
}

void ToolbarEditor::addCommand(const QString& id)
{
    if (m_cur < 0) return;
    insertItem(makeItem({{"command", id}}));
}

void ToolbarEditor::onItemSelected()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    m_loading = true;
    const QJsonObject o = it ? itemObj(it) : QJsonObject();
    const QString type = o.value("type").toString();
    const bool isCmd = it && type.isEmpty();
    const bool isMenuItem = it && type == "menu";
    m_itemBox->setEnabled(isCmd || isMenuItem);
    m_itemCmd->setReadOnly(!isCmd);
    m_itemCmd->setPlainText(isCmd ? commandText(o) : (isMenuItem ? tr("(menu)") : QString()));
    showCommandState();
    m_label->setText(o.value("label").toString());
    m_icon->setText(o.value("icon").toString());
    m_shortcut->setKeySequence(QKeySequence(o.value("shortcut").toString()));

    m_itemForm->setRowVisible(m_iconRow, isCmd || isMenuItem);
    m_itemForm->setRowVisible(m_iconStatus, isCmd || isMenuItem);
    {
        const Command* c = isCmd ? CommandRegistry::leadCommand(o.value("command").toString()) : nullptr;
        m_defaultIcon = c ? c->iconName : QString();
        m_icon->setPlaceholderText(m_defaultIcon.isEmpty() ? tr("picture file or theme icon name (none)")
                                                           : tr("picture file or theme icon name (default: %1)").arg(m_defaultIcon));
        showIconState();
    }
    m_itemForm->setRowVisible(m_shortcutRow, isCmd);

    const bool topButton = isCmd && !it->parent();   // entries inside menus always show their text
    m_itemForm->setRowVisible(m_showLabel, topButton);
    m_showLabel->setChecked(o.contains("showLabel") ? o.value("showLabel").toBool() : barShowsLabels());
    m_itemForm->setRowVisible(m_entryStyle, isMenuItem);
    m_itemForm->setRowVisible(m_menuArrow, isMenuItem && !it->parent());
    m_menuArrow->setChecked(o.contains("arrow") ? o.value("arrow").toBool() : !barIsMenuBar());
    m_entryStyle->setCurrentIndex(qMax(0, m_entryStyle->findData(o.value("entryStyle").toString())));
    m_loading = false;
}

// Under the command: why it cannot run (an unknown line, nothing typed); hidden while all is well.
void ToolbarEditor::showCommandState()
{
    QString err;
    if (!m_itemCmd->isReadOnly()) {
        const QString cmd = m_itemCmd->toPlainText();
        if (cmd.trimmed().isEmpty()) err = tr("A button needs a command: the previous one is kept");
        else CommandRegistry::leadCommand(cmd.trimmed(), &err);   // sets err for an unknown line
    }
    m_itemCmdStatus->setText(err.isEmpty() ? QString() : QStringLiteral("<small>%1</small>").arg(err.toHtmlEscaped()));
    m_itemCmdStatus->setVisible(!err.isEmpty());
    // the commands that take a value: an example line
    QString example;
    if (err.isEmpty() && !m_itemCmd->isReadOnly()) {
        QString id;
        QVariantMap args;
        const QString first = m_itemCmd->toPlainText().trimmed();
        if (!first.contains(u'\n') && CommandRegistry::parseLine(first, &id, &args)) example = CommandRegistry::argumentExample(id);
    }
    m_itemCmdHint->setText(example.isEmpty() ? QString()
                                             : QStringLiteral("<small>%1</small>").arg(tr("For example: %1").arg(example).toHtmlEscaped()));
    m_itemCmdHint->setVisible(!example.isEmpty());
}

// The command as one line of text: its own arguments written after it ("nav.goto D:\Projects"),
// so they never have to be edited as JSON. Several lines (a function) are shown as they are.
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

// What is typed goes back as "command" + "args" for a single built-in command (so the file stays as
// before: {"command": "nav.goto", "args": {"path": ...}}); one-line commands and functions as typed.
// Arguments that cannot be written on one line (formatLine leaves them out) are kept.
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

QToolButton* ToolbarEditor::codesButton(QPlainTextEdit* edit, QWidget* parent)
{
    auto* b = new QToolButton(parent);
    b->setObjectName("commandCodes");
    b->setText(QStringLiteral("{…}"));
    b->setToolTip(tr("Insert a code for the selected files and folders"));
    b->setPopupMode(QToolButton::InstantPopup);
    auto* m = new QMenu(b);
    m->setObjectName("commandCodesMenu");
    QChar sign;
    for (const CommandRegistry::SelectionCode& c : CommandRegistry::selectionCodes()) {
        if (!sign.isNull() && c.code.at(2) != sign) m->addSeparator();   // the required ones, then the optional ones
        sign = c.code.at(2);
        QAction* a = m->addAction(QStringLiteral("%1\t%2").arg(c.code, c.description));
        a->setData(c.code);
        QObject::connect(a, &QAction::triggered, edit, [edit, code = c.code] {
            QTextCursor cur = edit->textCursor();
            const QString before = cur.block().text().left(cur.positionInBlock());
            cur.insertText((before.isEmpty() || before.endsWith(u' ') ? QString() : QStringLiteral(" ")) + code);
            edit->setTextCursor(cur);
            edit->setFocus();
        });
    }
    m->addSeparator();
    QAction* help = m->addAction(tr("! = needed: without such an item nothing runs.   ? = may be missing."));
    help->setEnabled(false);
    b->setMenu(m);
    return b;
}

// The icon the item will show, and why: its own file, the theme, or a warning when the file is missing.
void ToolbarEditor::showIconState()
{
    const QString v = m_icon->text().trimmed();
    QIcon icon = Icons::get(v);
    QString state;
    bool bad = false;
    if (v.isEmpty()) {
        icon = Icons::get(m_defaultIcon);
        state = Icons::theme().isEmpty() ? QString() : tr("Icon theme: %1").arg(Icons::theme());
    } else if (Icons::isFile(v)) {
        const QString f = Icons::resolveFile(v);
        if (f.isEmpty()) { state = tr("File not found: the default icon is shown instead"); bad = true; }
        else if (icon.isNull()) { state = tr("This picture cannot be read: the default icon is shown instead"); bad = true; }
        else state = QDir::toNativeSeparators(f);
        if (icon.isNull()) icon = Icons::get(m_defaultIcon);
    } else if (icon.isNull()) {
        state = tr("No icon with this name in the icon theme or the system");
        bad = true;
        icon = Icons::get(m_defaultIcon);
    }
    m_iconPreview->setPixmap(icon.isNull() ? QPixmap() : icon.pixmap(22, 22));
    m_iconStatus->setText(state.isEmpty() ? QString() : QStringLiteral("<small>%1</small>").arg(state.toHtmlEscaped()));
    m_iconStatus->setStyleSheet(bad ? QStringLiteral("color:#c0392b;") : QString());
    m_iconStatus->setVisible(!state.isEmpty() && m_iconRow->isVisibleTo(this));
}

void ToolbarEditor::applyItemEdit()
{
    QTreeWidgetItem* it = m_tree->currentItem();
    if (!it || m_loading) return;
    QJsonObject o = itemObj(it);
    auto setOrRemove = [&o](const char* key, const QString& v) {
        if (v.isEmpty()) o.remove(key); else o[key] = v;
    };
    setOrRemove("label", m_label->text().trimmed());
    setOrRemove("icon", m_icon->text().trimmed());   // buttons and menus
    if (isMenu(o)) setOrRemove("entryStyle", m_entryStyle->currentData().toString());
    if (isMenu(o) && !it->parent()) {   // stored only where it differs from the bar's default
        if (m_menuArrow->isChecked() == !barIsMenuBar()) o.remove("arrow");
        else o["arrow"] = m_menuArrow->isChecked();
    }
    if (o.value("type").toString().isEmpty() && !m_itemCmd->isReadOnly()) {
        // keep the lines as typed, without trailing blanks; an empty command keeps the old one
        QString cmd = m_itemCmd->toPlainText();
        while (!cmd.isEmpty() && cmd.back().isSpace()) cmd.chop(1);
        if (!cmd.trimmed().isEmpty()) storeCommand(o, cmd);
        showCommandState();
        const Command* c = CommandRegistry::leadCommand(o.value("command").toString());
        m_defaultIcon = c ? c->iconName : QString();
        showIconState();
    }
    if (!isMenu(o)) {
        setOrRemove("shortcut", m_shortcut->keySequence().toString(QKeySequence::PortableText).section(',', 0, 0));
        // per-button label: stored only where it differs from the toolbar's style
        if (!it->parent() && o.value("type").toString().isEmpty()) {
            if (m_showLabel->isChecked() == barShowsLabels()) o.remove("showLabel");
            else o["showLabel"] = m_showLabel->isChecked();
        }

    }
    it->setData(0, Qt::UserRole, o.toVariantMap());
    refreshItemText(it);
}

// ------------------------------------------------------------------ saving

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

ToolbarEditor* ToolbarEditor::open(Window* l, const QString& barId, const QString& path, bool insert)
{
    if (ButtonEditDialog* small = findSingle<ButtonEditDialog>()) small->reject();
    ToolbarEditor* ed = showSingle<ToolbarEditor>([l] { return new ToolbarEditor(l); });
    if (!barId.isEmpty()) ed->selectItem(barId, path);
    if (insert) ed->focusCommands();
    return ed;
}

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

void ToolbarEditor::showShortcuts()
{
    m_tabs->setCurrentIndex(1);
    fillShortcuts();
}

namespace {
// one key: of a toolbar button / menu entry (bar + path) or of a key without a button (hotkey >= 0)
struct KeyRow {
    QString key, portable, action, command, where, bar, path;
    int hotkey = -1;
    bool keyOn = true;     // the row's check box: a key without a button not "disabled", a button's key not "keyDisabled"
    bool entryOn = true;   // the button or menu entry itself is on
    bool active() const { return keyOn && entryOn; }   // the key works (only these can clash)
};

QString actionName(const QJsonObject& o)
{
    const QString id = o.value("command").toString();
    QString action = o.value("label").toString();
    if (action.isEmpty()) {
        const Command* c = CommandRegistry::leadCommand(id);
        action = c && c->id != QLatin1String(Cmd::ItemExec) ? c->text : id.section(u'\n', 0, 0).trimmed();
    }
    action.remove(u'&');
    return action;
}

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
        r.action = actionName(o);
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
            if (isMenu(o)) {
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

// The Command Editor on one entry of this editor; OK puts the result back here (not saved before OK / Apply)
ButtonEditDialog* ToolbarEditor::newShortcut()
{
    return editShortcut(nullptr);
}

ButtonEditDialog* ToolbarEditor::editShortcut(QTreeWidgetItem* row)
{
    return openShortcut(row, false);
}

ButtonEditDialog* ToolbarEditor::cloneShortcut(QTreeWidgetItem* row)
{
    return row ? openShortcut(row, true) : nullptr;
}

// The entry of `row` (none: a new key); clone: a new key without a button with the row's command and name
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
        item = itemObj(m_tree->currentItem());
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
        QJsonObject o = itemObj(it);
        if (ToolbarBuilder::isKeyEnabled(o) == on) return;
        ToolbarBuilder::setKeyEnabled(o, on);
        it->setData(0, Qt::UserRole, o.toVariantMap());
        refreshItemText(it);
        onItemSelected();
    }
    QTimer::singleShot(0, this, [this] { fillShortcuts(); });   // not inside the click on the row being replaced
}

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
            QJsonObject o = itemObj(it);
            o.remove("shortcut");   // the button stays
            it->setData(0, Qt::UserRole, o.toVariantMap());
            refreshItemText(it);
            onItemSelected();
        }
        m_tabs->blockSignals(false);
    }
    fillShortcuts();
}
