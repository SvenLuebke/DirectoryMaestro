// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Backdrop.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QImageReader>
#include <QPainter>
#include <QPixmap>

namespace Backdrop {

static Spec g_specs[2];

// A few pictures, original and scaled (QPixmapCache's 10 MB would not even hold one photo)
namespace {
struct Cache
{
    QList<QPair<QString, QPixmap>> entries;   // most recent first
    bool find(const QString& key, QPixmap* out)
    {
        for (int i = 0; i < entries.size(); ++i)
            if (entries[i].first == key) {
                entries.move(i, 0);
                *out = entries.first().second;
                return true;
            }
        return false;
    }
    void insert(const QString& key, const QPixmap& pm)
    {
        entries.prepend({key, pm});
        while (entries.size() > 8) entries.removeLast();
    }
};
Cache& cache()
{
    static Cache c;
    return c;
}
}

QJsonObject Spec::toJson() const
{
    return QJsonObject{{"image", image}, {"mode", mode}, {"opacity", opacity}};
}

Spec Spec::fromJson(const QJsonObject& o, const Spec& fallback)
{
    Spec s = fallback;
    s.image = o.value("image").toString(fallback.image).trimmed();
    if (modes().contains(o.value("mode").toString())) s.mode = o.value("mode").toString();
    if (o.value("opacity").isDouble()) s.opacity = qBound(5, o.value("opacity").toInt(), 100);
    return s;
}

QStringList modes() { return {"fill", "fit", "stretch", "center", "tile"}; }

QString modeTitle(const QString& mode)
{
    if (mode == QLatin1String("fit")) return QCoreApplication::translate("Backdrop", "Fit (whole picture)");
    if (mode == QLatin1String("stretch")) return QCoreApplication::translate("Backdrop", "Stretch");
    if (mode == QLatin1String("center")) return QCoreApplication::translate("Backdrop", "Center");
    if (mode == QLatin1String("tile")) return QCoreApplication::translate("Backdrop", "Tile");
    return QCoreApplication::translate("Backdrop", "Fill (cut to fit)");
}

void set(Where w, const Spec& s) { g_specs[w] = s; }
Spec get(Where w) { return g_specs[w]; }

// The picture as read from the file; the key changes when the file does, so an edited picture is read again
static bool original(const QString& image, QPixmap* out, QString* key)
{
    const QFileInfo fi(image);
    if (!fi.isFile()) return false;
    *key = QStringLiteral("dirmaestro-backdrop|%1|%2|%3").arg(fi.absoluteFilePath()).arg(fi.size())
               .arg(fi.lastModified().toMSecsSinceEpoch());
    if (cache().find(*key, out)) return true;
    QImageReader r(image);
    r.setAutoTransform(true);
    const QImage img = r.read();
    if (img.isNull()) return false;
    *out = QPixmap::fromImage(img);
    cache().insert(*key, *out);
    return true;
}

bool readable(const QString& image)
{
    QPixmap pm;
    QString key;
    return original(image, &pm, &key);
}

bool paint(QPainter& p, const QRect& area, const Spec& s, const QColor& base)
{
    p.fillRect(area, base);
    QPixmap pm;
    QString key;
    if (!s.isOn() || area.isEmpty() || !original(s.image, &pm, &key)) return false;
    p.save();
    p.setOpacity(s.opacity / 100.0);
    if (s.mode == QLatin1String("tile")) {
        p.drawTiledPixmap(area, pm);
    } else if (s.mode == QLatin1String("center")) {
        p.drawPixmap(area.center() - QPoint(pm.width() / 2, pm.height() / 2), pm);
    } else {
        // fill / fit / stretch: scaled once per size (in device pixels, so it stays sharp)
        const qreal dpr = p.device() ? p.device()->devicePixelRatioF() : 1.0;
        const QSize target = (QSizeF(area.size()) * dpr).toSize();
        const Qt::AspectRatioMode aspect = s.mode == QLatin1String("stretch") ? Qt::IgnoreAspectRatio
                                         : s.mode == QLatin1String("fit") ? Qt::KeepAspectRatio
                                                                          : Qt::KeepAspectRatioByExpanding;
        const QString scaledKey = key + QStringLiteral("|%1|%2x%3").arg(s.mode).arg(target.width()).arg(target.height());
        QPixmap scaled;
        if (!cache().find(scaledKey, &scaled)) {
            scaled = pm.scaled(target, aspect, Qt::SmoothTransformation);
            cache().insert(scaledKey, scaled);
        }
        scaled.setDevicePixelRatio(dpr);
        const QSizeF shown = QSizeF(scaled.size()) / dpr;
        const QPointF at(area.x() + (area.width() - shown.width()) / 2, area.y() + (area.height() - shown.height()) / 2);
        p.setClipRect(area, Qt::IntersectClip);   // "fill" is larger than the area: the rest is cut off
        p.drawPixmap(at, scaled);
    }
    p.restore();
    return true;
}

}
