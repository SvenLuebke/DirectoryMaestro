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

QImage Thumbnailer::get(const QString& path, const QString& stamp, int size)
{
    const QString key = path + '|' + stamp + '|' + QString::number(size);
    if (const QImage* img = m_cache.object(key)) return *img;
    if (m_failed.contains(key) || m_pending.contains(key)) return {};
    m_pending.insert(key);
    QPointer<Thumbnailer> self(this);
    Maker maker = m_maker;
    // Rows painted last are the ones on screen now: they go first.
    m_pool.start([self, maker, path, key, size] {
        const QImage img = maker(path, size);
        QMetaObject::invokeMethod(self.data(), [self, path, key, img] {
            if (!self) return;
            self->m_pending.remove(key);
            if (img.isNull()) self->m_failed.insert(key);
            else self->m_cache.insert(key, new QImage(img), qMax<qsizetype>(1, img.sizeInBytes() / 1024));
            emit self->ready(path);
        }, Qt::QueuedConnection);
    }, ++m_seq);
    return {};
}
