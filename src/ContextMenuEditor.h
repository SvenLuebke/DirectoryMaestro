// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QWidget>

class CommandPicker;
class ContainerList;
class ItemTree;
class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QTreeWidgetItem;

/// Customize Toolbars > Context Menus: the right-click menus of context_menus.json (ContextMenu.h).
/// A list of the menus, the entries of the selected one (drag to reorder, drop onto a submenu to
/// nest, onto another menu in the list to move them there, commands dragged in from the right) and the
/// selected entry's properties. The list and the entries are the same classes as for the toolbars
/// (ContainerList, ItemTree); only the properties differ.
// Each function is described at its definition in ContextMenuEditor.cpp.
class ContextMenuPage : public QWidget
{
    Q_OBJECT
public:
    explicit ContextMenuPage(QWidget* parent = nullptr);
    void load(const QJsonObject& menus);
    QJsonObject menus();
    void restoreDefaults();
    void restoreMenu(const QString& id);
    bool selectMenu(const QString& id);
    bool selectEntry(const QString& id, const QString& path);
    void setKeyEnabled(const QString& id, const QString& path, bool on);

    static QList<QStringList> whenPresets();

private:
    void showMenu(int row);
    void commit();
    void refreshText(QTreeWidgetItem* it);
    void onSelected();
    void applyEdit();

    ContainerList* m_menuList;
    QCheckBox* m_explorer;                 ///< own menus: use the Explorer menu (Windows)
    QLabel* m_positionLabel;
    QComboBox* m_position;                 ///< Windows additions: above / below Explorer's entries
    QLabel* m_menuInfo;
    ItemTree* m_tree;
    class QPushButton* m_remove = nullptr;   ///< greyed for a locked action outside Expert mode
    QGroupBox* m_props;
    class CommandForm* m_form;             ///< command, label, icon, shortcut (as in the Command Editor)
    QLineEdit* m_patterns;
    QComboBox* m_when;
    QCheckBox* m_clipboard;
    CommandPicker* m_commands;

    QStringList m_ids;                     ///< the menus in the list
    QJsonObject m_menus;                   ///< id -> definition (items valid except for the one shown)
    QString m_cur;
    bool m_loading = false;
};
