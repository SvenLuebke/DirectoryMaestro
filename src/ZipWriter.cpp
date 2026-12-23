// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ZipWriter.h"
#include <QDirIterator>
#include <QFileInfo>
#include <QtEndian>

static void put16(QByteArray& b, quint16 v) { b.append(char(v & 0xff)); b.append(char(v >> 8)); }
static void put32(QByteArray& b, quint32 v) { put16(b, quint16(v & 0xffff)); put16(b, quint16(v >> 16)); }

quint32 ZipWriter::crc32(const QByteArray& data)
{
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char ch : data) c = table[(c ^ uchar(ch)) & 0xff] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

ZipWriter::ZipWriter(const QString& path) : m_file(path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());   // e.g. a Documents folder that does not exist yet
    m_ok = m_file.open(QIODevice::WriteOnly | QIODevice::Truncate);
}

ZipWriter::~ZipWriter()
{
    if (m_file.isOpen()) close();
}

bool ZipWriter::addFile(const QString& name, const QByteArray& data, const QDateTime& modified)
{
    if (!m_ok) return false;
    Entry e;
    e.name = name.toUtf8();
    e.crc = crc32(data);
    e.usize = quint32(data.size());
    // qCompress: 4 bytes length + zlib stream (2 bytes header, raw deflate, 4 bytes Adler-32)
    QByteArray body;
    const QByteArray z = qCompress(data, 6);
    if (z.size() > 10 && z.size() - 10 < data.size()) {
        body = z.mid(6, z.size() - 10);
        e.method = 8;
    } else {
        body = data;
        e.method = 0;
    }
    e.csize = quint32(body.size());
    const QDateTime t = modified.isValid() ? modified : QDateTime::currentDateTime();
    const QDate d = t.date().year() < 1980 ? QDate(1980, 1, 1) : t.date();
    e.time = quint16((t.time().hour() << 11) | (t.time().minute() << 5) | (t.time().second() / 2));
    e.date = quint16(((d.year() - 1980) << 9) | (d.month() << 5) | d.day());
    e.offset = quint32(m_file.pos());
    QByteArray h;
    put32(h, 0x04034b50);
    put16(h, 20);            // version needed
    put16(h, 0x0800);        // UTF-8 names
    put16(h, e.method);
    put16(h, e.time);
    put16(h, e.date);
    put32(h, e.crc);
    put32(h, e.csize);
    put32(h, e.usize);
    put16(h, quint16(e.name.size()));
    put16(h, 0);
    h += e.name;
    m_ok = m_file.write(h) == h.size() && m_file.write(body) == body.size();
    if (m_ok) m_entries << e;
    return m_ok;
}

bool ZipWriter::addFolder(const QString& dir, const QString& prefix, const QStringList& skip)
{
    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    bool ok = true;
    while (it.hasNext()) {
        const QString f = it.next();
        const QString rel = QDir(dir).relativeFilePath(f);
        bool skipped = false;
        for (const QString& s : skip) skipped = skipped || rel.startsWith(s);
        if (skipped) continue;
        QFile in(f);
        if (!in.open(QIODevice::ReadOnly)) { ok = false; continue; }
        ok = addFile(prefix + rel, in.readAll(), QFileInfo(f).lastModified()) && ok;
    }
    return ok;
}

bool ZipWriter::close()
{
    if (!m_file.isOpen()) return m_ok;
    const quint32 start = quint32(m_file.pos());
    QByteArray cd;
    for (const Entry& e : std::as_const(m_entries)) {
        put32(cd, 0x02014b50);
        put16(cd, 20);           // made by
        put16(cd, 20);           // needed
        put16(cd, 0x0800);
        put16(cd, e.method);
        put16(cd, e.time);
        put16(cd, e.date);
        put32(cd, e.crc);
        put32(cd, e.csize);
        put32(cd, e.usize);
        put16(cd, quint16(e.name.size()));
        put16(cd, 0);            // extra
        put16(cd, 0);            // comment
        put16(cd, 0);            // disk
        put16(cd, 0);            // internal attributes
        put32(cd, 0);            // external attributes
        put32(cd, e.offset);
        cd += e.name;
    }
    QByteArray end;
    put32(end, 0x06054b50);
    put16(end, 0);
    put16(end, 0);
    put16(end, quint16(m_entries.size()));
    put16(end, quint16(m_entries.size()));
    put32(end, quint32(cd.size()));
    put32(end, start);
    put16(end, 0);
    m_ok = m_ok && m_file.write(cd) == cd.size() && m_file.write(end) == end.size();
    m_file.close();
    return m_ok;
}
