// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "IcoReader.h"
#include <QFile>
#include <QImageReader>
#include <QtEndian>
#include <algorithm>

namespace {

quint16 u16(const uchar* p) { return qFromLittleEndian<quint16>(p); }
quint32 u32(const uchar* p) { return qFromLittleEndian<quint32>(p); }
qint32 s32(const uchar* p) { return qFromLittleEndian<qint32>(p); }

// One BITMAPINFOHEADER image of an icon: XOR bitmap (the colours) followed by the 1-bit AND mask.
QImage decodeDib(const uchar* d, qint64 size)
{
    if (size < 40) return {};
    const quint32 hdr = u32(d);
    if (hdr < 40 || hdr > size) return {};
    const int w = s32(d + 4);
    const int h2 = s32(d + 8);          // twice the height: colours and mask
    const int bpp = u16(d + 14);
    const quint32 compression = u32(d + 16);
    if (w <= 0 || w > 1024 || h2 <= 0 || compression != 0) return {};
    const int h = h2 / 2;
    if (h <= 0 || h > 1024) return {};
    int colors = int(u32(d + 32));
    if (bpp <= 8 && colors == 0) colors = 1 << bpp;
    if (bpp > 8) colors = 0;
    const uchar* pal = d + hdr;
    const uchar* px = pal + qint64(colors) * 4;
    const qint64 stride = ((qint64(w) * bpp + 31) / 32) * 4;
    const qint64 maskStride = ((qint64(w) + 31) / 32) * 4;
    const uchar* mask = px + stride * h;
    const uchar* end = d + size;
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) return {};
    if (px > end || px + stride * h > end) return {};
    const bool hasMask = mask + maskStride * h <= end;

    QImage img(w, h, QImage::Format_ARGB32);
    bool anyAlpha = false;
    for (int y = 0; y < h; ++y) {
        const uchar* row = px + stride * (h - 1 - y);   // bottom-up
        QRgb* out = reinterpret_cast<QRgb*>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            QRgb c = 0;
            if (bpp == 32) {
                const uchar* p = row + x * 4;
                c = qRgba(p[2], p[1], p[0], p[3]);
                if (p[3]) anyAlpha = true;
            } else if (bpp == 24) {
                const uchar* p = row + x * 3;
                c = qRgb(p[2], p[1], p[0]);
            } else {
                int idx = 0;
                if (bpp == 8) idx = row[x];
                else if (bpp == 4) idx = (row[x / 2] >> ((x % 2) ? 0 : 4)) & 0x0f;
                else idx = (row[x / 8] >> (7 - x % 8)) & 1;
                if (idx < colors && pal + idx * 4 + 3 < end) {
                    const uchar* p = pal + idx * 4;
                    c = qRgb(p[2], p[1], p[0]);
                }
            }
            out[x] = c;
        }
    }
    // the mask: 1 = transparent. 32-bit images with real alpha ignore it (it is often empty).
    if (hasMask && !(bpp == 32 && anyAlpha)) {
        for (int y = 0; y < h; ++y) {
            const uchar* row = mask + maskStride * (h - 1 - y);
            QRgb* out = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) {
                const bool transparent = (row[x / 8] >> (7 - x % 8)) & 1;
                out[x] = transparent ? 0 : (out[x] | 0xff000000);
            }
        }
    } else if (bpp != 32 || !anyAlpha) {
        for (int y = 0; y < h; ++y) {
            QRgb* out = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < w; ++x) out[x] |= 0xff000000;
        }
    }
    return img;
}

} // namespace

namespace IcoReader {

bool isIco(const QByteArray& head)
{
    if (head.size() < 6) return false;
    const auto* d = reinterpret_cast<const uchar*>(head.constData());
    const quint16 type = u16(d + 2);
    return u16(d) == 0 && (type == 1 || type == 2) && u16(d + 4) > 0;
}

QList<QImage> fromData(const QByteArray& data)
{
    QList<QImage> out;
    if (!isIco(data)) return out;
    const auto* d = reinterpret_cast<const uchar*>(data.constData());
    const qint64 size = data.size();
    const int count = qMin<int>(u16(d + 4), 64);
    for (int i = 0; i < count; ++i) {
        const qint64 e = 6 + qint64(i) * 16;
        if (e + 16 > size) break;
        const qint64 len = u32(d + e + 8);
        const qint64 off = u32(d + e + 12);
        if (off <= 0 || len <= 0 || off + len > size) continue;
        const QByteArray part = data.mid(off, len);
        QImage img;
        if (part.startsWith("\x89PNG")) img.loadFromData(part, "PNG");
        else img = decodeDib(reinterpret_cast<const uchar*>(part.constData()), part.size());
        if (!img.isNull()) out << img;
    }
    std::stable_sort(out.begin(), out.end(), [](const QImage& a, const QImage& b) { return a.width() > b.width(); });
    return out;
}

QList<QImage> read(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 32 * 1024 * 1024) return {};
    return fromData(f.readAll());
}

QImage readImage(const QString& path, int wantSize)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const bool ico = isIco(f.peek(6));
    f.close();
    if (ico) {
        const QList<QImage> all = read(path);
        if (all.isEmpty()) return {};
        if (wantSize <= 0) return all.first();
        QImage best = all.first();
        for (const QImage& i : all)   // the smallest that is at least as big, else the biggest
            if (i.width() >= wantSize && i.width() < best.width()) best = i;
        return best;
    }
    QImageReader r(path);
    r.setAutoTransform(true);
    return r.read();
}

} // namespace IcoReader
