// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDateTime>
#include <QString>
#include <functional>

// Everything inside a folder, item by item: local folders, folders on sftp servers and folders inside archives.
// Links are reported, never followed. Used by FolderSize (Get Folder Size) and FolderCompare (Compare Folders).
// Each function is described at its definition in FolderWalk.cpp.
namespace FolderWalk {

struct Item {
    QString rel;            // below the folder walked, "/" separated: "sub/file.txt"
    bool isDir = false;
    bool isLink = false;    // a symbolic link or junction (isDir false, size 0)
    qint64 size = 0;
    QDateTime modified;
};

struct Outcome {
    int unreadable = 0;     // folders below that could not be read (their contents are missing)
    bool cancelled = false;
    QString error;          // the folder itself could not be read
};

// Blocking; call from a worker thread. deep: also everything in the subfolders.
Outcome walk(const QString& path, const std::function<void(const Item&)>& visit,
             const std::function<bool()>& cancelled = {}, bool deep = true);

} // namespace FolderWalk
