// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QByteArray>
#include <QDateTime>
#include <QFile>
#include <QList>
#include <QString>

// A small .zip writer (deflate, or stored for data that does not shrink) for configuration backups:
// Qt has no public one and Directory Maestro's 7-Zip / UnRAR libraries only read. Names use "/" separators.
class ZipWriter
{
public:
    explicit ZipWriter(const QString& path);
    ~ZipWriter();
    bool isOpen() const { return m_file.isOpen(); }
    QString errorString() const { return m_file.errorString(); }
    bool addFile(const QString& name, const QByteArray& data, const QDateTime& modified = QDateTime::currentDateTime());
    // Every file below dir, as prefix + its relative path (skipping paths that start with any of `skip`).
    bool addFolder(const QString& dir, const QString& prefix, const QStringList& skip = {});
    bool close();   // writes the central directory

    static quint32 crc32(const QByteArray& data);

private:
    struct Entry { QByteArray name; quint32 crc; quint32 csize, usize; quint16 method, time, date; quint32 offset; };
    QFile m_file;
    QList<Entry> m_entries;
    bool m_ok = true;
};
