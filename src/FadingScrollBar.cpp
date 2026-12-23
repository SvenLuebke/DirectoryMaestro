// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FadingScrollBar.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QPainter>
#include <QStyleOptionSlider>

namespace {
constexpr qreal kIdleOpacity = 0.35;   // the faint line away from the mouse
constexpr int kThin = 4;               // handle thickness when not hovered, px
constexpr int kFadeDelayMs = 900;      // after scrolling, how long the bar stays clear
constexpr int kAnimMs = 180;

// The geometry, for the style sheet style that then computes where the handle and the arrow
// buttons are (%1: the bar's extent, also the arrow buttons' length). The look comes from paintEvent.
const char* kSheet =
    "QScrollBar { border: none; }"
    "QScrollBar:vertical { width: %1px; margin: %1px 0 %1px 0; }"
    "QScrollBar:horizontal { height: %1px; margin: 0 %1px 0 %1px; }"
    "QScrollBar::handle:vertical { min-height: 24px; }"
    "QScrollBar::handle:horizontal { min-width: 24px; }"
    "QScrollBar::sub-line:vertical { subcontrol-origin: margin; subcontrol-position: top; height: %1px; }"
    "QScrollBar::add-line:vertical { subcontrol-origin: margin; subcontrol-position: bottom; height: %1px; }"
    "QScrollBar::sub-line:horizontal { subcontrol-origin: margin; subcontrol-position: left; width: %1px; }"
    "QScrollBar::add-line:horizontal { subcontrol-origin: margin; subcontrol-position: right; width: %1px; }"
    "QScrollBar::add-page, QScrollBar::sub-page { background: none; }";
}

/// Creates a slim fading scrollbar of the given orientation; usually made by install().
/// The bar is faint until the list scrolls or the mouse comes over it.
FadingScrollBar::FadingScrollBar(Qt::Orientation orientation, QWidget* parent)
    : QScrollBar(orientation, parent)
{
    setStyleSheet(QString::fromLatin1(kSheet).arg(kExtent));
    setAttribute(Qt::WA_Hover);
    m_anim.setDuration(kAnimMs);
    m_anim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        m_level = v.toReal();
        update();
    });
    m_fadeDelay.setSingleShot(true);
    m_fadeDelay.setInterval(kFadeDelayMs);
    connect(&m_fadeDelay, &QTimer::timeout, this, [this] { if (!m_hover && !isSliderDown()) animateTo(0); });
    connect(this, &QAbstractSlider::valueChanged, this, &FadingScrollBar::flash);
    connect(this, &QAbstractSlider::sliderReleased, this, [this] { if (!m_hover) m_fadeDelay.start(); });
}

/// Gives a scroll area (the details list, the icon views, the preview's text) a vertical and a
/// horizontal FadingScrollBar. Call it once, from the view's constructor. `vertical`, if given, is
/// a derived bar to use as the vertical one (the preview's bar with the find marks); the area takes it over.
/// Example: `FadingScrollBar::install(this);`
void FadingScrollBar::install(QAbstractScrollArea* area, FadingScrollBar* vertical)
{
    area->setVerticalScrollBar(vertical ? vertical : new FadingScrollBar(Qt::Vertical, area));
    area->setHorizontalScrollBar(new FadingScrollBar(Qt::Horizontal, area));
}

/// Animates the state (m_level) from where it is to `target`: 0 faint, 0.5 clear, 1 hovered.
void FadingScrollBar::animateTo(qreal target)
{
    if (qFuzzyCompare(1 + m_level, 1 + target) && m_anim.state() != QAbstractAnimation::Running) return;
    m_anim.stop();
    m_anim.setStartValue(m_level);
    m_anim.setEndValue(target);
    m_anim.start();
}

/// The list scrolled: the bar turns clear and fades back after kFadeDelayMs (it stays while hovered).
void FadingScrollBar::flash()
{
    if (m_hover || !isVisible()) return;
    if (m_level < 0.5) animateTo(0.5);
    m_fadeDelay.start();
}

/// The mouse came over the bar: fully visible, handle at full width.
void FadingScrollBar::enterEvent(QEnterEvent* e)
{
    m_hover = true;
    m_fadeDelay.stop();
    animateTo(1);
    QScrollBar::enterEvent(e);
}

/// The mouse left the bar: thin again at once, faint after a moment (not while the handle is dragged).
void FadingScrollBar::leaveEvent(QEvent* e)
{
    m_hover = false;
    animateTo(0.5);
    if (!isSliderDown()) m_fadeDelay.start();
    QScrollBar::leaveEvent(e);
}

/// Paints the bar: its own faint track with a thin line towards the list, the two arrow buttons as
/// small chevrons and the rounded handle in the middle, where the style places them. Thickness and
/// opacity follow m_level; a pressed or hovered part is darker.
void FadingScrollBar::paintEvent(QPaintEvent*)
{
    QStyleOptionSlider opt;
    initStyleOption(&opt);
    const auto rectOf = [&](QStyle::SubControl sc) {
        return style()->subControlRect(QStyle::CC_ScrollBar, &opt, sc, this);
    };
    const bool vertical = orientation() == Qt::Vertical;
    const qreal wide = qBound<qreal>(0, (m_level - 0.5) * 2, 1);   // 0 thin .. 1 full width
    const qreal opacity = m_level >= 0.5 ? 1.0 : kIdleOpacity + (1 - kIdleOpacity) * m_level * 2;
    const QColor ink = palette().color(QPalette::WindowText);
    const auto inkAlpha = [&](qreal a) { QColor c = ink; c.setAlphaF(qBound<qreal>(0, a, 1)); return c; };

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().color(QPalette::Base));   // the list's own background
    p.fillRect(rect(), inkAlpha(0.03 + 0.04 * wide));      // the track, a bit stronger while hovered
    p.setPen(inkAlpha(0.10));                              // the line between list and bar
    if (!vertical) p.drawLine(QPointF(0, 0.5), QPointF(width(), 0.5));
    else if (isRightToLeft()) p.drawLine(QPointF(width() - 0.5, 0), QPointF(width() - 0.5, height()));
    else p.drawLine(QPointF(0.5, 0), QPointF(0.5, height()));
    if (maximum() <= minimum() || !isEnabled()) return;

    const QPoint mouse = mapFromGlobal(QCursor::pos());
    const bool down = isSliderDown() || (QApplication::mouseButtons() & Qt::LeftButton);
    const auto strength = [&](const QRect& r, qreal base) {   // darker when hovered, darker still when pressed
        if (!m_hover || !r.contains(mouse)) return base;
        return base + (down ? 0.30 : 0.15);
    };

    // the arrow buttons: chevrons pointing away from the handle
    p.setBrush(Qt::NoBrush);
    for (const QStyle::SubControl sc : {QStyle::SC_ScrollBarSubLine, QStyle::SC_ScrollBarAddLine}) {
        const QRectF r = rectOf(sc);
        if (r.isEmpty()) continue;
        const qreal a = 2.5 + wide * 0.5;   // half the chevron's width
        const QPointF c = r.center();
        const bool back = sc == QStyle::SC_ScrollBarSubLine;
        QPointF tip, l, rr;
        if (vertical) {
            const qreal d = back ? -a / 2 : a / 2;
            tip = c + QPointF(0, d); l = c + QPointF(-a, -d); rr = c + QPointF(a, -d);
        } else {
            const qreal d = (back != isRightToLeft()) ? -a / 2 : a / 2;
            tip = c + QPointF(d, 0); l = c + QPointF(-d, -a); rr = c + QPointF(-d, a);
        }
        p.setPen(QPen(inkAlpha(opacity * strength(r.toRect(), 0.45)), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{l, tip, rr});
    }

    // the handle, centred across the bar
    const QRect handle = rectOf(QStyle::SC_ScrollBarSlider);
    if (!handle.isValid()) return;
    const qreal thick = kThin + (kExtent - 4 - kThin) * wide;
    QRectF bar;
    if (vertical) bar = QRectF((width() - thick) / 2, handle.top() + 1, thick, handle.height() - 2);
    else bar = QRectF(handle.left() + 1, (height() - thick) / 2, handle.width() - 2, thick);
    const qreal alpha = isSliderDown() ? 0.70 : strength(handle, 0.40);
    p.setPen(Qt::NoPen);
    p.setBrush(inkAlpha(opacity * alpha));
    p.drawRoundedRect(bar, thick / 2, thick / 2);
}

/// Repaints when the mouse moves over the bar or a button goes down or up, so the part under the
/// mouse (an arrow or the handle) shows hovered or pressed.
bool FadingScrollBar::event(QEvent* e)
{
    switch (e->type()) {
    case QEvent::HoverMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease: update(); break;
    default: break;
    }
    return QScrollBar::event(e);
}
