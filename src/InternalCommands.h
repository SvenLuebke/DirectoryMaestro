#pragma once
#include "Undo.h"
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <functional>

class CommandRegistry;
class QMenu;

// The internal commands (Copy, Go, Select, Set, ...), so buttons can be written
// in two ways: as an id with JSON args ({"command": "Copy", "args": {"move": true}})
// or as one line, "Copy MOVE TO=D:\\Backup" (CommandRegistry::parseLine). Most of them hand over to
// Directory Maestro's own commands; the rest (Find, Show, Image, Join, Split, SetAttr, Undo, ...) are here.
void registerInternalCommands(CommandRegistry& r);

// Folders visited lately (every window), newest first; kept in the settings between runs.
namespace RecentFolders {
void add(const QString& path);
QStringList all();
void clear();
}

namespace InternalCommands {
// tests: menus the commands open (Favorites, Recent, Toolbar) go here instead of popping up
void setMenuHook(std::function<void(QMenu*)> hook);
void popupMenu(QMenu* m);   // below the toolbar button under the mouse, else at the mouse (or to the hook)
// Split / Join on a worker thread's behalf (blocking); for tests too
bool splitFile(const QString& file, qint64 partSize, const QString& outDir, QStringList* parts, QString* err);
bool joinFiles(const QStringList& parts, const QString& target, QString* err);
qint64 parseSize(const QString& text);   // "100MB", "1.5 GB", "4096" -> bytes (0 = invalid)
}
