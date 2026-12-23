// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QIcon>
#include <QString>
#include <QStringList>

// Where every icon of a button, menu entry or command comes from, first match wins:
//   1. a picture file named in the item itself ("icon": "C:/icons/copy.png" or "icons/copy.ico";
//      relative paths are relative to the configuration folder): it is always used if it can be read
//   2. the selected icon theme: <icon folder>/<theme>/<name>.svg|png|ico
//   3. loose files in the icon folder itself: <icon folder>/<name>.svg|png|ico
//   4. the system icon theme, then the few icons drawn in code ("builtin:...") or taken from the style.
// <name> is the theme icon name, such as "edit-copy"; "builtin:filter" is looked for as "builtin-filter".
// Icon folders: <configuration folder>/icons (yours), <program folder>/icons and the themes built into the
// program (resources/themes, such as "Maestro", the default). A theme may also hold "builtin-toolbar-grip",
// the picture of the toolbars' drag handle.
namespace Icons {
QIcon get(const QString& name);
QIcon themed(const QString& name);           // only from the theme in use (null if it has no picture)
QIcon mirrored(const QIcon& icon);           // left and right exchanged

bool isFile(const QString& name);            // names a picture file rather than a theme icon
QString resolveFile(const QString& name);    // the absolute path of such a file ("" if missing)
QString storedName(const QString& path);     // what to keep in the config: relative inside the config folder
QIcon loadFile(const QString& path);         // all sizes of an .ico, .png, .svg, ...
QStringList fileFilters();                   // "*.png", "*.ico", ... that can be read here

QString userFolder();                        // <configuration folder>/icons
QStringList folders();                       // the icon folders, yours first
bool isBuiltIn(const QString& folder);       // a theme folder inside the program (not on disk)
QStringList themes();                        // the theme folders found in them
void setTheme(const QString& theme);         // "" = none (system icons); application-wide
QString theme();
QString themeFolder(const QString& theme);   // where it is ("" if not found)
QString createTheme(const QString& theme);   // makes <userFolder>/<theme> with names.txt; returns its path
QStringList usedNames();                     // every icon name commands use, for theme authors
}
