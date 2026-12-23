// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QIcon>
#include <QProxyStyle>

// Push buttons (OK, Cancel, Apply, Find, ...) with rounded corners: a proxy over the style in use
// that draws their background itself, in the palette's colours (hover, pressed and the default
// button tinted with the highlight colour). Preferences > General > Appearance sets the radius;
// 0 leaves the buttons to the style. A button with the property "maestroButtonRadius" uses that
// radius instead (the preview there).
namespace ButtonStyle {
void setRadius(int px);   // installs the proxy style on first use; repaints every window
int radius();
// ms until a tooltip shows; kDefaultToolTipDelay leaves it to the style (installs the proxy style otherwise)
void setToolTipDelay(int ms);
int toolTipDelay();
// the toolbars' drag handle drawn as this picture (the icon theme's "builtin-toolbar-grip"); null: the style's own
void setToolbarGrip(const QIcon& grip);
// Light or dark (Preferences > General > Appearance): "system", "light" or "dark"
void setColorScheme(const QString& scheme);
QString colorScheme();
QStringList colorSchemes();
bool colorSchemeSupported();   // false before Qt 6.8: the system decides
bool isDark();                 // the palette in use is a dark one
constexpr int kDefaultToolTipDelay = 700;
constexpr int kDefaultRadius = 6;
constexpr int kMaxRadius = 14;
}

class RoundButtonStyle : public QProxyStyle
{
    Q_OBJECT
public:
    using QProxyStyle::QProxyStyle;
    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget = nullptr) const override;
    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget = nullptr) const override;
    int styleHint(StyleHint hint, const QStyleOption* option = nullptr, const QWidget* widget = nullptr,
                  QStyleHintReturn* returnData = nullptr) const override;   // the tooltip delay
    static int radiusFor(const QWidget* widget);
};
