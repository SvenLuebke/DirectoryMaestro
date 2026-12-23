// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QModelIndexList>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <functional>

class QAbstractItemView;

// What is shown under the mouse pointer while files are dragged out of a file display
// (Preferences > File Displays > Drag and Drop):
//   "rows"  - the rows as they look in the list (Qt's usual drag picture)
//   "names" - a compact list of icons and names ("+ 12 more" below eight)
//   "icon"  - the first item's icon, with the number of items
//   "none"  - nothing, only the pointer
// plus how opaque it is (10..100 %).
namespace DragImage {

QStringList modes();
void setStyle(const QString& mode, int opacityPercent);
QString mode();
int opacity();

// The picture for dragging `indexes` (column 0, one per item) out of `view`; hotSpot is where the
// pointer is on it. A null pixmap for "none".
QPixmap make(QAbstractItemView* view, const QModelIndexList& indexes, const QPoint& pointer, QPoint* hotSpot);

// Starts the drag the way QAbstractItemView would, with the picture above; with the left or the right button.
void startDrag(QAbstractItemView* view, Qt::DropActions supported, Qt::DropAction defaultAction,
               Qt::MouseButton button = Qt::LeftButton);
void setTestHook(std::function<void(QAbstractItemView*, Qt::MouseButton)> hook);   // tests: instead of dragging
QString& lastHint();   // the last "running as administrator" hint (for tests)

// "Move to Photos" / "Copy to Photos" next to the pointer while files are dragged over a file
// display of Directory Maestro (Preferences > Drag and Drop, on by default). Hidden on leave and drop.
void setDropLabelEnabled(bool on);
bool dropLabelEnabled();
void showDropLabel(const QPoint& globalPos, Qt::DropAction action, const QString& targetFolder);
void hideDropLabel();
QString dropLabelText();   // what it shows now, "" when hidden (tests)

} // namespace DragImage
