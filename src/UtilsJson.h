// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once

#include <QJsonObject>
#include <QString>

// Reading and writing the JSON files (settings, layouts, toolbars, session, bookmarks, ...), all the same way.
// Each function is described at its definition in UtilsJson.cpp.
namespace UtilsJson {

bool read(const QString& file, QJsonObject* out);
QJsonObject read(const QString& file);

bool write(const QString& file, const QJsonObject& o);

}
