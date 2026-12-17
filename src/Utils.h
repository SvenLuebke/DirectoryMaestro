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
