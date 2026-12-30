// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QByteArray>
#include <QHash>
#include <QString>
#include <QStringList>

// A small .zip reader (stored and deflate entries, no Zip64, no encryption) for configuration backups: the
// counterpart of ZipWriter. Qt has no public one, and Directory Maestro's 7-Zip library is not always there.
// The whole file is read into memory: meant for backups of a few megabytes. Names use "/" separators.
// Each function is described at its definition in ZipReader.cpp.
class ZipReader
{
public:
    explicit ZipReader(const QString& path);
    bool isOpen() const { return m_error.isEmpty(); }
    QString errorString() const { return m_error; }
    QStringList names() const { return m_order; }
    QByteArray read(const QString& name, bool* ok = nullptr) const;

    static QByteArray inflate(const QByteArray& raw, bool* ok = nullptr);

private:
    struct Entry { quint16 method; quint32 crc, csize, usize, offset; };
    QByteArray m_data;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
    QString m_error;
};
