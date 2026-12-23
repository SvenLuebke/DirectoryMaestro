// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ArchiveMime.h"
#include "Archive.h"

#include <QApplication>
#include <QCursor>

const char* const ArchiveMimeData::kFormat = "application/x-dirmaestro-archive-paths";

static const QString kUriList = QStringLiteral("text/uri-list");

ArchiveMimeData::ArchiveMimeData(const QStringList& paths) : m_paths(paths)
{
}

ArchiveMimeData::~ArchiveMimeData() = default;

QStringList ArchiveMimeData::formats() const
{
    return {QString::fromLatin1(kFormat), kUriList};
}

bool ArchiveMimeData::hasFormat(const QString& mimeType) const
{
    return formats().contains(mimeType);
}

QStringList ArchiveMimeData::pathsIn(const QMimeData* mime)
{
    if (!mime) return {};
    if (auto* own = qobject_cast<const ArchiveMimeData*>(mime)) return own->archivePaths();
    const QString f = QString::fromLatin1(kFormat);
    if (!mime->hasFormat(f)) return {};
    QStringList out;
    for (const QString& p : QString::fromUtf8(mime->data(f)).split('\n', Qt::SkipEmptyParts))
        if (Archive::isInside(p)) out << p;   // only paths inside archives: nothing else is trusted from here
    return out;
}

QVariant ArchiveMimeData::retrieveData(const QString& mimeType, QMetaType type) const
{
    if (mimeType == QLatin1String(kFormat))
        return m_paths.join('\n').toUtf8();
    if (mimeType != kUriList) return {};
    const QList<QUrl> urls = extractedUrls();
    if (type.id() == QMetaType::QByteArray || type.id() == QMetaType::QString) {
        QByteArray b;
        for (const QUrl& u : urls) b += u.toEncoded() + "\r\n";
        return type.id() == QMetaType::QString ? QVariant(QString::fromUtf8(b)) : QVariant(b);
    }
    QVariantList l;
    for (const QUrl& u : urls) l << u;
    return l;
}

QList<QUrl> ArchiveMimeData::extractedUrls() const
{
    if (m_done) return m_urls;
    m_done = true;   // once per drag, even when it fails
    const bool gui = qobject_cast<QApplication*>(QCoreApplication::instance()) != nullptr;
    if (gui) QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString& local : Archive::unpack(m_paths, nullptr, &m_errors))
        if (!local.isEmpty()) m_urls << QUrl::fromLocalFile(local);
    if (gui) QApplication::restoreOverrideCursor();
    return m_urls;
}
