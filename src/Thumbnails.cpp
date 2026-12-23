// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "IcoReader.h"
#include "Thumbnails.h"
#include "Sftp.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QPointer>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <limits>
#ifdef Q_OS_WIN
#include "ShellIcon.h"
#include <windows.h>
#endif

Thumbnailer::Thumbnailer(QObject* parent)
    : QObject(parent), m_maker(&Thumbnailer::makeDefault)
{
    m_pool.setMaxThreadCount(qBound(2, QThread::idealThreadCount() / 2, 4));
    m_pool.setExpiryTimeout(-1);
}

Thumbnailer::~Thumbnailer()
{
    m_pool.clear();
    m_pool.waitForDone();
}

void Thumbnailer::clearQueue()
{
    m_pool.clear();       // not started yet: dropped
    m_pending.clear();    // running ones still arrive and are cached
    m_aspectPending.clear();   // shapes too: asked again when needed
}

bool Thumbnailer::isImageFile(const QString& path)
{
    static const QSet<QString> formats = [] {
        QSet<QString> s;
        for (const QByteArray& f : QImageReader::supportedImageFormats()) s.insert(QString::fromLatin1(f).toLower());
        s.insert(QStringLiteral("jpg"));
        s.insert(QStringLiteral("ico"));   // IcoReader, also without the qico plugin
        s.insert(QStringLiteral("cur"));
        return s;
    }();
    const int dot = path.lastIndexOf('.');
    return dot > 0 && formats.contains(path.mid(dot + 1).toLower());
}

static QImage scaled(QImage img, int size)
{
    if (img.isNull()) return img;
    if (img.width() > size || img.height() > size)
        img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return img;
}

#ifndef Q_OS_WIN
// freedesktop.org thumbnail spec: ~/.cache/thumbnails/<size>/<md5 of file URI>.png, valid while
// its Thumb::MTime matches the file.
static QImage fromThumbnailCache(const QString& path, int size)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/thumbnails/");
    const QByteArray uri = QUrl::fromLocalFile(path).toEncoded();
    const QString name = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex()) + QStringLiteral(".png");
    const qint64 mtime = QFileInfo(path).lastModified().toSecsSinceEpoch();
    const QStringList dirs = size > 256 ? QStringList{"xx-large", "x-large", "large", "normal"}
                           : size > 128 ? QStringList{"large", "x-large", "xx-large", "normal"}
                                        : QStringList{"normal", "large", "x-large", "xx-large"};
    for (const QString& d : dirs) {
        QImageReader r(base + d + '/' + name);
        if (!r.canRead()) continue;
        const QString m = r.text(QStringLiteral("Thumb::MTime"));
        if (!m.isEmpty() && m.toLongLong() != mtime) continue;   // stale
        const QImage img = r.read();
        if (!img.isNull()) return scaled(img, size);
    }
    return {};
}
#endif

QImage Thumbnailer::makeDefault(const QString& path, int size)
{
    if (Remote::isRemote(path)) return {};
#ifdef Q_OS_WIN
    if (void* h = ShellIcon::thumbnail(QDir::toNativeSeparators(path).toStdWString(), size)) {
        QImage img = QImage::fromHBITMAP(static_cast<HBITMAP>(h));
        ShellIcon::destroyBitmap(h);
        if (!img.isNull()) return scaled(img, size);
    }
#else
    const QImage cached = fromThumbnailCache(path, size);
    if (!cached.isNull()) return cached;
#endif
    if (!isImageFile(path)) return {};
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == QLatin1String("ico") || ext == QLatin1String("cur")) return scaled(IcoReader::readImage(path, size), size);
    QImageReader r(path);
    r.setAutoTransform(true);   // photos taken upright
    const QSize full = r.size();
    if (full.isValid() && (full.width() > size || full.height() > size)) {
        // JPEG (and some others) decode at the smaller size directly: much faster for big photos
        r.setScaledSize(full.scaled(size, size, Qt::KeepAspectRatio));
    }
    return scaled(r.read(), size);
}

QSize Thumbnailer::imageSize(const QString& path)
{
    QImageReader r(path);
    r.setAutoTransform(true);
    QSize s = r.size();   // the header only, nothing is decoded
    if (s.isValid() && (r.transformation() & QImageIOHandler::TransformationRotate90)) s.transpose();
    if (!s.isValid() && path.endsWith(QLatin1String(".ico"), Qt::CaseInsensitive)) s = QSize(1, 1);
    return s;
}

void Thumbnailer::learnAspect(const QString& key, const QString& path, QSize size, bool exact)
{
    if (exact) m_aspectPending.remove(key);
    if (size.isEmpty()) {   // unreadable (inside an archive, broken): not asked again; a preview may still tell
        if (exact) m_aspectExact.insert(key);   // the header was read: a preview's shape stays, not asked again
        if (!m_aspects.contains(key)) m_aspects.insert(key, 0);
        return;
    }
    // a picture's preview may come before its header (both are read at once): rounded (600 x 400 as
    // 256 x 170), so the header's shape replaces it; the header's is never replaced
    const qreal had = m_aspects.value(key, 0);
    if ((m_aspectExact.contains(key) || !exact) && had > 0) return;
    const qreal a = qreal(size.width()) / size.height();
    if (exact) m_aspectExact.insert(key);
    if (had == a) return;
    m_aspects.insert(key, a);
    emit aspectReady(path);
}

qreal Thumbnailer::aspect(const QString& path, const QString& stamp)
{
    if (stamp.isEmpty()) return 0;
    const QString key = path + '|' + stamp;
    const auto it = m_aspects.constFind(key);
    const qreal known = it != m_aspects.constEnd() ? *it : 0;
    // known from the header, or still being read: done. Known only from a preview (it came first): the
    // header is read once still, its exact shape replaces the rounded one
    if (m_aspectExact.contains(key) || m_aspectPending.contains(key)) return known;
    if (!isImageFile(path) || Remote::isRemote(path)) return known;
    if (it != m_aspects.constEnd() && known == 0) return 0;   // unreadable: not asked again
    m_aspectPending.insert(key);
    QPointer<Thumbnailer> self(this);
    // before every preview: reading a header is quick, and the layout settles before pictures arrive
    m_pool.start([self, path, key] {
        const QSize s = imageSize(path);
        QMetaObject::invokeMethod(self.data(), [self, path, key, s] {
            if (self) self->learnAspect(key, path, s, true);
        }, Qt::QueuedConnection);
    }, std::numeric_limits<int>::max() / 2);
    return known;
}

QImage Thumbnailer::get(const QString& path, const QString& stamp, int size)
{
    const QString key = path + '|' + stamp + '|' + QString::number(size);
    const QString aspectKey = path + '|' + stamp;
    if (const QImage* img = m_cache.object(key)) return *img;
    if (m_failed.contains(key) || m_pending.contains(key)) return {};
    m_pending.insert(key);
    QPointer<Thumbnailer> self(this);
    Maker maker = m_maker;
    // Rows painted last are the ones on screen now: they go first.
    m_pool.start([self, maker, path, key, aspectKey, size] {
        const QImage img = maker(path, size);
        QMetaObject::invokeMethod(self.data(), [self, path, key, aspectKey, img] {
            if (!self) return;
            self->m_pending.remove(key);
            if (img.isNull()) self->m_failed.insert(key);
            else self->m_cache.insert(key, new QImage(img), qMax<qsizetype>(1, img.sizeInBytes() / 1024));
            emit self->ready(path);
            // videos, PDFs, ...: the preview tells the shape (pictures know it from their header already)
            if (!img.isNull()) self->learnAspect(aspectKey, path, img.size(), false);
        }, Qt::QueuedConnection);
    }, ++m_seq);
    return {};
}
