#pragma once
#include <QHash>
#include <QString>
#include <QVariantMap>
#include <QList>
#include <functional>

#include "Commands.h"   // Cmd::Name (the ids) and CmdRun::Name (the actions) of every command in CommandList.h

class Window;
class QAction;

// What may follow a command's name on its line, so nobody has to write arguments as JSON (see CommandList.h)
struct CommandArgs {
    QString main;          // the value written without NAME= ("" = none)
    QString rest;          // item.run: the words after the main value (a list)
    QStringList switches;  // words that are on/off switches, not the main value
    QStringList keys;      // other NAME=value arguments (for their spelling, e.g. "newWindow")
    QString example;       // what may follow the name ("" = nothing to show)
};

struct Command {
    QString id;
    QString text;
    QString iconName;
    bool checkable = false;
    std::function<void(Window*, const QVariantMap&)> run;
    CommandArgs args;
};

// Every operation is a named command. Toolbar buttons, menus, shortcuts (and
// later scripts) all just reference command ids plus optional arguments.
class CommandRegistry
{
public:
    static CommandRegistry& instance();

    void registerBuiltins();
    // Every command is wrapped so its path arguments are tidied first (see normalizePathArgs)
    void add(Command c);
    // On Windows paths may be typed the usual way, C:\blub\blubba\huiboo: the arguments that hold paths
    // (path, dir, to, workdir, in, file, files) get Qt's form with / ("C:" -> "C:/"). Remote URLs and
    // values with {placeholders} stay as they are. Elsewhere (\ is a normal character) nothing changes.
    static QVariantMap normalizePathArgs(const QVariantMap& args);
    void remove(const QString& id) { m_cmds.remove(id); }
    const Command* find(const QString& id) const;
    // One-line command: "Copy MOVE TO=\"D:\\My Files\"" -> id "Copy", {"move": true, "to": "D:\\My Files"}.
    // The value right after the name is the command's main argument ("nav.goto D:\\Projects" -> {"path": ...},
    // "item.run notepad.exe {path}"); known switches stay switches. Switches of internal commands become lower-case keys;
    // the id is found case-insensitively. False if no such command.
    static bool parseLine(const QString& line, QString* id, QVariantMap* args);
    // The other way: "nav.goto D:\\Projects" for nav.goto {"path": "D:\\Projects"} (what parseLine reads back).
    // Arguments that cannot be written on one line (objects, values with quotes) go to *notShown.
    static QString formatLine(const QString& id, const QVariantMap& args, QVariantMap* notShown = nullptr);
    // An example line for commands that take a value after their name ("" for the others)
    static QString argumentExample(const QString& id);
    // The argument written right after the name ("path" for nav.goto; "" for none)
    static QString mainArgument(const QString& id);
    // What may follow the name besides the main value: on/off switches ("newtab") and NAME=value
    // arguments ("order"), as parseLine spells them; proposed while a command is typed
    static QStringList switchesOf(const QString& id);
    static QStringList keysOf(const QString& id);

    // A multi-line function: one command per line (a command id or the one-line form),
    // run top to bottom. Blank lines are skipped; // comments run to the end of the line, /* */ comments
    // may span lines (both only at the start of a line or after a blank, and not inside quotes).
    struct FunctionLine {
        QString id;
        QVariantMap args;
        int lineNo = 0;   // 1-based, in the text as written
    };
    // Several lines, or one line with a comment: run through parseFunction rather than parseLine.
    static bool isFunction(const QString& text);
    // False (and *error = "Line 2: unknown command: ...") if any line names no command, or none is left.
    static bool parseFunction(const QString& text, QList<FunctionLine>* lines, QString* error = nullptr);
    // The command a button for `text` takes its name and icon from: the command itself, or the first
    // line of a function / one-line command. Null if there is none (or any line is unknown; see *error).
    static const Command* leadCommand(const QString& text, QString* error = nullptr);
    // Environment variables in a text: %NAME% on Windows, $NAME and ${NAME} on Linux/macOS; one not set stays
    // as typed. runFunction applies it to all argument values (before the selection codes), so every command,
    // program and function line gets it.
    static QString expandEnvironment(const QString& text);
    // Runs the lines in order; stops early if the window goes away (e.g. after "Close").
    static void runFunction(Window* l, const QList<FunctionLine>& lines);

    // External programs: a line that is no command (neither an id nor a one-line command) but starts with a
    // program - found on the PATH (with .exe, .bat, ... on Windows) or an existing file, quoted when it has
    // blanks - runs that program with the rest of the line as its arguments, in the source folder.
    static bool isExternalLine(const QString& line, QString* program = nullptr);
    static QString externalProgram(const QString& text);   // the program of the first line if it is one, else ""
    // Runs it as the command item.exec {"line": ...} does (parseFunction makes such lines item.exec)
    static void runExternal(Window* l, const QString& line);
    // tests: programs go here instead of being started
    static void setExternalHook(std::function<void(const QString& program, const QStringList& args, const QString& dir)> hook);

    // Selection codes in a command (a line, a function or argument values), filled when it runs:
    //   {f} the first selected file      {F} all selected files
    //   {d} the first selected folder    {D} all selected folders
    //   {o} the first selected item      {O} all selected items (files and folders)
    // "First" is the focused item when it is of that kind. A ! after the letter ({f!}) means required
    // (also without a sign): with nothing to stand for, the whole command does not run. A ? ({F?})
    // means optional: then it stands for nothing. In a command line paths with blanks get quotes; an
    // argument value that is exactly {F}, {D} or {O} becomes a list.
    // Every code with its description, the required ones ({f!}) first, then the optional ones ({f?}):
    // the one list the editors' {…} menu and the proposals while typing are made from
    struct SelectionCode { QString code, description; };
    static QList<SelectionCode> selectionCodes();
    struct Picked { QStringList paths; QList<bool> folders; QString focused; };
    static Picked picked(Window* l);   // the source pane's selection (or the focused item)
    static bool hasSelectionCodes(const QString& text);
    static bool hasSelectionCodes(const QVariantMap& args);
    static bool expandSelectionCodes(QString* text, const Picked& p, bool quote, QString* error);
    static bool expandSelectionCodes(QVariantMap* args, const Picked& p, QString* error);
    // Every line; false (and *error) if a required code has nothing to stand for (nothing may run then)
    static bool expandSelectionCodes(QList<FunctionLine>* lines, Window* l, QString* error);

    QList<const Command*> all() const;   // sorted by id
    // Groups for the toolbar editor, taken from the id prefix ("file.copy" -> File/Folder Actions).
    static QString category(const QString& id);
    static QStringList categories();       // in display order, without "All"
    // item.run: fills {path} {name} {stem} {ext} {dir} {dest} in each argument; an argument that is
    // exactly {paths} becomes one argument per selected item.
    static QStringList expandRunArguments(const QStringList& args, const QString& focused,
                                          const QStringList& selected, const QString& dest);

    // Creates an action bound to `window`. Overrides win over the command defaults.
    QAction* createAction(const QString& id, const QVariantMap& args, Window* window,
                          const QString& textOverride = {}, const QString& iconOverride = {});

private:
    QHash<QString, Command> m_cmds;
};

namespace Remote { class Connection; }
// A quick operation on a server (rename, new folder) on a worker thread; then the folder is re-read.
void runRemote(Window* l, const QString& url, const QString& failText,
               std::function<bool(Remote::Connection*, const QString& path, QString* err)> op);   // FileCommands.cpp
