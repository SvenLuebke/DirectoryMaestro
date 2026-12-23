// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "InlineRename.h"
#include <QPixmap>
#include <QStyle>
#include <QApplication>
#include <QPainter>

#include <QLineEdit>
#include <QPointer>
#include <QTimer>

static QString g_mode = QStringLiteral("name");

namespace InlineRename {

QStringList modes() { return {QStringLiteral("name"), QStringLiteral("all")}; }

void setSelectMode(const QString& mode) { g_mode = modes().contains(mode) ? mode : QStringLiteral("name"); }

QString selectMode() { return g_mode; }

QPair<int, int> selection(const QString& name, bool isDir, const QString& mode)
{
    if (mode == QLatin1String("all") || isDir) return {0, int(name.size())};
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0) return {0, int(name.size())};   // no extension, or ".bashrc"
    return {0, dot};
}

}   // namespace InlineRename

QWidget* RenameDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    if (index.column() != 0) return nullptr;
    auto* e = qobject_cast<QLineEdit*>(QStyledItemDelegate::createEditor(parent, option, index));
    if (!e) e = new QLineEdit(parent);
    e->setObjectName(QStringLiteral("renameEditor"));
    e->setFrame(true);
    // the name stays where it was drawn: centred under a thumbnail, left in Details and List
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    e->setAlignment((opt.displayAlignment & Qt::AlignHorizontal_Mask) | Qt::AlignVCenter);
    return e;
}

void RenameDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    auto* e = qobject_cast<QLineEdit*>(editor);
    if (!e) { QStyledItemDelegate::setEditorData(editor, index); return; }
    const QString name = presetText.isEmpty() ? index.data(Qt::EditRole).toString() : presetText;
    presetText.clear();
    e->setText(name);
    const auto sel = InlineRename::selection(name, isDir && isDir(index));
    // the view selects all of it once the editor is shown: choose the part afterwards
    QPointer<QLineEdit> p(e);
    auto apply = [p, sel] { if (p) p->setSelection(sel.first, sel.second); };
    apply();
    QTimer::singleShot(0, e, apply);
}

void RenameDelegate::setModelData(QWidget* editor, QAbstractItemModel*, const QModelIndex& index) const
{
    auto* e = qobject_cast<QLineEdit*>(editor);
    if (!e) return;
    const QString name = e->text().trimmed();
    if (name.isEmpty() || name == index.data(Qt::EditRole).toString()) return;
    if (onRename) onRename(index, name);
}

/// The room right of a right-aligned value (Size and the other number columns): about one character, so that
/// it does not run into a left-aligned column beside it (Modified). 0 for the other cells.
int RenameDelegate::rightPad(const QStyleOptionViewItem& option, const QModelIndex& index)
{
    return (index.data(Qt::TextAlignmentRole).toInt() & Qt::AlignRight) ? option.fontMetrics.averageCharWidth() : 0;
}

QSize RenameDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QSize s = QStyledItemDelegate::sizeHint(option, index);
    s.rwidth() += rightPad(option, index);   // a column fitted to its contents keeps the room
    if (rowSpacing >= 0) {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        if (opt.decorationPosition != QStyleOptionViewItem::Left && opt.decorationPosition != QStyleOptionViewItem::Right)
            return s;   // thumbnails: the name below the picture keeps its room
        int h = opt.fontMetrics.height();
        if (opt.features & QStyleOptionViewItem::HasDecoration) h = qMax(h, opt.decorationSize.height());
        s.setHeight(h + 2 * rowSpacing);
    }
    if (margin > 0) s += QSize(index.column() == 0 ? margin : 0, 2 * margin);
    return s;
}

void RenameDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem opt = option;
    if (margin > 0 && index.column() == 0) opt.rect.adjust(margin, 0, 0, 0);
    QStyledItemDelegate::updateEditorGeometry(editor, opt, index);
}

void RenameDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    const int left = margin > 0 && index.column() == 0 ? margin : 0;
    const int right = rightPad(option, index);
    if (left > 0 || right > 0) {
        // the selection still fills the whole cell; icon and name start `margin` further right, a right-aligned
        // value ends rightPad before the cell's end
        QStyleOptionViewItem bg = option;
        initStyleOption(&bg, index);
        bg.text.clear();
        bg.icon = QIcon();
        bg.features &= ~(QStyleOptionViewItem::HasDisplay | QStyleOptionViewItem::HasDecoration);
        const QWidget* w = option.widget;
        (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &bg, painter, w);
        QStyleOptionViewItem shifted = option;
        shifted.rect.adjust(left, 0, -right, 0);
        shifted.state &= ~QStyle::State_HasFocus;
        paintItem(painter, shifted, index, true);
        return;
    }
    paintItem(painter, option, index, false);
}

void RenameDelegate::paintItem(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index, bool noBackground) const
{
    if (!isCut || !isCut(index)) {
        if (!noBackground) { QStyledItemDelegate::paint(painter, option, index); return; }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        opt.backgroundBrush = Qt::NoBrush;
        opt.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver);   // the background was drawn already
        if (option.state & QStyle::State_Selected) {
            opt.palette.setColor(QPalette::Text, opt.palette.color(QPalette::HighlightedText));
            opt.palette.setColor(QPalette::WindowText, opt.palette.color(QPalette::HighlightedText));
        }
        const QWidget* w = opt.widget;
        (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &opt, painter, w);
        return;
    }
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);   // also the thumbnail (ThumbnailDelegate)
    if (!opt.icon.isNull()) {
        // a faded copy of the icon at the size drawn
        const QSize sz = opt.decorationSize.isValid() ? opt.decorationSize : QSize(16, 16);
        const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
        const QPixmap src = opt.icon.pixmap(sz, dpr);
        QPixmap faded(src.size());
        faded.setDevicePixelRatio(src.devicePixelRatio());
        faded.fill(Qt::transparent);
        QPainter fp(&faded);
        fp.setOpacity(0.35);
        fp.drawPixmap(0, 0, src);
        fp.end();
        opt.icon = QIcon(faded);
    }
    opt.font.setItalic(true);
    const QColor gray = opt.palette.color(QPalette::Disabled, QPalette::Text);
    opt.palette.setColor(QPalette::Text, gray);
    opt.palette.setColor(QPalette::WindowText, gray);
    if (noBackground) {
        opt.backgroundBrush = Qt::NoBrush;
        opt.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver);
    }
    const QWidget* w = opt.widget;
    QStyle* style = w ? w->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, w);
}
