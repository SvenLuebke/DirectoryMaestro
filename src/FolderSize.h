// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QObject>
#include <QString>
#include <functional>

// "Get Folder Size": the total size of everything inside a folder, counted recursively on a worker
// thread. Works for local folders, folders on sftp servers and folders inside archives.
// Results are kept per folder (until the folder is refreshed or a file operation touches it) and
// shown in the Size columns of the file displays; the models listen to notifier().
namespace FolderSize {

struct Result {
    qint64 bytes = 0;
    qint64 files = 0;     // files and links (links count with 0 bytes; they are not followed)
    qint64 dirs = 0;      // folders below the folder itself
    int unreadable = 0;   // folders that could not be read (their content is missing in the total)
    bool cancelled = false;
    QString error;        // the folder itself could not be read
    bool ok() const { return !cancelled && error.isEmpty(); }
};

// Blocking; call from a worker thread. cancelled() is polled while walking.
Result compute(const QString& path, const std::function<bool()>& cancelled = {});

// Starts computing on a worker thread (no-op while one runs for the same folder).
void start(const QString& path);
bool isPending(const QString& path);
void cancelAll();

bool cached(const QString& path, Result* out = nullptr);   // a finished, valid result
void store(const QString& path, const Result& r);
// The folder and everything inside it lose their results (refresh).
void forgetBelow(const QString& path);
// Results of every folder that contains `path` (or is it) are no longer right (a file operation).
void forgetContaining(const QString& path);
void clear();

QString sizeText(qint64 bytes);                            // "1.2 GB"
QString summary(const QString& path, const Result& r);     // "photos: 1.2 GB (1,234 files, 56 folders)"

class Notifier : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
signals:
    void changed(const QString& path);   // a result arrived, started or was dropped (Windows: lower case)
    void finished(const QString& path, const FolderSize::Result& r);
};
Notifier* notifier();

} // namespace FolderSize
