// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
// Renaming in the file display itself (F2 / File > Rename): an editor over the name, opened by
// FilePane::startRename(). What is selected in it at first follows Preferences > File Displays > Renaming:
// "name" = the name without its extension (folders and ".dotfiles": all of it), "all" = the whole name.
#include <QStyledItemDelegate>
#include <functional>

namespace InlineRename {
QStringList modes();                                   // "name", "all"
void setSelectMode(const QString& mode);               // application-wide (DisplayConfig::applyGlobal)
QString selectMode();
// the part of a name selected when the editor opens: start and length
QPair<int, int> selection(const QString& name, bool isDir, const QString& mode = selectMode());
}

// The item delegate of both views: the name column gets a line editor; a changed name goes to
// onRename (the pane runs file.rename with it), never into the model.
class RenameDelegate : public QStyledItemDelegate
{
    Q_OBJECT
public:
    explicit RenameDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}
    std::function<void(const QModelIndex& index, const QString& newName)> onRename;
    std::function<bool(const QModelIndex& index)> isDir;
    std::function<bool(const QModelIndex& index)> isCut;   // Cut Files: drawn faded (icon) and gray / italic (text)

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    // Details / List: air around the names, left of the icon and above / below each row (pixels)
    int margin = 0;
    // Details / List: -1 = the row height the style gives; 0..16 = the text (or icon, if taller) plus this above
    // and below, without the style's own padding (which is large in some Linux styles). `margin` adds to it.
    int rowSpacing = -1;
    // the next editor starts with this text instead of the name (once; Change Name after a conflict)
    mutable QString presetText;

    static int rightPad(const QStyleOptionViewItem& option, const QModelIndex& index);

private:
    void paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, bool noBackground) const;
public:

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
};
