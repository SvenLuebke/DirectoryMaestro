#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

class CommandList;
class ItemTree;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QTreeWidgetItem;

// Customize Toolbars > Context Menus: the right-click menus of context_menus.json (ContextMenu.h).
// A list of the menus, the entries of the selected one (drag to reorder, drop onto a submenu to
// nest, commands dragged in from the right) and the selected entry's properties.
class ContextMenuPage : public QWidget
{
    Q_OBJECT
public:
    explicit ContextMenuPage(QWidget* parent = nullptr);
    void load(const QJsonObject& menus);   // the config's "contextMenus"; missing menus get the built-in ones
    QJsonObject menus();                   // what is shown now
    void restoreDefaults();                // the built-in menus (not saved yet)
    bool selectMenu(const QString& id);

    // "when" presets of the editor: index -> tokens ("clipboard" is a checkbox of its own)
    static QList<QStringList> whenPresets();

private:
    void showMenu(int row);
    void commit();                         // tree -> m_menus[m_cur]
    QJsonArray treeToJson(QTreeWidgetItem* parent) const;
    void populate(QTreeWidgetItem* parent, const QJsonArray& items);
    QTreeWidgetItem* makeItem(const QJsonObject& o);
    void refreshText(QTreeWidgetItem* it);
    void insert(QTreeWidgetItem* it);
    void onSelected();
    void applyEdit();
    void filterCommands();

    QListWidget* m_menuList;
    QCheckBox* m_explorer;                 // own menus: use the Explorer menu (Windows)
    QLabel* m_positionLabel;
    QComboBox* m_position;                 // Windows additions: above / below Explorer's entries
    QLabel* m_menuInfo;
    ItemTree* m_tree;
    QGroupBox* m_props;
    QLineEdit *m_command, *m_label, *m_icon, *m_patterns;
    QComboBox* m_when;
    QCheckBox* m_clipboard;
    QLineEdit* m_search;
    CommandList* m_commands;

    QStringList m_ids;                     // the menus in the list
    QJsonObject m_menus;                   // id -> definition (items valid except for the one shown)
    QString m_cur;
    bool m_loading = false;
};
