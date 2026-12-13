#include "ArchiveMime.h"
#include "Archive.h"

#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QUuid>

const char* const ArchiveMimeData::kFormat = "application/x-dirmaestro-archive-paths";

static const QString kUriList = QStringLiteral("text/uri-list");

QString ArchiveMimeData::tempRoot()
{
    return QDir::tempPath() + QStringLiteral("/dirmaestro-drag");
}

static void pruneOld()
{
    const QDateTime limit = QDateTime::currentDateTime().addDays(-1);
    QDir root(ArchiveMimeData::tempRoot());
    for (const QFileInfo& fi : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
        if (fi.lastModified() < limit) QDir(fi.absoluteFilePath()).removeRecursively();
}

ArchiveMimeData::ArchiveMimeData(const QStringList& paths) : m_paths(paths)
{
    pruneOld();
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
    const QString dir = tempRoot() + '/' + QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!QDir().mkpath(dir)) {
        m_errors << QStringLiteral("cannot create %1").arg(QDir::toNativeSeparators(dir));
        return m_urls;
    }
    const bool gui = qobject_cast<QApplication*>(QCoreApplication::instance()) != nullptr;
    if (gui) QApplication::setOverrideCursor(Qt::WaitCursor);
    for (const QString& p : m_paths) {
        QString archive, inner;
        if (!Archive::split(p, &archive, &inner)) { m_errors << p; continue; }
        QList<Archive::Item> items;
        QString err;
        if (!Archive::items(archive, inner, &items, &err)) { m_errors << err; continue; }
        QString base = inner;
        while (base.endsWith('/')) base.chop(1);
        while (base.startsWith('/')) base.remove(0, 1);
        const QString top = dir + '/' + Vfs::fileName(p);
        QHash<int, QString> targets;
        for (const Archive::Item& it : std::as_const(items)) {
            const QString target = top + it.path.mid(base.size());
            if (it.isDir) QDir().mkpath(target);
            else if (it.index >= 0) targets.insert(it.index, target);
        }
        if (!targets.isEmpty()) m_errors += Archive::extract(archive, targets, [](qint64) { return true; });
        if (QFileInfo::exists(top)) m_urls << QUrl::fromLocalFile(top);
    }
    if (gui) QApplication::restoreOverrideCursor();
    return m_urls;
}
