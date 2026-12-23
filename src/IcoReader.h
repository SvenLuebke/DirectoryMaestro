// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QByteArray>
#include <QList>
#include <QImage>
#include <QString>

// Reads Windows icon files (.ico, and .cur) without Qt's image plugin (imageformats/qico), which is
// not always deployed next to DirectoryMaestro.exe. Handles every image of the file: PNG-compressed ones
// (256 px, Vista and later) and the classic bitmaps with 1, 4, 8, 24 or 32 bits and their
// transparency mask. Largest first.
namespace IcoReader {
bool isIco(const QByteArray& head);              // the first bytes look like an icon / cursor file
QList<QImage> fromData(const QByteArray& data);  // empty if it is not one
QList<QImage> read(const QString& path);
// Any picture file: Qt's readers first, the icon reader for .ico / .cur when they found nothing.
QImage readImage(const QString& path, int wantSize = 0);   // wantSize: the image of an .ico closest to it
}
