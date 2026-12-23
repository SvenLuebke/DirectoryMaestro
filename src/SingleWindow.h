// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QApplication>
#include <QWidget>

// Settings windows (Preferences, Customize Toolbars, the button editor, Layouts, Undo History) are not
// modal: the windows stay usable while one is open. There is one of each kind for the whole app;
// asking for it again brings the open one to the front.

// The open window of that kind, or null
template <class W>
W* findSingle()
{
    for (QWidget* w : QApplication::topLevelWidgets())
        if (auto* d = qobject_cast<W*>(w); d && d->isVisible()) return d;
    return nullptr;
}

template <class W>
void bringToFront(W* w)
{
    if (w->isMinimized()) w->showNormal();
    w->raise();
    w->activateWindow();
}

// Shows the open window of that kind, or a new one from make() (deleted when it closes).
template <class W, class Make>
W* showSingle(Make make)
{
    if (W* open = findSingle<W>()) { bringToFront(open); return open; }
    W* w = make();
    w->setAttribute(Qt::WA_DeleteOnClose);
    w->setWindowModality(Qt::NonModal);
    w->show();
    bringToFront(w);
    return w;
}
