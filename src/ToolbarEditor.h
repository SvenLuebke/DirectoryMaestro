#pragma once
#include <QDialog>
#include <QListWidget>
#include <QTreeWidget>
#include <QJsonArray>
#include <QJsonObject>
#include <QVector>

class QCheckBox;
class QComboBox;
class QGroupBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTreeWidgetItem;
class QFormLayout;
class Window;

// Source of command drags: carries only the command id.
// Shown as a table: Function | Icon | Action name.
class CommandList : public QTreeWidget
{
    Q_OBJECT
public:
    explicit CommandList(QWidget* parent = nullptr);
    static QString mimeFormat() { return QStringLiteral("application/x-dirmaestro-command"); }

protected:
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;
    QStringList mimeTypes() const override;
};

// The item tree: reorders its own items by drag & drop and accepts commands dragged from CommandList.
class ItemTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit ItemTree(QWidget* parent = nullptr);
    // The check box of an entry (column 0) and its look, from its "disabled" (struck out and grey when off).
    // Call after the entry's text is set; a click on the box changes "disabled" and emits entryToggled.
    static void showEnabled(QTreeWidgetItem* it);

signals:
    void commandDropped(const QString& commandId, QTreeWidgetItem* parent, int row);   // parent == nullptr: top level
    void entryToggled(QTreeWidgetItem* it);

protected:
    QStringList mimeTypes() const override;
    void dropEvent(QDropEvent* e) override;
};

// GUI for editing the toolbar configuration (the same JSON the bars are built from).
class ToolbarEditor : public QDialog
{
    Q_OBJECT
public:
    // A command with its arguments as one line ("nav.goto D:\\Projects"), and that line back into the
    // item: "command" + "args" for one built-in command, one-line commands and functions as typed.
    static QString commandText(const QJsonObject& item);
    static void storeCommand(QJsonObject& item, const QString& text);
    // A small button with a menu of the selection codes ({f!}, {F!}, {d!} ...); a pick goes in at the cursor
    static class QToolButton* codesButton(class QPlainTextEdit* edit, QWidget* parent = nullptr);
    // Customize Toolbars, not modal and once for the app (the open one comes to the front), optionally on
    // one entry; an open button editor (ButtonEditDialog) closes, as with its Advanced... button.
    static ToolbarEditor* open(Window* l, const QString& barId = {}, const QString& path = {}, bool insert = false);
    explicit ToolbarEditor(QWidget* parent = nullptr);

    QJsonObject currentConfig();   // what save() would write
    bool save();                   // writes the user config and reloads every window's toolbars
    // Opens on one item: bar id + index path ("3" = 4th item, "2/0" = first entry of the 3rd item's menu).
    bool selectItem(const QString& barId, const QString& path);
    void focusCommands();          // "Insert New Button": the command list, to add after the selected item
    void showShortcuts();          // the Shortcuts tab: every key of the toolbars and menus in one table
    class ContextMenuPage* contextMenuPage() const { return m_contextPage; }   // the Context Menus tab
    // The Shortcuts tab's buttons: the Command Editor (ButtonEditDialog, not modal) on a new key without a
    // button, or on the row's entry; OK puts the result into this editor (saved with OK / Apply here).
    class ButtonEditDialog* newShortcut();
    class ButtonEditDialog* editShortcut(QTreeWidgetItem* row);
    // Clone...: the Command Editor on a new key without a button with the row's command and name (no key)
    class ButtonEditDialog* cloneShortcut(QTreeWidgetItem* row);
    void removeShortcut(QTreeWidgetItem* row);   // a key without a button goes; a button only loses its key
    // The row's check box: a key without a button on/off ("disabled"), a button's key on/off ("keyDisabled");
    // the table is filled again right after
    void setShortcutEnabled(QTreeWidgetItem* row, bool on);
    QTreeWidget* shortcutTable() const { return m_keys; }
    // Who uses `key` in cfg (toolbars, menus and keys without a button), as "Action (where)", without the
    // entry at bar/path, or hotkey number skipHotkey
    static QStringList keyUsers(const QJsonObject& cfg, const QString& portableKey, const QString& skipBar = {},
                                const QString& skipPath = {}, int skipHotkey = -1);

private:
    void loadFrom(const QJsonObject& cfg);
    void selectBar(int row);
    void commitCurrentBar();
    void populateTree(QTreeWidgetItem* parent, const QJsonArray& items);
    QJsonArray treeToJson(QTreeWidgetItem* parent = nullptr) const;
    QTreeWidgetItem* makeItem(const QJsonObject& obj);
    QJsonObject itemObj(const QTreeWidgetItem* it) const;
    void refreshItemText(QTreeWidgetItem* it);
    void insertItem(QTreeWidgetItem* it);
    void addCommand(const QString& id);
    void onItemSelected();
    void applyItemEdit();
    void applyBarEdit();
    void showBarBackground();   // the Background button: swatch and name, or "Default"
    void newBar();
    void deleteBar();
    QWidget* buildShortcutsPage();
    void fillShortcuts();

    class QTabWidget* m_tabs;
    class ContextMenuPage* m_contextPage = nullptr;
    QTreeWidget* m_keys;            // the Shortcuts tab
    QLineEdit* m_keyFilter;
    QLabel* m_keySummary;
    class QPushButton *m_keyEdit = nullptr, *m_keyClone = nullptr, *m_keyRemove = nullptr;
    class ButtonEditDialog* openShortcut(QTreeWidgetItem* row, bool clone);
    QJsonArray m_hotkeys;           // keys without a button (hotkeys.json)
    QListWidget* m_barList;
    ItemTree* m_tree;
    CommandList* m_cmdList;

    QLineEdit *m_barTitle;
    QComboBox *m_barArea, *m_barStyle;
    QSpinBox* m_barIconSize;
    QCheckBox* m_barBreak;
    QCheckBox* m_barVisible;
    class QPushButton* m_barBg = nullptr;       // the background colour
    class QToolButton* m_barBgClear = nullptr;
    QLineEdit* m_barFile;

    QGroupBox* m_itemBox;
    QFormLayout* m_itemForm;
    QPlainTextEdit* m_itemCmd;   // the command; several lines = a function
    QLabel* m_itemCmdStatus = nullptr;
    QLineEdit *m_label, *m_icon;
    QLabel* m_itemCmdHint = nullptr;   // under the command: an example of what may follow it
    QWidget* m_iconRow = nullptr;
    QLabel* m_iconPreview = nullptr;
    QLabel* m_iconStatus = nullptr;
    QString m_defaultIcon;   // the command's own icon name
    void showIconState();
    void showCommandState();
    QKeySequenceEdit* m_shortcut;
    QWidget* m_shortcutRow;
    class QComboBox* m_entryStyle;
    QCheckBox* m_menuArrow;          // top-level menus: the small down arrow   // menus: icon and text / text only / icon only
    QCheckBox* m_showLabel;          // per button: label on/off (top-level buttons only)
    QComboBox* m_cmdCategory;        // All / File/Folder Actions / Navigation / ...
    QLineEdit* m_cmdSearch;
    void filterCommands();
    bool barShowsLabels() const;
    bool barIsMenuBar() const;     // the current bar's own style shows text

    QJsonObject m_other;            // everything in the config file that is not a toolbar (kept as is)
    QVector<QJsonObject> m_bars;    // toolbar properties (without items)
    QVector<QJsonArray> m_items;    // items per toolbar, valid except for the one being edited
    int m_cur = -1;
    bool m_loading = false;
};
