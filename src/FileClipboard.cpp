// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FileClipboard.h"
#include "Archive.h"
#include "ArchiveMime.h"
#include "FileView.h"
#include "Sftp.h"

#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QMimeData>
#include <QSet>
#include <QUrl>
#include <QtEndian>

namespace FileClipboard {

static const QString kDropEffect = QStringLiteral("application/x-qt-windows-mime;value=\"Preferred DropEffect\"");
static const QString kGnome = QStringLiteral("x-special/gnome-copied-files");
static const QString kKde = QStringLiteral("application/x-kde-cutselection");
static constexpr quint32 kEffectCopy = 1, kEffectMove = 2;

static QUrl urlOf(const QString& path)
{
    if (!Remote::isRemote(path)) return QUrl::fromLocalFile(path);
    const Remote::Location l = Remote::Location::parse(path);
    QUrl u;
    u.setScheme(QStringLiteral("sftp"));
    u.setHost(l.host);
    if (!l.user.isEmpty()) u.setUserName(l.user);
    if (l.port > 0) u.setPort(l.port);
    u.setPath(l.path);
    return u;
}

QMimeData* makeMime(const QStringList& paths, bool cut)
{
    bool inArchive = !paths.isEmpty();
    for (const QString& p : paths) inArchive = inArchive && Archive::isInside(p) && !QFileInfo(p).isFile();
    if (inArchive) return new ArchiveMimeData(paths);   // a copy; unpacked when pasted elsewhere

    auto* m = new QMimeData;
    QList<QUrl> urls;
    QStringList shown;
    QByteArray gnome = cut ? "cut" : "copy";
    for (const QString& p : paths) {
        const QUrl u = urlOf(p);
        urls << u;
        shown << (Remote::isRemote(p) ? p : QDir::toNativeSeparators(p));
        gnome += '\n' + u.toEncoded();
    }
    m->setUrls(urls);
    m->setText(shown.join('\n'));
    QByteArray effect(4, '\0');
    qToLittleEndian<quint32>(cut ? kEffectMove : kEffectCopy, effect.data());
    m->setData(kDropEffect, effect);
    m->setData(kGnome, gnome);
    if (cut) m->setData(kKde, "1");
    return m;
}

static QSet<QString> g_cut;

static QString cutKey(const QString& path)
{
    return Remote::isRemote(path) ? path : QDir::cleanPath(QDir::fromNativeSeparators(path));
}

static void setCut(const QStringList& paths)
{
    QSet<QString> now;
    for (const QString& p : paths) now.insert(cutKey(p));
    if (now == g_cut) return;
    g_cut = now;
    emit Notifier::instance()->cutChanged();
}

Notifier* Notifier::instance()
{
    static Notifier* n = [] {
        auto* o = new Notifier;
        // whatever lands on the clipboard (from us or from Explorer / another file manager) decides
        QObject::connect(QApplication::clipboard(), &QClipboard::dataChanged, o, [] {
            const Content c = current();
            setCut(c.cut ? c.paths : QStringList());
        });
        return o;
    }();
    return n;
}

bool isCut(const QString& path) { return !g_cut.isEmpty() && g_cut.contains(cutKey(path)); }
QStringList cutPaths() { return QStringList(g_cut.cbegin(), g_cut.cend()); }

void put(const QStringList& paths, bool cut)
{
    Notifier::instance();   // listens from now on
    QApplication::clipboard()->setMimeData(makeMime(paths, cut));
    setCut(cut ? paths : QStringList());   // at once, also where the clipboard reports changes late
}

Content read(const QMimeData* mime)
{
    Content c;
    if (!mime) return c;
    c.paths = FileView::localPaths(mime);   // our archive paths first, then file and sftp URLs
    if (c.paths.isEmpty()) {
        // some programs put plain paths only (one per line)
        for (const QString& line : mime->text().split('\n', Qt::SkipEmptyParts)) {
            const QString p = line.trimmed();
            if (!p.isEmpty() && QDir::isAbsolutePath(p) && QFileInfo::exists(p)) c.paths << QDir::fromNativeSeparators(p);
            else { c.paths.clear(); break; }
        }
    }
    if (c.paths.isEmpty() || !ArchiveMimeData::pathsIn(mime).isEmpty()) return c;   // nothing is cut out of an archive
    if (mime->hasFormat(kDropEffect)) {
        const QByteArray e = mime->data(kDropEffect);
        if (e.size() >= 4) {
            const quint32 v = qFromLittleEndian<quint32>(e.constData());
            c.cut = (v & kEffectMove) && !(v & kEffectCopy);
        }
    }
    if (!c.cut && mime->hasFormat(kGnome)) c.cut = mime->data(kGnome).startsWith("cut");
    if (!c.cut && mime->hasFormat(kKde)) c.cut = mime->data(kKde).startsWith('1');
    return c;
}

Content current()
{
    return read(QApplication::clipboard()->mimeData());
}

}   // namespace FileClipboard
