// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Utils.h"

#include <QCoreApplication>
#include <QDateTime>

namespace Utils {

/// How long ago t was, in words: "just now", "5 min ago", "3 day(s) ago", ..., "in the future" (translated).
/// Expects a valid time (an invalid one gives ""). Used by the Modified (relative) column, local and remote.
/// Example: Utils::relativeTime(QDateTime::currentDateTime().addSecs(-300)) == "5 min ago"
QString relativeTime(const QDateTime& t)
{
    if (!t.isValid()) return {};
    const qint64 s = t.secsTo(QDateTime::currentDateTime());
    // (context "FileModel": where these texts were first translated)
    if (s < 0) return QCoreApplication::translate("FileModel", "in the future");
    if (s < 60) return QCoreApplication::translate("FileModel", "just now");
    if (s < 3600) {
        const int qlN = int(s / 60);
        return QCoreApplication::translate("FileModel", "%n min ago", nullptr, qlN);
    }
    if (s < 86400) {
        const int qlN = int(s / 3600);
        return QCoreApplication::translate("FileModel", "%n hour(s) ago", nullptr, qlN);
    }
    if (s < 86400 * 31) {
        const int qlN = int(s / 86400);
        return QCoreApplication::translate("FileModel", "%n day(s) ago", nullptr, qlN);
    }
    if (s < 86400 * 365) {
        const int qlN = int(s / (86400 * 30));
        return QCoreApplication::translate("FileModel", "%n month(s) ago", nullptr, qlN);
    }
    const int qlN = int(s / (86400 * 365));
    return QCoreApplication::translate("FileModel", "%n year(s) ago", nullptr, qlN);
}

/// img flipped left to right (Qt::Horizontal), upside down (Qt::Vertical) or both. QImage::flipped exists
/// from Qt 6.9 on; older Qt (the Linux packages) has mirrored for it. Example: flipped(img, Qt::Horizontal)
QImage flipped(const QImage& img, Qt::Orientations how)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return img.flipped(how);
#else
    return img.mirrored(how.testFlag(Qt::Horizontal), how.testFlag(Qt::Vertical));
#endif
}

}
