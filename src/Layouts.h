// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDialog>
#include <QJsonObject>
#include <QStringList>

class Window;
class QCheckBox;
class QListWidget;

// Named window layouts. Each layout is a folder, <config>/layout/<name>/, holding
//   setup.json   the settings (all Preferences) and the toolbars it lists,
//   toolbar_*.json      one file per toolbar or menu bar
//   layout.json         the window: size and position, the file columns (which, order, widths) with
//                       sorting, the view mode, which toolbars are shown and where, single/dual pane,
//                       the find panel's fields, and optionally the open folders (tabs), each with its
//                       view mode, its zoom and the row of its focused item
// One layout is in use (<config>/current_layout.json, "Default" if none): Directory Maestro reads its settings
// from that folder, and changes are saved there. A file a layout does not have comes from Default,
// then from the built-in defaults. Saving under a new name copies the settings files into a new
// folder, which is then in use. Loading one puts it in use for every window (settings and toolbars
// are shared) and applies the window part to the window. SFTP bookmarks and scripts stay in <config>.
// Layouts of earlier versions (<config>/layouts.json) move over once.
namespace Layouts {

QString folder();                                          // <config>/layout
QString folderOf(const QString& name);
QString legacyFile();                                      // <config>/layouts.json of earlier versions
QString current();                                         // the layout in use
bool isValidName(const QString& name);                     // a usable folder name
QStringList names();                                       // sorted; at least "Default"
QJsonObject capture(Window* l, bool withTabs);             // the window part (layout.json)
// replaces a layout of that name; a new one gets a copy of the settings files and is then in use
bool save(const QString& name, const QJsonObject& layout);
QJsonObject get(const QString& name);                       // its layout.json, empty if unknown
bool hasSettings(const QString& name);                      // has its own setup.json
QString removeProblem(const QString& name);                 // why it cannot be deleted ("" if it can)
bool remove(const QString& name);                           // not Default, not the one in use
bool rename(const QString& from, const QString& to);        // not Default
void apply(Window* l, const QJsonObject& layout);           // the window part only
bool load(Window* l, const QString& name, bool newWindow = false);   // false if unknown
// The session: every open window as it was when Directory Maestro ended (each with its place and size, both
// sides' tabs, single or dual pane, view, toolbars), in <config>/session.json; a start without a folder on the
// command line brings them all back.
QString sessionFile();
void saveSession();                                         // every open window
int restoreSession(Window* first);                          // the number of windows brought back, 0 if none
Window* openLastSession();                                  // the session's windows; returns the SOURCE window
bool closeAllWindows();                                     // saves the session, then closes every window

}

// Save Layout...: a name (new, or an existing one to replace) and whether to include the folders.
class SaveLayoutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SaveLayoutDialog(QWidget* parent = nullptr);
    QString name() const;
    bool withTabs() const;
};

// Layouts...: the saved layouts with Load, Load in New Window, Rename and Delete.
class LayoutsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit LayoutsDialog(Window* l);
    QListWidget* list() const { return m_list; }
private:
    void refill(const QString& select = {});
    void updateButtons();
    Window* m_window;
    QListWidget* m_list;
};
