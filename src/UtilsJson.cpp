// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "UtilsJson.h"
#include "Messages.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>

namespace UtilsJson {

/// Reads a file holding a JSON object into *out. Missing or not readable: false, quietly (nothing saved yet).
/// Present but broken (e.g. a comma too many after editing by hand): reported at once with the place
/// of the error (Tools > Log, Output), and false. Also for resource files (":/defaults/...").
/// Example: QJsonObject o; if (UtilsJson::read(dir + "/setup.json", &o)) ...
bool read(const QString& file, QJsonObject* out)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QJsonParseError err;
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !d.isObject()) {
        Messages::report(QObject::tr("%1 cannot be read (at character %2): %3")
                             .arg(QDir::toNativeSeparators(file)).arg(err.offset).arg(err.errorString()));
        return false;
    }
    *out = d.object();
    return true;
}

/// The same, returning the object: {} when missing or broken. Example: UtilsJson::read(f).value("layout").toString()
QJsonObject read(const QString& file)
{
    QJsonObject o;
    read(file, &o);
    return o;
}

/// Writes o to file, indented and atomically (QSaveFile: never a half-written file); the folder is created.
/// Returns false if it could not be written. Example: UtilsJson::write(dir + "/session.json", o)
bool write(const QString& file, const QJsonObject& o)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    return f.commit();
}

}
