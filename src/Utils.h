// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once

#include <QImage>
#include <QString>

class QDateTime;

// Small helpers used in more than one place, so each exists once.
// Each function is described at its definition in Utils.cpp.
namespace Utils {

QString relativeTime(const QDateTime& t);
QImage flipped(const QImage& img, Qt::Orientations how);

}
