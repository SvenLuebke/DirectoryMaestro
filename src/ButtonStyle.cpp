#include "ButtonStyle.h"

#include <QApplication>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QStyleFactory>
#include <QStyleOptionButton>

namespace {
int g_radius = 0;
int g_tipDelay = -1;   // -1: as the style has it
QPointer<RoundButtonStyle> g_style;

void ensureStyle()
{
    if (g_style || !qApp) return;
    // over the style in use (a fresh copy of it: the proxy takes ownership of its base)
    QStyle* base = QStyleFactory::create(QApplication::style()->name());
    g_style = new RoundButtonStyle(base);
    QApplication::setStyle(g_style);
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

void setToolTipDelay(int ms)
{
    ms = qBound(0, ms, 5000);
    if (ms == kDefaultToolTipDelay && !g_style) { g_tipDelay = -1; return; }   // nothing to change
    g_tipDelay = ms;
    ensureStyle();
}

int toolTipDelay() { return g_tipDelay < 0 ? kDefaultToolTipDelay : g_tipDelay; }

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
    const QColor accent = pal.color(QPalette::Highlight);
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
    // a rounded button shows its focus with its border: no extra focus frame around the text
    if (element == PE_FrameFocusRect && qobject_cast<const QPushButton*>(widget) && radiusFor(widget) > 0
        && !static_cast<const QPushButton*>(widget)->isFlat())
        return;
    QProxyStyle::drawPrimitive(element, option, painter, widget);
}
