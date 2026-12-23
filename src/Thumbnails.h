// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QCache>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QThreadPool>
#include <functional>

// Previews for the thumbnails view, made on worker threads and cached in memory.
//   Windows: the shell's thumbnail (the one Explorer shows: photos, videos, PDFs, ...).
//   Linux:   the freedesktop thumbnail cache (~/.cache/thumbnails, filled by other file managers,
//            so videos and documents seen there have one), else the image itself scaled down.
// Remote files get no preview (their icon is shown).
class Thumbnailer : public QObject
{
    Q_OBJECT
public:
    explicit Thumbnailer(QObject* parent = nullptr);
    ~Thumbnailer() override;

    // The preview of `path` if it is ready; otherwise null, and it is made in the background
    // (ready() follows). `stamp` is the file's modification time + size: a changed file gets a new one.
    QImage get(const QString& path, const QString& stamp, int size);
    bool isPending() const { return !m_pending.isEmpty(); }
    void clearQueue();   // folder changed: previews nobody looks at any more are dropped

    // The shape of `path`'s picture, width / height, for the Rows layout; 0 = not known (yet). Pictures:
    // read from the file's header in the background (fast, before the previews; EXIF rotation counted),
    // then aspectReady(). Other files (videos, PDFs): known once their preview was made.
    qreal aspect(const QString& path, const QString& stamp);
    static QSize imageSize(const QString& path);   // as shown: rotated by its EXIF orientation

    // Tests / other platforms: replace the way previews are made (runs on a worker thread).
    using Maker = std::function<QImage(const QString& path, int size)>;
    void setMaker(Maker m) { m_maker = std::move(m); }
    static QImage makeDefault(const QString& path, int size);
    static bool isImageFile(const QString& path);

signals:
    void ready(const QString& path);
    void aspectReady(const QString& path);   // aspect() of `path` is known now

private:
    // exact: from the file's header; a preview's shape is rounded and gives way to the header's
    void learnAspect(const QString& key, const QString& path, QSize size, bool exact);
    QHash<QString, qreal> m_aspects;         // path|stamp -> width / height
    QSet<QString> m_aspectExact;             // keys whose shape came from the header
    QSet<QString> m_aspectPending;
    QCache<QString, QImage> m_cache{120 * 1024};   // cost = KB
    QSet<QString> m_pending;
    QSet<QString> m_failed;
    QThreadPool m_pool;
    Maker m_maker;
    int m_seq = 0;
};
