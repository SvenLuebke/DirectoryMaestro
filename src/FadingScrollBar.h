// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QScrollBar>
#include <QTimer>
#include <QVariantAnimation>

class QAbstractScrollArea;

// A slim scrollbar for the file lists and the preview: a rounded handle and two small arrow buttons. Away from the mouse it is a
// thin, faint line; it turns clear while the list scrolls and fades back a moment later. With the
// mouse over it, it is fully visible and its handle grows to the bar's full width.
// Each function is described at its definition in FadingScrollBar.cpp.
class FadingScrollBar : public QScrollBar
{
    Q_OBJECT
public:
    explicit FadingScrollBar(Qt::Orientation orientation, QWidget* parent = nullptr);
    static void install(QAbstractScrollArea* area, FadingScrollBar* vertical = nullptr);

    static constexpr int kExtent = 12;   // the bar's width (vertical) or height (horizontal), in px

protected:
    void paintEvent(QPaintEvent* e) override;
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    bool event(QEvent* e) override;

private:
    void animateTo(qreal target);
    void flash();

    qreal m_level = 0;   // 0: thin and faint, 0.5: thin and clear (scrolling), 1: wide and clear (hovered)
    bool m_hover = false;
    QVariantAnimation m_anim;
    QTimer m_fadeDelay;
};
