// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDialog>
#include <QListWidget>
#include <QTreeWidget>
#include <QJsonArray>
#include <QJsonObject>
#include <QVector>
#include <functional>

class QCheckBox;
class QComboBox;
class QMenu;
class QGroupBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;
class QTreeWidgetItem;
class QFormLayout;
class Window;

// Each function of these classes is described at its definition in ToolbarEditor.cpp.
/// Source of command drags: carries only the command id.
/// Shown as a table: Function | Icon | Action name.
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

/// The "Commands" column of the Toolbars and Context Menus tabs: a category filter and a search field over
/// the CommandList, and an add button (addText). chosen(id) on a double-click or the button. Object names:
/// prefix + "CommandList", "CommandCategory", "CommandSearch", "AddCommand" (prefix "" starts them small:
/// "commandList").
class CommandPicker : public QWidget
{
    Q_OBJECT
public:
    CommandPicker(const QString& addText, const QString& prefix, QWidget* parent = nullptr);
    CommandList* list() const { return m_list; }

signals:
    void chosen(const QString& commandId);

private:
    void filter();
    CommandList* m_list;
    QComboBox* m_category;   ///< All / File/Folder Actions / Navigation / ...
    QLineEdit* m_search;
};

/// The item tree: reorders its own items by drag & drop and accepts commands dragged from CommandList.
class ItemTree : public QTreeWidget
{
    Q_OBJECT
public:
    explicit ItemTree(QWidget* parent = nullptr);
    static void showEnabled(QTreeWidgetItem* it);
    static bool mayRemove(const QTreeWidgetItem* it);
    QTreeWidgetItem* cloneTo(QTreeWidgetItem* it, QTreeWidgetItem* parent, int row);
    void insertAt(QTreeWidgetItem* it, QTreeWidgetItem* parent, int row);
    void insertAfterCurrent(QTreeWidgetItem* it);

signals:
    void commandDropped(const QString& commandId, QTreeWidgetItem* parent, int row);   ///< parent == nullptr: top level
    void entryToggled(QTreeWidgetItem* it);
    void itemsInserted(QTreeWidgetItem* parent, int first, int last);   ///< loaded, added or moved; parent == nullptr: top level
    void newItemPlaced(QTreeWidgetItem* it);   ///< a new item (added, dropped command, clone) is in place, not yet selected

protected:
    QStringList mimeTypes() const override;
    void dropEvent(QDropEvent* e) override;
    void dropTarget(QDropEvent* e, QTreeWidgetItem** parent, int* row);
    void rowsInserted(const QModelIndex& parent, int start, int end) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void paintEvent(QPaintEvent* e) override;

public:
    QRect dropMark() const { return m_dropMark; }   ///< where the drop mark is drawn now (empty: none)
    bool dropMarkOnto() const { return m_dropOnto; }   ///< true: a frame (into that item), false: a line

private:
    void setDropMark(const QRect& r, bool onto);
    QRect m_dropMark;
    bool m_dropOnto = false;
};

/// GUI for editing the toolbar configuration (the same JSON the bars are built from).
class ToolbarEditor : public QDialog
{
    Q_OBJECT
public:
    static QString commandText(const QJsonObject& item);
    static void storeCommand(QJsonObject& item, const QString& text);
    static QMenu* restoreMenu(QWidget* parent, const char* name, const QString& title, const char* actionName,
                              const QString& tip, std::function<void()> restore);
    static ToolbarEditor* open(Window* l, const QString& barId = {}, const QString& path = {});
    explicit ToolbarEditor(QWidget* parent = nullptr);

    QJsonObject currentConfig();
    bool save();
    bool selectItem(const QString& barId, const QString& path);
    void showShortcuts();
    class ContextMenuPage* contextMenuPage() const { return m_contextPage; }   // the Context Menus tab
    class ButtonEditDialog* newShortcut();
    class ButtonEditDialog* editShortcut(QTreeWidgetItem* row);
    class ButtonEditDialog* cloneShortcut(QTreeWidgetItem* row);
    void removeShortcut(QTreeWidgetItem* row);
    void setShortcutEnabled(QTreeWidgetItem* row, bool on);
    QTreeWidget* shortcutTable() const { return m_keys; }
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
    void addCommand(const QString& id);
    void onItemSelected();
    void applyItemEdit();
    void applyBarEdit();
    void showBarBackground();
    void newBar();
    void deleteBar();
    void restoreBar(int row);
    void putBar(int row, QJsonObject bar);
    void showBarLine(int row);
    void barListMenu(const QPoint& at);
    QWidget* buildShortcutsPage();
    void fillShortcuts();

    class QTabWidget* m_tabs;
    class ContextMenuPage* m_contextPage = nullptr;
    QTreeWidget* m_keys;            ///< the Shortcuts tab
    QLineEdit* m_keyFilter;
    QLabel* m_keySummary;
    class QPushButton *m_keyEdit = nullptr, *m_keyClone = nullptr, *m_keyRemove = nullptr;
    class ButtonEditDialog* openShortcut(QTreeWidgetItem* row, bool clone);
    QJsonArray m_hotkeys;           ///< keys without a button (hotkeys.json)
    QListWidget* m_barList;
    ItemTree* m_tree;
    CommandPicker* m_commands;

    QLineEdit *m_barTitle;
    QComboBox *m_barArea, *m_barStyle;
    QSpinBox* m_barIconSize;
    QCheckBox* m_barBreak;
    QCheckBox* m_barVisible;
    class QPushButton* m_barBg = nullptr;       ///< the background colour
    class QToolButton* m_barBgClear = nullptr;
    QLineEdit* m_barFile;

    QGroupBox* m_itemBox;
    class CommandForm* m_itemForm;   ///< command, label, tooltip, icon, shortcut (as in the Command Editor)
    class QComboBox* m_entryStyle;   ///< menus: icon and text / text only / icon only
    QCheckBox* m_menuArrow;          ///< top-level menus: the small down arrow
    class QComboBox* m_click;        ///< entries of a click button: the mouse button they are for
    void assignClick(QTreeWidgetItem* it);
    class QPushButton* m_itemRemove = nullptr;   ///< greyed for a locked action outside Expert mode
    QCheckBox* m_showLabel;          ///< per button: label on/off (top-level buttons only)
    bool barShowsLabels() const;
    bool barIsMenuBar() const;

    QJsonObject m_other;            ///< everything in the config file that is not a toolbar (kept as is)
    QVector<QJsonObject> m_bars;    ///< toolbar properties (without items)
    QVector<QJsonArray> m_items;    ///< items per toolbar, valid except for the one being edited
    int m_cur = -1;
    bool m_loading = false;
};
