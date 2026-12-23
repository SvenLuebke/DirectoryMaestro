// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QHash>
#include <QString>
#include <QVariantMap>
#include <QList>
#include <functional>

#include "Commands.h"   // Cmd::Name (the ids) and CmdRun::Name (the actions) of every command in CommandList.h

class Window;
class QAction;

/// What may follow a command's name on its line, so nobody has to write arguments as JSON (see CommandList.h)
struct CommandArgs {
    QString main;          ///< the value written without NAME= ("" = none)
    QString rest;          ///< item.run: the words after the main value (a list)
    QStringList switches;  ///< words that are on/off switches, not the main value
    QStringList keys;      ///< other NAME=value arguments (for their spelling, e.g. "newWindow")
    QString example;       ///< what may follow the name ("" = nothing to show)
};

struct Command {
    QString id;
    QString text;
    QString iconName;
    bool checkable = false;
    std::function<void(Window*, const QVariantMap&)> run;
    CommandArgs args;
};

/// Every operation is a named command. Toolbar buttons, menus, shortcuts (and
/// later scripts) all just reference command ids plus optional arguments.
// Each function is described at its definition in CommandRegistry.cpp.
class CommandRegistry
{
public:
    static CommandRegistry& instance();

    void registerBuiltins();
    void add(Command c);
    static QVariantMap normalizePathArgs(const QVariantMap& args);
    /// Removes a command (the script commands, before the scripts folder is read again); an unknown id does nothing.
    void remove(const QString& id) { m_cmds.remove(id); }
    const Command* find(const QString& id) const;
    static bool parseLine(const QString& line, QString* id, QVariantMap* args);
    static QString formatLine(const QString& id, const QVariantMap& args, QVariantMap* notShown = nullptr);
    static QString argumentExample(const QString& id);
    static QString mainArgument(const QString& id);
    static QStringList switchesOf(const QString& id);
    static QStringList keysOf(const QString& id);

    /// A multi-line function: one command per line (a command id or the one-line form),
    /// run top to bottom. Blank lines are skipped; // comments run to the end of the line, /* */ comments
    /// may span lines (both only at the start of a line or after a blank, and not inside quotes).
    struct FunctionLine {
        QString id;
        QVariantMap args;
        int lineNo = 0;   // 1-based, in the text as written
    };
    static bool isFunction(const QString& text);
    static bool parseFunction(const QString& text, QList<FunctionLine>* lines, QString* error = nullptr);
    static const Command* leadCommand(const QString& text, QString* error = nullptr);
    static QString expandEnvironment(const QString& text);
    static void runFunction(Window* l, const QList<FunctionLine>& lines);

    // External programs: a line that is no command (neither an id nor a one-line command) but starts with a
    // program - found on the PATH (with .exe, .bat, ... on Windows) or an existing file, quoted when it has
    // blanks - runs that program with the rest of the line as its arguments, in the source folder. Items inside
    // an archive that its selection codes stand for are unpacked into a temp folder first; it runs there.

    static bool isExternalLine(const QString& line, QString* program = nullptr);
    static QString externalProgram(const QString& text);
    static void runExternal(Window* l, const QString& line, const QString& workdir = {});
    static void setExternalHook(std::function<void(const QString& program, const QStringList& args, const QString& dir)> hook);

    // Selection codes in a command (a line, a function or argument values), filled when it runs:
    //   {f} the first selected file      {F} all selected files
    //   {d} the first selected folder    {D} all selected folders
    //   {o} the first selected item      {O} all selected items (files and folders)
    // A pane letter after the code's letter picks the side: s the source pane ({fs!}, the same as {f!}),
    // d the destination ({fd!}: the other side in dual-pane, else the last used other window).
    // "First" is the focused item when it is of that kind. A ! after the letter ({f!}) means required
    // (also without a sign): with nothing to stand for, the whole command does not run. A ? ({F?})
    // means optional: then it stands for nothing. In a command line paths with blanks get quotes; an
    // argument value that is exactly {F}, {D} or {O} becomes a list.

    /// Every code with its description, the required ones ({f!}) first, then the optional ones ({f?}):
    /// the one list the editors' {…} menu and the proposals while typing are made from
    struct SelectionCode { QString code, description; };
    static QList<SelectionCode> selectionCodes();
    /// What the codes stand for, for each pane: the selected paths (each with whether it is a folder) and the
    /// focused one
    struct Side { QStringList paths; QList<bool> folders; QString focused; };
    struct Picked { Side source, dest; };
    static Picked picked(Window* l);
    static bool hasSelectionCodes(const QString& text);
    static bool hasSelectionCodes(const QVariantMap& args);
    static bool expandSelectionCodes(QString* text, const Picked& p, bool quote, QString* error);
    static bool expandSelectionCodes(QVariantMap* args, const Picked& p, QString* error);
    static bool expandSelectionCodes(QList<FunctionLine>* lines, Window* l, QString* error);

    QList<const Command*> all() const;
    static QString category(const QString& id);
    static QStringList categories();
    static QStringList expandRunArguments(const QStringList& args, const QString& focused,
                                          const QStringList& selected, const QString& dest);

    QAction* createAction(const QString& id, const QVariantMap& args, Window* window,
                          const QString& textOverride = {}, const QString& iconOverride = {});

private:
    QHash<QString, Command> m_cmds;
};

namespace Remote { class Connection; }
void runRemote(Window* l, const QString& url, const QString& failText,
               std::function<bool(Remote::Connection*, const QString& path, QString* err)> op);   ///< FileCommands.cpp
