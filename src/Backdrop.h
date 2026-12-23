// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>

class QColor;
class QPainter;
class QRect;

// Backdrops: a picture behind the file displays and behind the window window (the frame around
// the bars and panes). Preferences > Windows > Backdrops; stored in the "display" section
// ("backdrops": {"fileDisplay": {...}, "window": {...}}). The picture stays put while the list scrolls.
namespace Backdrop {

struct Spec
{
    QString image;                      // picture file; "" = no backdrop
    QString mode = QStringLiteral("fill");   // see modes()
    int opacity = 100;                  // percent (5..100): drawn over the normal background colour
    bool isOn() const { return !image.isEmpty(); }
    bool operator==(const Spec& o) const { return image == o.image && mode == o.mode && opacity == o.opacity; }
    QJsonObject toJson() const;
    static Spec fromJson(const QJsonObject& o, const Spec& fallback);   // invalid values keep the fallback's
};

// "fill" (covers the area, cut to fit), "fit" (the whole picture), "stretch", "center", "tile"
QStringList modes();
QString modeTitle(const QString& mode);

enum Where { FileDisplay, WindowFrame };
void set(Where w, const Spec& s);       // DisplayConfig::applyGlobal
Spec get(Where w);

// Fills `area` with `base`, then the picture over it. Returns false (only `base` drawn) without a
// picture or when the file cannot be read. Scaled pictures are cached.
bool paint(QPainter& p, const QRect& area, const Spec& s, const QColor& base);
bool readable(const QString& image);

}
