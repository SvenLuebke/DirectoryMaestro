// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ButtonStyle.h"

#include <QApplication>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QStyleFactory>
#include <QStyleHints>
#include <QStyleOptionButton>
#include <QToolBar>

namespace {
int g_radius = 0;
int g_tipDelay = -1;   // -1: as the style has it
QIcon g_grip;          // null: the style draws the toolbars' handle
QPointer<RoundButtonStyle> g_style;
QString g_scheme = QStringLiteral("system");
QString g_baseStyle;   // the style the program started with ("windowsvista", "windows11", "fusion", ...)

void ensureStyle()
{
    if (g_style || !qApp) return;
    // over the style in use (a fresh copy of it: the proxy takes ownership of its base)
    QStyle* base = QStyleFactory::create(QApplication::style()->name());
    g_style = new RoundButtonStyle(base);
    QApplication::setStyle(g_style);
}

/// The style for the palette in use: Windows 10's "windowsvista" draws only light, so a dark palette gets
/// "fusion" instead, and the style the program started with when it is light again. The proxy (rounded
/// buttons, tooltip delay, toolbar grip) goes over the new style when one was in use.
/// Called by setColorScheme and whenever the system's light or dark changes.
void fitStyle()
{
    if (!qApp) return;
    // the name of the style itself, under the proxy when there is one
    const auto current = [] { return g_style && g_style->baseStyle() ? g_style->baseStyle()->name() : QApplication::style()->name(); };
    if (g_baseStyle.isEmpty()) g_baseStyle = current();
    const QString want = ButtonStyle::isDark() && g_baseStyle.compare(QLatin1String("windowsvista"), Qt::CaseInsensitive) == 0
                             ? QStringLiteral("fusion") : g_baseStyle;
    static int lastDark = -1;   // a style made in light keeps some light colours: made again on a change
    const int dark = ButtonStyle::isDark() ? 1 : 0;
    if (current().compare(want, Qt::CaseInsensitive) == 0 && (lastDark < 0 || lastDark == dark)) { lastDark = dark; return; }
    lastDark = dark;
    const bool proxied = g_style;
    QApplication::setStyle(want);   // deletes the proxy, if any
    if (proxied) ensureStyle();
}

QColor mix(const QColor& a, const QColor& b, qreal t)
{
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
}
}

namespace ButtonStyle {

void setRadius(int px)
{
    px = qBound(0, px, kMaxRadius);
    if (px == g_radius && (g_style || px == 0)) return;
    g_radius = px;
    if (px > 0) ensureStyle();
    for (QWidget* w : QApplication::allWidgets())
        if (qobject_cast<QPushButton*>(w)) w->update();
}

int radius() { return g_radius; }

/// The choices of setColorScheme, as stored in the configuration (`display.appearance.colorScheme`).
QStringList colorSchemes() { return {QStringLiteral("system"), QStringLiteral("light"), QStringLiteral("dark")}; }

/// Whether this Qt can set light or dark itself (Qt 6.8 and newer); before that the system decides
/// and Preferences shows the choice greyed out.
bool colorSchemeSupported() { return QT_VERSION >= QT_VERSION_CHECK(6, 8, 0); }

/// Light or dark for the whole program: "system" follows the system (also when it changes), "light" and
/// "dark" hold whatever the system does. Anything else counts as "system". Qt changes the palette, the
/// title bars and the style's drawing; parts that pick their colours from the palette follow by themselves.
/// Called by DisplayConfig::applyGlobal. Example: ButtonStyle::setColorScheme("dark")
void setColorScheme(const QString& scheme)
{
    g_scheme = colorSchemes().contains(scheme) ? scheme : QStringLiteral("system");
    if (!qApp) return;
    static bool watching = false;
    if (!watching) {   // the system's own change, and the palette Qt sets after a request
        QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, qApp, [] { fitStyle(); });
        watching = true;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QGuiApplication::styleHints()->setColorScheme(g_scheme == QLatin1String("dark")    ? Qt::ColorScheme::Dark
                                                  : g_scheme == QLatin1String("light") ? Qt::ColorScheme::Light
                                                                                       : Qt::ColorScheme::Unknown);
#endif
    fitStyle();
}

/// The scheme set by setColorScheme ("system" until then).
QString colorScheme() { return g_scheme; }

/// Whether the palette in use is dark: its window colour is darker than middle grey. For colours that
/// cannot come from the palette (a red "not found" field, the code colours of the preview).
bool isDark() { return QApplication::palette().color(QPalette::Window).lightness() < 128; }

void setToolTipDelay(int ms)
{
    ms = qBound(0, ms, 5000);
    if (ms == kDefaultToolTipDelay && !g_style) { g_tipDelay = -1; return; }   // nothing to change
    g_tipDelay = ms;
    ensureStyle();
}

int toolTipDelay() { return g_tipDelay < 0 ? kDefaultToolTipDelay : g_tipDelay; }

/// Sets the picture of the toolbars' drag handle: the icon theme's "builtin-toolbar-grip" (two blue dots
/// in the theme "Maestro"); a null icon leaves the handle to the style. Installs the proxy style when a
/// picture is set and repaints every toolbar. Called by DisplayConfig::applyGlobal after the icon theme.
void setToolbarGrip(const QIcon& grip)
{
    if (grip.cacheKey() == g_grip.cacheKey()) return;
    g_grip = grip;
    if (!grip.isNull()) ensureStyle();
    for (QWidget* w : QApplication::allWidgets())
        if (qobject_cast<QToolBar*>(w)) w->update();
}

} // namespace ButtonStyle

int RoundButtonStyle::styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                                QStyleHintReturn* returnData) const
{
    if (hint == SH_ToolTip_WakeUpDelay && g_tipDelay >= 0) return g_tipDelay;
    return QProxyStyle::styleHint(hint, option, widget, returnData);
}

int RoundButtonStyle::radiusFor(const QWidget* widget)
{
    if (widget) {
        const QVariant own = widget->property("maestroButtonRadius");
        if (own.isValid()) return own.toInt();
    }
    return g_radius;
}

void RoundButtonStyle::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                                   const QWidget* widget) const
{
    const auto* btn = qstyleoption_cast<const QStyleOptionButton*>(option);
    const int r = radiusFor(widget);
    if (element != CE_PushButtonBevel || !btn || r <= 0 || btn->features.testFlag(QStyleOptionButton::Flat)) {
        QProxyStyle::drawControl(element, option, painter, widget);
        return;
    }
    const QPalette& pal = option->palette;
    const bool enabled = option->state & State_Enabled;
    // the accent of the active palette: on Windows the inactive Highlight is the window's background (for the
    // selection of inactive lists), and the default button of an inactive window would lose its frame
    const QColor accent = pal.color(QPalette::Active, QPalette::Highlight);
    QColor face = pal.color(QPalette::Button);
    if (enabled && (option->state & (State_Sunken | State_On))) face = mix(face, accent, 0.28);
    else if (enabled && (option->state & State_MouseOver)) face = mix(face, accent, 0.12);
    QColor border = mix(pal.color(QPalette::Mid), pal.color(QPalette::Shadow), 0.2);
    const bool marked = enabled && (btn->features.testFlag(QStyleOptionButton::DefaultButton) || (option->state & State_HasFocus));
    if (marked) border = accent;
    else if (!enabled) border = mix(border, face, 0.5);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const qreal w = marked ? 1.6 : 1.0;
    const QRectF rect = QRectF(option->rect).adjusted(1 + w / 2, 1 + w / 2, -1 - w / 2, -1 - w / 2);
    const qreal radius = qMin<qreal>(r, rect.height() / 2);
    painter->setPen(QPen(border, w));
    painter->setBrush(face);
    painter->drawRoundedRect(rect, radius, radius);
    painter->restore();

    if (btn->features.testFlag(QStyleOptionButton::HasMenu)) {   // the drop-down arrow
        const int ind = proxy()->pixelMetric(PM_MenuButtonIndicator, btn, widget);
        QStyleOption arrow = *option;
        arrow.rect = visualRect(btn->direction, btn->rect,
                                QRect(btn->rect.right() - ind - 4, btn->rect.top(), ind, btn->rect.height()));
        proxy()->drawPrimitive(PE_IndicatorArrowDown, &arrow, painter, widget);
    }
}

void RoundButtonStyle::drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                                     const QWidget* widget) const
{
    if (element == PE_IndicatorToolBarHandle && !g_grip.isNull()) {   // the theme's picture, upright, centred
        // the picture is half as wide as high (8 x 16); on a vertical toolbar it is turned on its side
        const bool across = option->state & State_Horizontal;   // a horizontal bar: the handle is a vertical strip
        const QRect r = option->rect;
        const int len = qMax(6, qMin(16, (across ? r.height() : r.width()) - 4));
        QRect pic(0, 0, len / 2, len);
        pic.moveCenter(QPoint(0, 0));
        painter->save();
        painter->translate(QRectF(r).center());
        if (!across) painter->rotate(90);
        g_grip.paint(painter, pic);
        painter->restore();
        return;
    }
    // a rounded button shows its focus with its border: no extra focus frame around the text
    if (element == PE_FrameFocusRect && qobject_cast<const QPushButton*>(widget) && radiusFor(widget) > 0
        && !static_cast<const QPushButton*>(widget)->isFlat())
        return;
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}
