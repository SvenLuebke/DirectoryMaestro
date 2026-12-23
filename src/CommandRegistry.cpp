// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "InternalCommands.h"
#include "CommandRegistry.h"
#include "FileLog.h"
#include "FileLogWindow.h"
#include "Archive.h"
#include "ContextMenu.h"
#include "Tray.h"
#include "PreviewPane.h"
#include "ProgramOutput.h"
#include "FilePane.h"
#include "FolderTreeWindow.h"
#include "FolderTab.h"
#include "Icons.h"
#include "Window.h"
#include "FindPanel.h"
#include "FileIconView.h"
#include "FileView.h"
#include "FindResults.h"
#include "Scripting.h"
#include "Layouts.h"
#include "DisplayConfig.h"
#include <QJsonObject>
#include <QJsonDocument>
#include <QFileInfo>
#include <array>
#include "Sftp.h"
#include "SftpUi.h"
#include "ToolbarBuilder.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QRegularExpression>
#include <QFile>
#include <QFileInfo>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QDockWidget>
#include <QFileIconProvider>
#include <QStandardPaths>
#include "TabArea.h"
#include <QTimer>
#include <QPointer>
#include <QProcess>
#include <algorithm>
#include <QUrl>

/// The one registry of the program. Example: CommandRegistry::instance().find("nav.up")
CommandRegistry& CommandRegistry::instance()
{
    static CommandRegistry r;
    return r;
}

/// The command with exactly this id; nullptr if there is none. Example: find("file.copy")->text
const Command* CommandRegistry::find(const QString& id) const
{
    auto it = m_cmds.constFind(id);
    return it == m_cmds.constEnd() ? nullptr : &it.value();
}

/// What may follow a command's name on its line (CommandList.h): the main value comes right after the name
/// ("nav.goto D:\Projects"), switches are single words ("Go D:\Projects NEWTAB"), anything else is NAME=value
/// ("view.sortBy size order=descending").
static CommandArgs specOf(const QString& id)
{
    const Command* c = CommandRegistry::instance().find(id);
    return c ? c->args : CommandArgs();
}

/// Whether id names an internal command (Copy, Go, Select, ...: no dot in the id, see InternalCommands.h).
/// Example: isInternalId("Copy") is true, isInternalId("file.copy") false
static bool isInternalId(const QString& id) { return !id.contains(u'.'); }

/// "a=b" is NAME=value only when the part before = is a plain word (paths and URLs with = are values)
static bool isAssignment(const QString& word)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*="));
    return re.match(word).hasMatch();
}

/// typed values for the dotted commands: true/false, whole numbers, {"json": "object"}
static QVariant typedValue(const QString& v)
{
    if (v == QLatin1String("true")) return true;
    if (v == QLatin1String("false")) return false;
    static const QRegularExpression num(QStringLiteral("^-?[0-9]{1,9}$"));
    if (num.match(v).hasMatch()) return v.toInt();
    if (v.startsWith(u'{')) {
        const QJsonDocument d = QJsonDocument::fromJson(v.toUtf8());
        if (d.isObject()) return d.object().toVariantMap();
    }
    return v;
}

/// One-line command: "Copy MOVE TO=\"D:\\My Files\"" -> id "Copy", {"move": true, "to": "D:\\My Files"}.
/// The value right after the name is the command's main argument ("nav.goto D:\\Projects" -> {"path": ...},
/// "item.run notepad.exe {path}"); known switches stay switches. Switches of internal commands become lower-case keys;
/// the id is found case-insensitively. False if no such command.
/// Example: QString id; QVariantMap a; parseLine("nav.goto D:\\Projects", &id, &a)
bool CommandRegistry::parseLine(const QString& line, QString* id, QVariantMap* args)
{
    // split on blanks outside quotes; quotes are removed (Windows paths keep their backslashes).
    // A word that starts with a quote is always a value, never NAME=value or a switch.
    struct Word { QString text; bool quoted = false; };
    QList<Word> parts;
    Word cur;
    bool quoted = false, any = false;
    for (const QChar c : line.trimmed()) {
        if (c == u'"') {
            if (!any && cur.text.isEmpty()) cur.quoted = true;
            quoted = !quoted;
            any = true;
            continue;
        }
        if (c.isSpace() && !quoted) { if (any || !cur.text.isEmpty()) parts << cur; cur = Word(); any = false; continue; }
        cur.text += c;
    }
    if (any || !cur.text.isEmpty()) parts << cur;
    if (parts.isEmpty()) return false;
    const CommandRegistry& r = instance();
    QString name = parts.takeFirst().text;
    if (!r.find(name)) {
        for (auto it = r.m_cmds.cbegin(); it != r.m_cmds.cend(); ++it)
            if (it.key().compare(name, Qt::CaseInsensitive) == 0) { name = it.key(); break; }
    }
    if (!r.find(name)) return false;
    *id = name;
    const bool internal = isInternalId(name);
    const CommandArgs spec = specOf(name);
    // the spelling of a known argument; unknown ones: lower case for internal commands, as typed otherwise
    auto keyOf = [&](const QString& k) {
        for (const QStringList* l : {&spec.switches, &spec.keys})
            for (const QString& s : *l) if (s.compare(k, Qt::CaseInsensitive) == 0) return s;
        for (const QString& s : {spec.main, spec.rest}) if (!s.isEmpty() && s.compare(k, Qt::CaseInsensitive) == 0) return s;
        return internal ? k.toLower() : k;
    };
    QStringList mainWords, restWords;
    for (const Word& p : std::as_const(parts)) {
        if (!p.quoted && isAssignment(p.text)) {
            const int eq = p.text.indexOf('=');
            const QString key = keyOf(p.text.left(eq));
            const QString value = p.text.mid(eq + 1);
            (*args)[key] = internal || key == spec.main ? QVariant(value) : typedValue(value);
            continue;
        }
        const bool isSwitch = !p.quoted && spec.switches.contains(p.text, Qt::CaseInsensitive);
        if (!isSwitch && !spec.main.isEmpty() && !args->contains(spec.main)) {
            if (!spec.rest.isEmpty() && !mainWords.isEmpty()) restWords << p.text;
            else mainWords << p.text;   // a path with blanks may also be written without quotes
            continue;
        }
        if (!isSwitch && !spec.rest.isEmpty()) { restWords << p.text; continue; }
        (*args)[keyOf(p.text)] = true;
    }
    if (!mainWords.isEmpty()) (*args)[spec.main] = mainWords.join(u' ');
    if (!restWords.isEmpty()) (*args)[spec.rest] = QVariant(restWords).toList();   // as JSON gives it back
    return true;
}

/// An example of what may follow the name, for the editors' hints ("" for commands without arguments).
/// Example: argumentExample("nav.goto") == "D:\\Projects SELECT=D:\\Projects\\readme.txt"
QString CommandRegistry::argumentExample(const QString& id)
{
    const QString e = specOf(id).example;   // what follows the name; the name is written in front
    return e.isEmpty() ? e : id + u' ' + e;
}

/// Adds (or replaces) a command; its run function is wrapped so its path arguments are tidied first
/// (see normalizePathArgs). Used by registerBuiltins and for the script files (Scripting.cpp).
void CommandRegistry::add(Command c)
{
    if (c.run) {
        auto run = std::move(c.run);
        c.run = [run](Window* l, const QVariantMap& a) { run(l, normalizePathArgs(a)); };
    }
    m_cmds.insert(c.id, std::move(c));
}

/// On Windows paths may be typed the usual way, `C:\blub\blubba\huiboo`: the arguments that hold paths
/// (path, dir, to, workdir, in, file, files) get Qt's form with / ("C:" -> "C:/"). Remote URLs and
/// values with {placeholders} stay as they are. Elsewhere (\ is a normal character) nothing changes.
/// Returns args with those values tidied. Example: {"path": "C:\\Temp"} -> {"path": "C:/Temp"}
QVariantMap CommandRegistry::normalizePathArgs(const QVariantMap& args)
{
#ifdef Q_OS_WIN
    static const QStringList keys{"path", "dir", "to", "workdir", "in", "file", "files"};
    auto fix = [](const QVariant& v) -> QVariant {
        if (v.typeId() != QMetaType::QString) return v;
        const QString t = v.toString().trimmed();
        const bool driveOnly = t.size() == 2 && t.at(1) == u':';
        if (t.isEmpty() || Remote::isRemote(t) || t.contains(u'{') || (!t.contains(u'\\') && !driveOnly)) return v;
        QString p = QDir::fromNativeSeparators(t);
        if (p.size() == 2 && p.at(1) == u':') p += u'/';   // "C:" alone would mean "the current folder on C:"
        return QDir::cleanPath(p);
    };
    QVariantMap out = args;
    for (const QString& k : keys) {
        auto it = out.find(k);
        if (it == out.end()) continue;
        if (it->typeId() == QMetaType::QStringList || it->typeId() == QMetaType::QVariantList) {
            QVariantList l = it->toList();
            for (QVariant& e : l) e = fix(e);
            *it = l;
        } else {
            *it = fix(*it);
        }
    }
    return out;
#else
    return args;
#endif
}

/// The argument written right after the name ("" for none). Example: mainArgument("nav.goto") == "path"
QString CommandRegistry::mainArgument(const QString& id)
{
    return specOf(id).main;
}

/// What may follow the name besides the main value: on/off switches ("newtab") and NAME=value
/// arguments ("order"), as parseLine spells them; proposed while a command is typed
/// the on/off switches, e.g. {"newtab"}
QStringList CommandRegistry::switchesOf(const QString& id)
{
    return specOf(id).switches;
}

/// the NAME=value arguments, e.g. {"order"}
QStringList CommandRegistry::keysOf(const QString& id)
{
    return specOf(id).keys;
}

/// a value as one word of a command line: quoted where it has blanks, an =, or could be read as a switch
static QString lineWord(const QString& v, const QStringList& switches)
{
    const bool needs = v.isEmpty() || v.contains(u' ') || v.contains(u'\t') || isAssignment(v)
                       || switches.contains(v, Qt::CaseInsensitive);
    return needs ? u'"' + v + u'"' : v;
}

/// The other way: "nav.goto D:\\Projects" for nav.goto {"path": "D:\\Projects"} (what parseLine reads back).
/// Arguments that cannot be written on one line (objects, values with quotes) go to *notShown.
QString CommandRegistry::formatLine(const QString& id, const QVariantMap& args, QVariantMap* notShown)
{
    const CommandArgs spec = specOf(id);
    const bool internal = isInternalId(id);
    QStringList out{id};
    if (!spec.main.isEmpty() && args.contains(spec.main))
        out << lineWord(args.value(spec.main).toString(), spec.switches);
    if (!spec.rest.isEmpty() && args.contains(spec.rest)) {
        const QVariant r = args.value(spec.rest);
        const QStringList words = r.typeId() == QMetaType::QString ? QProcess::splitCommand(r.toString()) : r.toStringList();
        for (const QString& w : words) out << lineWord(w, spec.switches);
    }
    for (auto it = args.cbegin(); it != args.cend(); ++it) {
        if (it.key() == spec.main || it.key() == spec.rest) continue;
        const QVariant& v = it.value();
        const QString key = internal ? it.key().toUpper() : it.key();
        if (v.typeId() == QMetaType::QVariantMap || v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList) {
            if (v.typeId() == QMetaType::QVariantMap || v.toStringList().size() != v.toList().size()) {
                if (notShown) notShown->insert(it.key(), v);   // not writable on one line: kept as it is
                continue;
            }
        }
        if (v.typeId() == QMetaType::Bool && v.toBool() && (spec.switches.contains(it.key(), Qt::CaseInsensitive) || spec.main.isEmpty()))
            out << key;
        else if (v.typeId() == QMetaType::Bool)
            out << key + (v.toBool() ? QStringLiteral("=true") : QStringLiteral("=false"));
        else if (v.toString().contains(u'"')) {
            if (notShown) notShown->insert(it.key(), v);
        } else
            out << key + u'=' + lineWord(v.toString(), {});
    }
    return out.join(u' ');
}

/// Blanks out `//` and `/* */` comments, keeping every line break so line numbers stay as typed.
/// A comment starts only at the start of a line or after a blank, and never inside quotes, so
/// `"sftp://host"` and `PATTERN=a/*.txt` stay as they are. *unclosedAt = line of a block comment that is not closed (0: none).
static QString stripComments(const QString& text, int* unclosedAt)
{
    QString out;
    out.reserve(text.size());
    bool quoted = false;
    int blockStart = 0;   // line where the open /* is, 0 = not in a block comment
    int line = 1;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        const QChar next = i + 1 < text.size() ? text[i + 1] : QChar();
        if (c == u'\n') { ++line; quoted = false; out += c; continue; }
        if (blockStart) {
            if (c == u'*' && next == u'/') { blockStart = 0; ++i; }
            continue;
        }
        if (c == u'"') quoted = !quoted;
        const bool atWordStart = i == 0 || text[i - 1].isSpace();
        if (!quoted && atWordStart && c == u'/' && next == u'/') {   // to the end of the line
            while (i + 1 < text.size() && text[i + 1] != u'\n') ++i;
            continue;
        }
        if (!quoted && atWordStart && c == u'/' && next == u'*') { blockStart = line; ++i; continue; }
        out += c;
    }
    *unclosedAt = blockStart;
    return out;
}

/// Whether text is a function: several lines, or one line with a comment (run through parseFunction
/// rather than parseLine). Example: isFunction("nav.up\nnav.up") is true
bool CommandRegistry::isFunction(const QString& text)
{
    if (text.contains(u'\n')) return true;
    if (!text.contains(QLatin1String("//")) && !text.contains(QLatin1String("/*"))) return false;
    int unclosed = 0;
    return stripComments(text, &unclosed) != text;
}

/// False (and *error = "Line 2: unknown command: ...") if any line names no command, or none is left.
/// Otherwise true with the lines in *lines. Example: QList<FunctionLine> f; parseFunction("nav.up\nview.refresh", &f)
bool CommandRegistry::parseFunction(const QString& text, QList<FunctionLine>* lines, QString* error)
{
    QList<FunctionLine> out;
    int unclosed = 0;
    const QStringList raw = stripComments(text, &unclosed).split(u'\n');
    if (unclosed) {
        if (error) *error = QObject::tr("Line %1: the comment /* is not closed with */").arg(unclosed);
        return false;
    }
    for (int i = 0; i < raw.size(); ++i) {
        const QString line = raw[i].trimmed();   // also drops the \r of Windows line ends
        if (line.isEmpty()) continue;
        FunctionLine f;
        f.lineNo = i + 1;
        if (instance().find(line)) f.id = line;   // a plain command id ("file.copy")
        else if (!parseLine(line, &f.id, &f.args) && isExternalLine(line)) {   // a program: "echo.exe {F!}"
            f.id = QString(Cmd::ItemExec);
            f.args = {{QStringLiteral("line"), line}};
        } else if (f.id.isEmpty()) {
            if (error) *error = QObject::tr("Line %1: unknown command: %2").arg(i + 1).arg(line);
            return false;
        }
        out << f;
    }
    if (out.isEmpty()) {
        if (error) *error = QObject::tr("No command");
        return false;
    }
    if (lines) *lines = out;
    return true;
}

/// The command a button for `text` takes its name and icon from: the command itself, or the first
/// line of a function / one-line command. Null if there is none (or any line is unknown; see *error).
const Command* CommandRegistry::leadCommand(const QString& text, QString* error)
{
    if (const Command* c = instance().find(text)) return c;
    QList<FunctionLine> lines;
    if (!parseFunction(text, &lines, error)) return nullptr;
    return instance().find(lines.first().id);
}

/// Environment variables in a text: %NAME% on Windows, $NAME and ${NAME} on Linux/macOS; one not set stays
/// as typed. runFunction applies it to all argument values (before the selection codes), so every command,
/// program and function line gets it. Example: expandEnvironment("%TEMP%\\x") == "C:\\Users\\me\\AppData\\Local\\Temp\\x"
QString CommandRegistry::expandEnvironment(const QString& text)
{
#ifdef Q_OS_WIN
    if (!text.contains(u'%')) return text;
    static const QRegularExpression re(QStringLiteral("%([A-Za-z_][A-Za-z0-9_()]*)%"));
#else
    if (!text.contains(u'$')) return text;
    static const QRegularExpression re(QStringLiteral("\\$\\{([A-Za-z_][A-Za-z0-9_]*)\\}|\\$([A-Za-z_][A-Za-z0-9_]*)"));
#endif
    QString out;
    qsizetype last = 0;
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const QString name = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
        out += QStringView(text).mid(last, m.capturedStart() - last);
        if (qEnvironmentVariableIsSet(name.toLocal8Bit().constData())) out += qEnvironmentVariable(name.toLocal8Bit().constData());
        else out += m.captured(0);   // not set: stays as typed
        last = m.capturedEnd();
    }
    out += QStringView(text).mid(last);
    return out;
}

/// every text value of the arguments (also in lists and maps); the switches' names stay
static QVariant expandEnvValue(const QVariant& v)
{
    if (v.typeId() == QMetaType::QString) return CommandRegistry::expandEnvironment(v.toString());
    if (v.typeId() == QMetaType::QStringList) {
        QStringList l = v.toStringList();
        for (QString& s : l) s = CommandRegistry::expandEnvironment(s);
        return l;
    }
    if (v.typeId() == QMetaType::QVariantList) {
        QVariantList l = v.toList();
        for (QVariant& e : l) e = expandEnvValue(e);
        return l;
    }
    if (v.typeId() == QMetaType::QVariantMap) {
        QVariantMap m = v.toMap();
        for (auto it = m.begin(); it != m.end(); ++it) it.value() = expandEnvValue(it.value());
        return m;
    }
    return v;
}

/// Runs the lines in order in window l (selection codes and environment variables filled first; a
/// required code with nothing selected runs nothing); stops early if the window goes away (e.g. "Close").
void CommandRegistry::runFunction(Window* l, const QList<FunctionLine>& lines)
{
    QPointer<Window> guard(l);
    QList<FunctionLine> run = lines;
    // environment variables (%NAME% on Windows, $NAME / ${NAME} elsewhere) first: what the selection
    // codes put in below (file names) is not looked at
    for (FunctionLine& f : run) f.args = expandEnvValue(f.args).toMap();
    // the selection codes of every line, filled from the selection as it is now (before line 1 runs)
    QString err;
    if (!expandSelectionCodes(&run, l, &err)) {
        if (l) l->showMessage(err);
        return;
    }
    for (const FunctionLine& f : std::as_const(run)) {
        if (!guard) return;
        if (const Command* c = instance().find(f.id)) c->run(l, f.args);
    }
}

// ------------------------------------------------------------------ items inside archives, for programs

/// The items of paths that are inside an archive, unpacked into one new temp folder (Archive::unpack) so
/// that a program can work on them: *copies maps each such path to its copy, *folder is that folder ("" when
/// none of paths is inside an archive; then nothing is unpacked). Shows the wait cursor while it works and,
/// in window l, that changes to the copies stay out of the archive. False and *error when an item could not
/// be unpacked (the program should not run then). Used by the selection codes of program lines and item.run.
static bool unpackForPrograms(Window* l, const QStringList& paths, QHash<QString, QString>* copies,
                              QString* folder, QString* error)
{
    QStringList inside;
    for (const QString& p : paths)
        if (Archive::isInside(p) && !inside.contains(p)) inside << p;
    folder->clear();
    if (inside.isEmpty()) return true;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList errors;
    const QStringList local = Archive::unpack(inside, folder, &errors);
    QApplication::restoreOverrideCursor();
    for (int i = 0; i < inside.size(); ++i) {
        if (local.value(i).isEmpty()) {
            if (error) *error = QObject::tr("Could not unpack %1: %2").arg(QDir::toNativeSeparators(inside[i]),
                                                                          errors.join(QStringLiteral("; ")));
            return false;
        }
        copies->insert(inside[i], local[i]);
    }
    if (l) l->showMessage(QObject::tr("Unpacked to %1: changes there are not saved into the archive")
                              .arg(QDir::toNativeSeparators(*folder)));
    return true;
}

// ------------------------------------------------------------------ external programs

static std::function<void(const QString&, const QStringList&, const QString&)> g_externalHook;
/// tests: programs go here instead of being started
void CommandRegistry::setExternalHook(std::function<void(const QString&, const QStringList&, const QString&)> hook)
{
    g_externalHook = std::move(hook);
}

/// the program word of a line ("quoted" when it has blanks) and what follows it
static bool splitProgram(const QString& line, QString* word, QString* rest)
{
    QString t = line.trimmed();
    ProgramOutput::takeModifier(&t);   // "@output" / "@detach" before the program
    if (t.isEmpty()) return false;
    if (t.startsWith(u'"')) {
        const int end = t.indexOf(u'"', 1);
        if (end < 0) return false;
        *word = t.mid(1, end - 1);
        *rest = t.mid(end + 1);
    } else {
        static const QRegularExpression ws(QStringLiteral("\\s"));
        const int at = t.indexOf(ws);
        *word = at < 0 ? t : t.left(at);
        *rest = at < 0 ? QString() : t.mid(at);
    }
    return !word->isEmpty();
}

/// Whether line is such a program line; the program found goes to *program. Example: isExternalLine("notepad.exe {f}")
bool CommandRegistry::isExternalLine(const QString& line, QString* program)
{
    QString word, rest;
    if (line.contains(u'\n') || !splitProgram(line, &word, &rest) || word.contains(u'{')) return false;
    QString found;
    if (word.contains(u'/') || word.contains(u'\\')) {   // a path: the file itself
        const QFileInfo fi(word);
        if (fi.isFile() && fi.isExecutable()) found = fi.absoluteFilePath();
    } else {
        found = QStandardPaths::findExecutable(word);   // on the PATH; on Windows also with .exe, .bat, ...
    }
    if (found.isEmpty()) return false;
    if (program) *program = found;
    return true;
}

/// the program of the first line if it is one, else ""
QString CommandRegistry::externalProgram(const QString& text)
{
    QString program;
    const QString first = text.trimmed().section(u'\n', 0, 0);
    if (instance().find(first)) return {};
    QString id;
    QVariantMap args;
    if (parseLine(first, &id, &args)) return {};
    return isExternalLine(first, &program) ? program : QString();
}

/// Runs it as the command item.exec {"line": ...} does (parseFunction makes such lines item.exec), in folder
/// workdir; without one in the source folder (a local one; else the home folder).
/// Example: runExternal(l, "notepad.exe a.txt", "C:/Temp")
void CommandRegistry::runExternal(Window* l, const QString& line, const QString& workdir)
{
    QString program, word, rest;
    if (!isExternalLine(line, &program) || !splitProgram(line, &word, &rest)) {
        if (l) l->showMessage(QObject::tr("Unknown command: %1").arg(line));
        return;
    }
    const QStringList args = QProcess::splitCommand(rest.trimmed());
    const FilePane* p = l ? l->source() : nullptr;
    const QString dir = !workdir.isEmpty() ? workdir
                        : p && !Remote::isRemote(p->path()) && QFileInfo(p->path()).isDir() ? p->path() : QDir::homePath();
    if (g_externalHook) { g_externalHook(program, args, dir); return; }
    // console programs write into the Program Output window; the others start on their own
    QString modified = line;
    const ProgramOutput::Mode mode = ProgramOutput::takeModifier(&modified);
    if (mode == ProgramOutput::Mode::Output
        || (mode == ProgramOutput::Mode::Auto && ProgramOutput::isConsoleProgram(program))) {
        ProgramOutput::run(program, args, dir);
        return;
    }
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    proc.setWorkingDirectory(dir);
    if (!proc.startDetached() && l) l->showMessage(QObject::tr("Could not start %1").arg(QDir::toNativeSeparators(program)));
}

// ------------------------------------------------------------------ selection codes {f} {F!} {d?} ...

/// The pattern of a selection code: the letter (f F d D o O), an optional pane (s source, d destination) and
/// an optional ! or ?. Captures 1 the letter, 2 the pane, 3 the sign. Example: matches "{F!}" and "{fd!}"
static const QRegularExpression& selectionCodeRe()
{
    static const QRegularExpression re(QStringLiteral("\\{([fFdDoO])([sd]?)([!?]?)\\}"));
    return re;
}

/// argument values that hold program text, not paths: left alone
static bool isScriptKey(const QString& key)
{
    return key == QLatin1String("code") || key == QLatin1String("script") || key == QLatin1String("source");
}

/// Whether text (or any argument value) holds a selection code. Example: hasSelectionCodes("copy {F!}") is true
bool CommandRegistry::hasSelectionCodes(const QString& text) { return text.contains(selectionCodeRe()); }

/// Every selection code with its description (translated): the source pane's required ones (like {f!}), its
/// optional ones (like {f?}), then the same for the destination ({fd!}, {fd?}): the one list the editors' code
/// menu and the proposals while typing are made from. ({fs!}, the source written out, works too; not listed.)
QList<CommandRegistry::SelectionCode> CommandRegistry::selectionCodes()
{
    static const char* const codes[][2] = {
        {"{f!}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file")},
        {"{F!}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files")},
        {"{d!}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected folder")},
        {"{D!}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected folders")},
        {"{o!}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file or folder")},
        {"{O!}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files and folders")},
        {"{f?}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file, if there is one")},
        {"{F?}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files, if there are any")},
        {"{d?}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected folder, if there is one")},
        {"{D?}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected folders, if there are any")},
        {"{o?}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file or folder, if there is one")},
        {"{O?}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files and folders, if there are any")},
        {"{fd!}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file in the destination")},
        {"{Fd!}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files in the destination")},
        {"{dd!}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected folder in the destination")},
        {"{Dd!}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected folders in the destination")},
        {"{od!}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file or folder in the destination")},
        {"{Od!}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files and folders in the destination")},
        {"{fd?}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file in the destination, if there is one")},
        {"{Fd?}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files in the destination, if there are any")},
        {"{dd?}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected folder in the destination, if there is one")},
        {"{Dd?}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected folders in the destination, if there are any")},
        {"{od?}", QT_TRANSLATE_NOOP("SelectionCodes", "The first selected file or folder in the destination, if there is one")},
        {"{Od?}", QT_TRANSLATE_NOOP("SelectionCodes", "All selected files and folders in the destination, if there are any")},
    };
    QList<SelectionCode> out;
    for (const auto& c : codes)
        out << SelectionCode{QString::fromLatin1(c[0]), QCoreApplication::translate("SelectionCodes", c[1])};
    return out;
}

/// Whether any argument value (or an item of a list value) holds a selection code; script text ("code",
/// "script", "source") is not looked at. Example: hasSelectionCodes({{"to", "{d!}"}}) is true
bool CommandRegistry::hasSelectionCodes(const QVariantMap& args)
{
    for (auto it = args.cbegin(); it != args.cend(); ++it) {
        if (isScriptKey(it.key())) continue;
        const QVariant& v = it.value();
        if (v.typeId() == QMetaType::QString && hasSelectionCodes(v.toString())) return true;
        if (v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList)
            for (const QVariant& e : v.toList())
                if (e.typeId() == QMetaType::QString && hasSelectionCodes(e.toString())) return true;
    }
    return false;
}

/// A pane's selection (or its focused item when nothing is selected); empty without a pane. Used by picked.
static CommandRegistry::Side sideOf(const FilePane* pane)
{
    CommandRegistry::Side s;
    if (!pane) return s;
    s.focused = pane->currentItemPath();
    s.paths = pane->selectedOrCurrentPaths();
    for (const QString& path : std::as_const(s.paths)) s.folders << pane->isFolder(path);
    return s;
}

/// The selections the codes stand for in window l: the source pane's, and the destination's (Window::dest:
/// the other side in dual-pane, else the last used other window).
CommandRegistry::Picked CommandRegistry::picked(Window* l)
{
    return {sideOf(l ? l->source() : nullptr), sideOf(l ? l->dest() : nullptr)};
}

/// What a code stands for, from its match (selectionCodeRe): the pane (none or s: the source, d: the
/// destination), then its letter: f files, d folders, o both; lower case the first one (the focused item
/// when it is of that kind), upper case all of them.
static QStringList pathsFor(const QRegularExpressionMatch& m, const CommandRegistry::Picked& picked)
{
    const QChar letter = m.captured(1).at(0);
    const CommandRegistry::Side& p = m.captured(2) == QLatin1String("d") ? picked.dest : picked.source;
    const char16_t kind = letter.toLower().unicode();
    QStringList of;
    for (int i = 0; i < p.paths.size(); ++i)
        if (kind == u'o' || (kind == u'd') == p.folders.value(i)) of << p.paths.at(i);
    if (letter.isUpper() || of.isEmpty()) return of;
    return {of.contains(p.focused) ? p.focused : of.first()};
}

/// A path as written into a command line: local paths with the system's separators, sftp:// URLs as they are.
static QString shownPath(const QString& path) { return Remote::isRemote(path) ? path : QDir::toNativeSeparators(path); }
/// s in quotes when it holds a blank or tab, else as it is. Example: quotedIfBlank("My Files") == "\"My Files\""
static QString quotedIfBlank(const QString& s) { return s.contains(u' ') || s.contains(u'\t') ? u'"' + s + u'"' : s; }

/// The message when a required code has nothing to stand for, by its letter (file, folder, either) and pane
/// (translated). Example: missingText("{f!}") == "Select a file first: the command needs one ({f!})."
static QString missingText(const QRegularExpressionMatch& m)
{
    const QString code = m.captured(0);
    const QChar k = m.captured(1).at(0).toLower();
    if (m.captured(2) == QLatin1String("d")) {
        if (k == u'f') return QObject::tr("Select a file in the destination first: the command needs one (%1).").arg(code);
        if (k == u'd') return QObject::tr("Select a folder in the destination first: the command needs one (%1).").arg(code);
        return QObject::tr("Select a file or folder in the destination first: the command needs one (%1).").arg(code);
    }
    if (k == u'f') return QObject::tr("Select a file first: the command needs one (%1).").arg(code);
    if (k == u'd') return QObject::tr("Select a folder first: the command needs one (%1).").arg(code);
    return QObject::tr("Select a file or folder first: the command needs one (%1).").arg(code);
}

/// Fills the codes in *text from p (quote: paths with blanks get quotes, for command lines).
/// False and *error when a required code has nothing to stand for (then *text is unchanged).
bool CommandRegistry::expandSelectionCodes(QString* text, const Picked& p, bool quote, QString* error)
{
    QString out;
    qsizetype last = 0;
    auto it = selectionCodeRe().globalMatch(*text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += QStringView(*text).mid(last, m.capturedStart() - last);
        last = m.capturedEnd();
        const QStringList paths = pathsFor(m, p);
        if (paths.isEmpty() && m.captured(3) != QLatin1String("?")) {
            if (error) *error = missingText(m);
            return false;
        }
        QStringList words;
        for (const QString& s : paths) words << (quote || paths.size() > 1 ? quotedIfBlank(shownPath(s)) : shownPath(s));
        out += words.join(u' ');
    }
    out += QStringView(*text).mid(last);
    *text = out;
    return true;
}

/// The same for each argument value; a value that is exactly {F}, {D} or {O} becomes a list.
bool CommandRegistry::expandSelectionCodes(QVariantMap* args, const Picked& p, QString* error)
{
    // a value that is only one code: the path itself (no quotes), and a list for {F} {D} {O}
    auto one = [&](const QString& v, QVariantList* into) -> bool {
        const QRegularExpressionMatch m = selectionCodeRe().match(v);
        if (m.hasMatch() && m.capturedStart() == 0 && m.capturedLength() == v.size()) {
            const QStringList paths = pathsFor(m, p);
            if (paths.isEmpty() && m.captured(3) != QLatin1String("?")) {
                if (error) *error = missingText(m);
                return false;
            }
            for (const QString& s : paths) *into << shownPath(s);
            return true;
        }
        QString t = v;
        if (!expandSelectionCodes(&t, p, false, error)) return false;
        *into << t;
        return true;
    };
    for (auto it = args->begin(); it != args->end(); ++it) {
        if (isScriptKey(it.key())) continue;
        QVariant& v = it.value();
        if (v.typeId() == QMetaType::QString) {
            const QString s = v.toString();
            if (!hasSelectionCodes(s)) continue;
            QVariantList got;
            if (!one(s, &got)) return false;
            const QRegularExpressionMatch m = selectionCodeRe().match(s);
            const bool plural = m.capturedStart() == 0 && m.capturedLength() == s.size() && m.captured(1).at(0).isUpper();
            v = plural ? QVariant(got) : QVariant(got.value(0).toString());
        } else if (v.typeId() == QMetaType::QVariantList || v.typeId() == QMetaType::QStringList) {
            QVariantList got;
            for (const QVariant& e : v.toList()) {
                if (e.typeId() != QMetaType::QString) { got << e; continue; }
                if (!one(e.toString(), &got)) return false;
            }
            v = got;
        }
    }
    return true;
}

/// Every line; false (and *error) if a required code has nothing to stand for (nothing may run then).
/// Program lines (item.exec) get items inside an archive as copies unpacked into a temp folder
/// (unpackForPrograms), and run in that folder when the source pane shows an archive; other commands get the
/// archive paths themselves (a copy job reads them from the archive).
bool CommandRegistry::expandSelectionCodes(QList<FunctionLine>* lines, Window* l, QString* error)
{
    bool any = false;
    for (const FunctionLine& f : std::as_const(*lines)) any = any || hasSelectionCodes(f.args);
    if (!any) return true;
    const Picked p = picked(l);
    // what the codes of the program lines stand for, unpacked once for all of them
    QStringList forPrograms;
    for (const FunctionLine& f : std::as_const(*lines)) {
        if (f.id != QLatin1String(Cmd::ItemExec)) continue;
        auto it = selectionCodeRe().globalMatch(f.args.value(QStringLiteral("line")).toString());
        while (it.hasNext()) forPrograms += pathsFor(it.next(), p);
    }
    QHash<QString, QString> copies;
    QString unpackedIn;
    if (!unpackForPrograms(l, forPrograms, &copies, &unpackedIn, error)) return false;
    Picked local = p;
    for (Side* s : {&local.source, &local.dest}) {
        for (QString& path : s->paths) path = copies.value(path, path);
        s->focused = copies.value(s->focused, s->focused);
    }
    const FilePane* source = l ? l->source() : nullptr;
    const bool inArchive = !unpackedIn.isEmpty() && source && source->isArchive();
    for (FunctionLine& f : *lines) {
        if (f.id == QLatin1String(Cmd::ItemExec)) {   // a program's command line: paths with blanks get quotes
            QString line = f.args.value(QStringLiteral("line")).toString();
            if (!expandSelectionCodes(&line, local, true, error)) return false;
            f.args[QStringLiteral("line")] = line;
            if (inArchive) f.args[QStringLiteral("workdir")] = unpackedIn;
        } else if (!expandSelectionCodes(&f.args, p, error)) {
            return false;
        }
    }
    return true;
}

/// Every command, sorted by id (the editors' command lists).
QList<const Command*> CommandRegistry::all() const
{
    QList<const Command*> v;
    for (auto it = m_cmds.cbegin(); it != m_cmds.cend(); ++it) v << &it.value();
    std::sort(v.begin(), v.end(), [](const Command* a, const Command* b) { return a->id < b->id; });
    return v;
}

/// Creates the QAction of a button or menu entry for window: id is a command id, a one-line command,
/// a function or a program line; text and icon come from the command unless overridden. The action is
/// owned by window. Example: createAction("nav.up", {}, window)
QAction* CommandRegistry::createAction(const QString& id, const QVariantMap& args, Window* l,
                                       const QString& textOverride, const QString& iconOverride)
{
    auto* a = new QAction(l);
    const Command* c = find(id);
    // several lines run one after the other (the item's own args are not used); a program's command line
    // ("echo.exe {F!}") is a function of one line
    QString probeId;
    QVariantMap probeArgs;
    if (!c && (isFunction(id) || (!parseLine(id, &probeId, &probeArgs) && isExternalLine(id)))) {
        QList<FunctionLine> lines;
        QString err;
        if (!parseFunction(id, &lines, &err)) {
            a->setText(textOverride.isEmpty() ? id.section(u'\n', 0, 0).trimmed() : textOverride);
            a->setToolTip(err);
            a->setEnabled(false);
            l->registerAction(a);
            return a;
        }
        const Command* lead = find(lines.first().id);   // name and icon, unless the item has its own
        const QString program = lead->id == QLatin1String(Cmd::ItemExec) ? externalProgram(id) : QString();
        a->setText(!textOverride.isEmpty() ? textOverride : program.isEmpty() ? lead->text : QFileInfo(program).completeBaseName());
        a->setToolTip(program.isEmpty() ? a->text() : id.section(u'\n', 0, 0).trimmed());
        QIcon icon = Icons::get(iconOverride);
        if (icon.isNull() && !program.isEmpty()) icon = QFileIconProvider().icon(QFileInfo(program));   // the program's own
        if (icon.isNull()) icon = Icons::get(lead->iconName);
        if (!icon.isNull()) a->setIcon(icon);
        QObject::connect(a, &QAction::triggered, l, [l, lines] { runFunction(l, lines); });
        l->registerAction(a);
        return a;
    }
    QVariantMap lineArgs;
    QString lineId;
    if (!c && parseLine(id, &lineId, &lineArgs)) {   // "Copy MOVE TO=..." written as the command
        c = find(lineId);
        for (auto it = args.cbegin(); it != args.cend(); ++it) lineArgs.insert(it.key(), it.value());
        QAction* made = createAction(lineId, lineArgs, l, textOverride, iconOverride);
        delete a;
        return made;
    }
    if (!c) {
        a->setText(textOverride.isEmpty() ? id : textOverride);
        a->setToolTip(QObject::tr("Unknown command: %1").arg(id));
        a->setEnabled(false);
        l->registerAction(a);
        return a;
    }
    a->setProperty("commandId", id);   // lets the window find actions that mirror pane state
    a->setText(textOverride.isEmpty() ? c->text : textOverride);
    a->setToolTip(a->text());
    // the item's own icon (a picture file or a theme name) wins; one that cannot be found falls back
    QIcon icon = Icons::get(iconOverride);
    if (icon.isNull()) icon = Icons::get(c->iconName);
    if (!icon.isNull()) a->setIcon(icon);

    auto fn = c->run;
    if (c->checkable) {
        a->setCheckable(true);
        QObject::connect(a, &QAction::toggled, l, [fn, l, args](bool on) {
            QVariantMap m = args;
            m["checked"] = on;
            fn(l, m);
        });
    } else {
        // through runFunction: it fills the selection codes ({f!}, {D}, ...) first
        QObject::connect(a, &QAction::triggered, l, [l, id, args] { runFunction(l, {FunctionLine{id, args, 0}}); });
    }
    l->registerAction(a);
    return a;
}

// ------------------------------------------------------------------ command handlers (see CommandList.h)

// --- application / window / tabs ---
/// app.quit: closes every window, then Directory Maestro ends (also when it would keep running in the tray).
void CmdRun::AppQuit(Window*, Args)
{
    Tray::quit();
}

/// window.new: opens a new window at the source pane's folder (the home folder without one).
void CmdRun::WindowNew(Window* l, Args)
{
    Window::openNew(l->source() ? l->source()->path() : QDir::homePath());
}

/// window.close: closes window l.
void CmdRun::WindowClose(Window* l, Args)
{
    l->close();
}

/// tab.new: a new tab at the source pane's folder (the home folder without one).
void CmdRun::TabNew(Window* l, Args)
{
    l->newTab(l->source() ? l->source()->path() : QDir::homePath());
}

/// tab.close: closes the current tab.
void CmdRun::TabClose(Window* l, Args)
{
    l->closeCurrentTab();
}

/// tab.rename: names the current tab; asks for the name unless args has "name". Empty or the folder's name:
/// the tab shows its folder's name again. On the tab's context menu (a right-click makes that tab current first).
/// Example: tab.rename NAME=Projects
void CmdRun::TabRename(Window* l, Args a)
{
    FolderTab* t = l->currentTab();
    if (!t) return;
    QString name = a.value("name").toString();
    if (!a.contains("name")) {
        bool ok = false;
        name = QInputDialog::getText(l, QObject::tr("Rename Tab"),
                                     QObject::tr("Tab name (empty: the folder's name):"), QLineEdit::Normal,
                                     t->label().isEmpty() ? t->folderName() : t->label(), &ok);
        if (!ok) return;
    }
    name = name.trimmed();
    t->setLabel(name == t->folderName() ? QString() : name);
}

/// tab.resetName: the current tab shows its folder's name again.
void CmdRun::TabResetName(Window* l, Args)
{
    if (FolderTab* t = l->currentTab()) t->setLabel(QString());
}

/// tab.duplicate: a copy of the current tab (folder and name, not locked) right after it.
void CmdRun::TabDuplicate(Window* l, Args)
{
    FolderTab* t = l->currentTab();
    if (!t) return;
    auto* copy = new FolderTab(t->pane()->path(), l->showHidden());
    copy->setLabel(t->label());   // the copy is not locked: it is the one to wander off with
    l->adoptTab(copy, l->tabs()->indexOf(t) + 1);
}

/// tab.lock: locks the current tab or unlocks it; {"on": true|false} sets it, without it toggles. A locked
/// tab can't be closed and keeps its folder: going somewhere else from it opens a new tab.
void CmdRun::TabLock(Window* l, Args a)
{
    FolderTab* t = l->currentTab();
    if (!t) return;
    t->setLocked(a.contains("on") ? a.value("on").toBool() : !t->isLocked());
}

/// tab.closeOthers: closes every tab but the current one; locked tabs stay.
void CmdRun::TabCloseOthers(Window* l, Args)
{
    FolderTab* keep = l->currentTab();
    for (int i = l->tabs()->count() - 1; i >= 0; --i) {
        auto* t = qobject_cast<FolderTab*>(l->tabs()->widget(i));
        if (t && t != keep && !t->isLocked()) emit l->tabs()->tabCloseRequested(i);
    }
}

/// tab.closeRight: closes the tabs right of the current one; locked tabs stay.
void CmdRun::TabCloseRight(Window* l, Args)
{
    const int from = l->tabs()->currentIndex();
    for (int i = l->tabs()->count() - 1; i > from; --i) {
        auto* t = qobject_cast<FolderTab*>(l->tabs()->widget(i));
        if (t && !t->isLocked()) emit l->tabs()->tabCloseRequested(i);
    }
}

/// tab.contextMenu: shows the current tab's context menu ("tab" in context_menus.json).
void CmdRun::TabContextMenu(Window* l, Args)
{
    FolderTab* t = l->currentTab();
    if (!t) return;
    // the entries come from context_menus.json ("tab"; Customize Toolbars > Context Menus)
    QMenu* m = ContextMenu::buildForTab(l, t, l);
    m->setAttribute(Qt::WA_DeleteOnClose);
    InternalCommands::popupMenu(m);
}

// --- layout ---
/// layout.single: one pane per tab.
void CmdRun::LayoutSingle(Window* l, Args)
{
    l->setDual(false);
}

/// layout.dual: two panes side by side.
void CmdRun::LayoutDual(Window* l, Args)
{
    l->setDual(true);
}

/// layout.toggleDual: switches between one and two panes.
void CmdRun::LayoutToggleDual(Window* l, Args)
{
    l->setDual(!l->isDual());
}

/// layout.folderToOther: dual layout on, and the other side's current tab goes to the SOURCE pane's folder
/// (from the left pane to the right one, from the right one to the left).
void CmdRun::LayoutFolderToOther(Window* l, Args)
{
    l->folderToOther();
}

/// layout.swapPanes: the two sides' current tabs exchange their folders (dual layout only).
void CmdRun::LayoutSwapPanes(Window* l, Args)
{
    l->swapPanes();
}

/// layout.syncNavigation: synchronized navigation on or off ({"checked": true|false}; without it toggles).
/// While on, a folder opened on one side is opened on the other one too (Window::followOtherSide).
void CmdRun::LayoutSyncNavigation(Window* l, Args a)
{
    l->setSyncNavigation(a.contains("checked") ? a.value("checked").toBool() : !l->syncNavigation());
}

// --- navigation (always acts on the SOURCE pane) ---
/// nav.up: the source pane goes to the folder above.
void CmdRun::NavUp(Window* l, Args)
{
    if (auto* p = l->source()) p->goUp();
}

/// nav.back: the source pane goes back in its history.
void CmdRun::NavBack(Window* l, Args)
{
    if (auto* p = l->source()) p->goBack();
}

/// nav.forward: the source pane goes forward in its history.
void CmdRun::NavForward(Window* l, Args)
{
    if (auto* p = l->source()) p->goForward();
}

/// nav.home: the source pane goes to the home folder.
void CmdRun::NavHome(Window* l, Args)
{
    if (auto* p = l->source()) p->goTo(QDir::homePath());
}

/// nav.refresh: the source pane reads its folder again.
void CmdRun::NavRefresh(Window* l, Args)
{
    if (auto* p = l->source()) p->refresh();
}

/// nav.root: the source pane goes to the file system's root folder.
void CmdRun::NavRoot(Window* l, Args)
{
    if (auto* p = l->source()) p->goTo(QDir::rootPath());
}

/// `nav.goto <folder> [SELECT=<item>]`: the item is selected once the folder is read (e.g. "Open Location"
/// in find results: nav.goto {targetDir} SELECT={target})
void CmdRun::NavGoto(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    p->goTo(a.value("path").toString());
    const QString select = a.value("select").toString();
    if (!select.isEmpty()) p->selectPath(select);
}

/// item.open: opens the focused item of the source pane (a folder: goes into it; a file: its application).
void CmdRun::ItemOpen(Window* l, Args)
{
    if (auto* p = l->source()) p->openCurrent();
}

/// item.contextMenu: the right-click menu of the selected items: Explorer's on Windows, Directory Maestro's
/// own elsewhere or with {"native": false}.
void CmdRun::ItemContextMenu(Window* l, Args a)
{
    ContextMenu::showForSelection(l, a.value("native", true).toBool());
}

/// folder.contextMenu: the right-click menu of the source pane's folder itself (empty space in the list);
/// Explorer's on Windows, Directory Maestro's own elsewhere or with {"native": false}.
void CmdRun::FolderContextMenu(Window* l, Args a)
{
    ContextMenu::showForFolder(l, a.value("native", true).toBool());
}

/// Starts a program for the focused item, e.g. from a file type's mouse button:
/// {"program": "notepad.exe", "arguments": ["{path}"], "workdir": "{dir}"}. Without a program the
/// item opens in its default application. The program runs on its own (not waited for). Items inside an
/// archive are unpacked into a temp folder first (unpackForPrograms): the program gets those copies, and
/// {dir} is that folder.
void CmdRun::ItemRun(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    QString focused = p->currentItemPath().isEmpty() ? p->selectedOrCurrentPaths().value(0) : p->currentItemPath();
    QStringList selected = p->selectedOrCurrentPaths();
    const QString program = a.value("program").toString();
    QStringList args;
    const QVariant spec = a.value("arguments", QStringList{QStringLiteral("{path}")});
    if (spec.typeId() == QMetaType::QString) args = QProcess::splitCommand(spec.toString());
    else args = spec.toStringList();
    {   // the whole selection only when {paths} stands for it
        const bool all = !program.isEmpty() && args.contains(QStringLiteral("{paths}"));
        QHash<QString, QString> copies;
        QString folder, error;
        if (!unpackForPrograms(l, all ? selected + QStringList{focused} : QStringList{focused}, &copies, &folder, &error)) {
            l->showMessage(error);
            return;
        }
        focused = copies.value(focused, focused);
        for (QString& s : selected) s = copies.value(s, s);
    }
    if (program.isEmpty()) {
        if (!focused.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(focused));
        return;
    }
    const FilePane* d = l->dest();
    args = CommandRegistry::expandRunArguments(args, focused, selected, d ? d->path() : QString());
    QString dir = CommandRegistry::expandRunArguments({a.value("workdir", QStringLiteral("{dir}")).toString()}, focused, {}, {}).value(0);
    if (dir.isEmpty()) dir = p->isResults() ? Vfs::parentOf(focused) : p->path();   // find results: the item's folder
    if (!QProcess::startDetached(program, args, dir))
        l->showMessage(QObject::tr("Could not start %1").arg(program));
}

/// A program's command line, as typed in a button or a function: "echo.exe {F!}" (see isExternalLine).
/// Selection codes are filled before it runs (runFunction); "workdir" (set there for items unpacked from an
/// archive) is the folder it runs in.
void CmdRun::ItemExec(Window* l, Args a)
{
    CommandRegistry::runExternal(l, a.value("line").toString(), a.value("workdir").toString());
}

/// item.toggleExpand: in the recursive view opens or closes the focused folder; elsewhere like item.open.
void CmdRun::ItemToggleExpand(Window* l, Args)
{
    if (auto* p = l->source()) p->toggleExpandCurrent();
}

// --- edit / view ---
/// edit.selectAll: selects every item of the source pane.
void CmdRun::EditSelectAll(Window* l, Args)
{
    if (auto* p = l->source()) p->selectAll();
}

/// edit.invertSelection: selects the items not selected, and unselects the others.
void CmdRun::EditInvertSelection(Window* l, Args)
{
    if (auto* p = l->source()) p->invertSelection();
}

/// view.showHidden: shows hidden files ({"checked": true}) or hides them, in every pane of window l.
void CmdRun::ViewShowHidden(Window* l, Args a)
{
    l->setShowHidden(a.value("checked").toBool());
}

/// view.preview: shows or hides the preview pane; {"checked": true|false} sets it, without it toggles.
void CmdRun::ViewPreview(Window* l, Args a)
{
    l->setPreviewVisible(a.contains("checked") ? a.value("checked").toBool() : l->previewDock()->isHidden());
}

/// Window > Folder Tree: a window of its own that follows the SOURCE folder (FolderTreeWindow.h)
void CmdRun::ViewFolderTree(Window* l, Args)
{
    FolderTreeWindow::showWindow(l);
}

/// Settings > Lock Toolbars: no grips, toolbars stay where they are (Preferences > Toolbars too)
void CmdRun::ViewLockToolbars(Window*, Args a)
{
    DisplayConfig c = DisplayConfig::load();
    c.lockToolbars = a.contains("checked") ? a.value("checked").toBool() : !c.lockToolbars;
    DisplayConfig::save(c);
    c.applyGlobal();
    Window::applyDisplayToAll(c);
}

/// file.newFolder: a new folder in the source pane's folder (local or SFTP; not in archives or find results).
/// Asks for the name unless args has "name"; "a\b\c" (or a/b/c) creates the folders inside each other.
/// {"go": true} goes into it afterwards, else it is selected. Logged, and can be undone.
/// Example: file.newFolder NAME=Backup GO
void CmdRun::FileNewFolder(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    if (p->isArchive()) { l->showMessage(Archive::readOnlyMessage()); return; }
    if (p->isResults()) { l->showMessage(FindResults::notAFolderMessage()); return; }
    bool ok = a.contains("name");
    QString name = a.value("name").toString();
    if (!ok) name = QInputDialog::getText(l, QObject::tr("New Folder"),
                                          QObject::tr("Name (a\\b\\c creates the folders inside each other):"),
                                          QLineEdit::Normal, QString(), &ok);
    if (!ok) return;
    // "a\b\c" or "a/b/c": the folders inside each other, the missing ones are created
    QStringList parts;
#ifdef Q_OS_WIN
    static const QRegularExpression sep(QStringLiteral("[/\\\\]"));   // \ and / on Windows
#else
    static const QRegularExpression sep(QStringLiteral("/"));          // a \ is part of a name elsewhere
#endif
    for (const QString& s : name.split(sep, Qt::SkipEmptyParts))
        if (!s.trimmed().isEmpty()) parts << s.trimmed();
    if (parts.isEmpty()) return;
    if (parts.contains(QStringLiteral(".")) || parts.contains(QStringLiteral(".."))) {
        l->showMessage(QObject::tr("A folder name cannot be \".\" or \"..\""));
        return;
    }
    const QString shown = parts.join(QLatin1Char('/'));
    if (Remote::isRemote(p->path())) {
        const QString url = Remote::join(p->path(), shown);
        QStringList levels;   // every level, outermost first: made one after the other
        for (int i = 1; i <= parts.size(); ++i) levels << Remote::Location::parse(Remote::join(p->path(), parts.mid(0, i).join('/'))).path;
        runRemote(l, url, QObject::tr("Could not create folder \"%1\"").arg(shown),
                  [url, levels](Remote::Connection* c, const QString&, QString* err) {
                      bool done = true, made = false;
                      for (const QString& level : levels) {
                          if (c->lstat(level)) continue;   // there already
                          if (!c->mkdir(level, err)) { done = false; break; }
                          made = true;
                      }
                      if (done && !made) { *err = QObject::tr("it already exists"); done = false; }
                      FileLog::add(QStringLiteral("newFolder"), QString(), url, done ? QStringLiteral("ok") : QStringLiteral("failed"), done ? QString() : *err);
                      return done;
                  });
        return;
    }
    const QString made = QDir::cleanPath(QDir(p->path()).filePath(shown));
    QList<QPair<QString, QString>> created;   // for Undo: the new levels, innermost first
    for (int i = parts.size(); i >= 1; --i) {
        const QString level = QDir::cleanPath(QDir(p->path()).filePath(parts.mid(0, i).join('/')));
        if (!QFileInfo::exists(level)) created << qMakePair(QString(), level);
    }
    const bool done = !created.isEmpty() && QDir(p->path()).mkpath(shown);
    FileLog::add(QStringLiteral("newFolder"), QString(), made, done ? QStringLiteral("ok") : QStringLiteral("failed"));
    if (!done) {
        l->showMessage(created.isEmpty() ? QObject::tr("\"%1\" already exists").arg(shown)
                                         : QObject::tr("Could not create folder \"%1\"").arg(shown));
        return;
    }
    Undo::push(Undo::make(Undo::NewFolder, created));
    if (a.value("go").toBool()) p->goTo(made);
    else p->selectPath(QDir::cleanPath(QDir(p->path()).filePath(parts.first())));   // the one in this folder
}

// --- settings ---
/// Opens the folder with setup.json and the toolbar_*.json files (creating them if needed).
void CmdRun::SettingsEditToolbars(Window* l, Args)
{
    const QString path = ToolbarBuilder::ensureUserConfig();
    if (path.isEmpty()) { l->showMessage(QObject::tr("Cannot create the user configuration files")); return; }
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

/// Deferred with a 0 ms timer: the toolbars/menus that triggered the command are about to be deleted.
void CmdRun::SettingsReloadToolbars(Window* l, Args)
{
    QTimer::singleShot(0, l, [l] { l->reloadToolbars(); });
}

/// settings.customizeToolbars: opens Customize Toolbars (deferred: the menu that ran it may be rebuilt).
void CmdRun::SettingsCustomizeToolbars(Window* l, Args)
{
    QTimer::singleShot(0, l, [l] { l->openToolbarEditor(); });
}

/// view.recursive: shows the items of all subfolders too ({"checked": true}) or only the folder's own.
void CmdRun::ViewRecursive(Window* l, Args a)
{
    if (auto* p = l->source()) p->setRecursive(a.value("checked").toBool());
}

/// Opens the filter bar of the SOURCE pane; args: {"text": "*.txt"} to start with a filter.
void CmdRun::ViewFilter(Window* l, Args a)
{
    if (auto* p = l->source()) p->openFilterBar(a.contains("text") ? a.value("text").toString() : QString());
}

/// view.foldersFirst: folders sorted before files ({"checked": true}) or mixed with them.
void CmdRun::ViewFoldersFirst(Window* l, Args a)
{
    if (auto* p = l->source()) p->setFoldersFirst(a.value("checked").toBool());
}

/// view.mode: the view of the source pane, {"mode": "details"|"list"|"icons"|"thumbnails"} and the
/// thumbnail size {"size": 160}. Example: view.mode thumbnails SIZE=200
void CmdRun::ViewMode(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    if (a.contains("size")) p->setThumbnailSize(a.value("size").toInt());
    if (a.contains("mode")) p->setViewMode(a.value("mode").toString());
}

/// view.sortBy: sorts the source pane by a column, {"column": "size", "order": "ascending"|"descending"};
/// without "order" a second click reverses. Example: view.sortBy size ORDER=descending
void CmdRun::ViewSortBy(Window* l, Args a)
{
    FilePane* p = l->source();
    if (!p) return;
    const QString o = a.value("order").toString();
    p->sortBy(a.value("column", QStringLiteral("name")).toString(), o == "ascending" ? 0 : o == "descending" ? 1 : -1);
}

/// settings.preferences: opens Preferences, at {"page": "..."} if given (deferred, like Customize Toolbars).
void CmdRun::SettingsPreferences(Window* l, Args a)
{
    const QString page = a.value("page").toString();
    QTimer::singleShot(0, l, [l, page] { l->openPreferences(page); });
}

/// Writes the display section of the config (args: {"display": {...}}) and applies it everywhere.
void CmdRun::SettingsSaveDisplay(Window* l, Args a)
{
    const DisplayConfig c = DisplayConfig::fromJson(QJsonObject::fromVariantMap(a.value("display").toMap()));
    if (!DisplayConfig::save(c)) { l->showMessage(QObject::tr("Could not write the configuration")); return; }
    c.applyGlobal();   // the program-wide parts too (colours, drag picture, aliases, ...), as Preferences does
    Window::applyDisplayToAll(c);
    l->showMessage(QObject::tr("Display settings saved"));
}

/// view.jobs: shows the job queue of window l.
void CmdRun::ViewJobs(Window* l, Args)
{
    l->showJobs();
}

/// file.find: Ctrl+F. Without arguments it opens the preview's find bar when the focus is in the preview (or
/// File Find is open and the focus is not in a file list), else File Find. {"path"} sets the folder, {"name"}
/// (and {"text"}) fills it in and starts at once. Example: file.find *.txt
void CmdRun::FileFind(Window* l, Args a)
{
    // Ctrl+F (no arguments): find in the preview when the focus is in the preview, or when File Find is
    // open already and the focus is not in a file display (clicked into a file list: File Find)
    if (a.isEmpty()) {
        PreviewPane* pv = l->preview();
        QWidget* focus = QApplication::focusWidget();
        const bool inPreview = pv && focus && pv->isAncestorOf(focus);
        const bool findOpen = l->findPanel() && l->findPanel()->isVisible();
        bool inFileView = false;
        for (QWidget* w = focus; w && !inFileView; w = w->parentWidget())
            inFileView = qobject_cast<FileView*>(w) || qobject_cast<FileIconView*>(w);
        if (pv && pv->isVisible() && pv->canFind() && (inPreview || (findOpen && !inFileView))) { pv->openFind(); return; }
    }
    FindPanel* f = l->showFind();
    if (a.contains("path")) f->setFolder(a.value("path").toString());
    if (a.contains("name")) { f->setPattern(a.value("name").toString(), a.value("text").toString()); f->start(); }
}

/// view.fileLog: opens Tools > Log at the "File Actions" tab.
void CmdRun::ViewFileLog(Window*, Args)
{
    FileLogWindow::showWindow(FileLogWindow::FileActions);
}

/// view.output: opens Tools > Log at the "Output" tab (messages, script output).
void CmdRun::ViewOutput(Window*, Args)
{
    FileLogWindow::showWindow(FileLogWindow::Output);
}

// --- items: what double-click / Enter can run (configurable in Preferences > Mouse) ---
/// For the "open" commands of double-click / Enter (Preferences > Mouse): the focused item of the source pane
/// is a folder: onFolder(l, folder) runs; a file: it opens in its application. Nothing focused: nothing.
static void folderOrOpen(Window* l, const std::function<void(Window*, const QString&)>& onFolder)
{
    FilePane* p = l->source();
    if (!p) return;
    const QString item = p->currentItemPath();
    if (item.isEmpty()) return;
    if (p->currentIsDir()) onFolder(l, item);
    else p->openCurrent();
}

/// item.openInNewTab: the focused folder in a new tab (a file opens).
void CmdRun::ItemOpenInNewTab(Window* l, Args)
{
    folderOrOpen(l, [](Window* l, const QString& dir) { l->newTab(dir); });
}

/// item.openInNewWindow: the focused folder in a new window (a file opens).
void CmdRun::ItemOpenInNewWindow(Window* l, Args)
{
    folderOrOpen(l, [](Window*, const QString& dir) { Window::openNew(dir); });
}

/// item.openInDest: the focused folder in the destination pane (no destination: a new tab; a file opens).
void CmdRun::ItemOpenInDest(Window* l, Args)
{
    folderOrOpen(l, [](Window* l, const QString& dir) {
        if (FilePane* d = l->dest()) d->goTo(dir);
        else l->newTab(dir);   // no destination anywhere: a new tab is the next best thing
    });
}

/// view.details, view.list, view.smallIcons, view.thumbnails: the view of the source pane, like radio
/// buttons (a click never turns one off).
void CmdRun::ViewDetails(Window* l, Args) { if (auto* p = l->source()) p->setViewMode(QStringLiteral("details")); }
/// view.list: see view.details.
void CmdRun::ViewList(Window* l, Args) { if (auto* p = l->source()) p->setViewMode(QStringLiteral("list")); }
/// view.smallIcons: see view.details.
void CmdRun::ViewSmallIcons(Window* l, Args) { if (auto* p = l->source()) p->setViewMode(QStringLiteral("icons")); }
/// view.thumbnails: see view.details.
void CmdRun::ViewThumbnails(Window* l, Args) { if (auto* p = l->source()) p->setViewMode(QStringLiteral("thumbnails")); }

/// Adds every command of CommandList.h, then one per script file (called once at start, before any window is built).
void CommandRegistry::registerBuiltins()
{
    struct Entry {
        const char* id;
        const char* text;
        const char* icon;
        int flags;
        CommandArgs args;
        void (*run)(Window*, const QVariantMap&);
    };
    auto words = [](const char* list) { return QString::fromLatin1(list).split(u' ', Qt::SkipEmptyParts); };
#define NOARGS ARGS("", "", "", "", "")
#define ARGS(main, rest, switches, keys, example) \
    CommandArgs{QStringLiteral(main), QStringLiteral(rest), words(switches), words(keys), QStringLiteral(example)}
#define CMD(name, id, text, icon, flags, args) {id, text, icon, CommandFlags::flags, args, &CmdRun::name},
    const Entry entries[] = {
#include "CommandList.h"
    };
#undef CMD
#undef ARGS
#undef NOARGS
    for (const Entry& e : entries)
        add(Command{QString::fromLatin1(e.id), QCoreApplication::translate("Commands", e.text), QString::fromLatin1(e.icon),
                     (e.flags & CommandFlags::Checkable) != 0, e.run, e.args});
    Scripting::registerCommands();   // one command per script file
}

/// The editors' group of a command, from its id prefix (translated). Example: category("file.copy") == "File/Folder Actions"
QString CommandRegistry::category(const QString& id)
{
    const QString prefix = id.section('.', 0, 0);
    if (prefix == "file" || prefix == "item" || prefix == "folder") return QObject::tr("File/Folder Actions");
    if (prefix == "edit") return QObject::tr("Selection");
    if (prefix == "nav") return QObject::tr("Navigation");
    if (prefix == "view" || prefix == "layout") return QObject::tr("View");
    if (prefix == "tab" || prefix == "window") return QObject::tr("Tabs and Windows");
    if (prefix == "script") return QObject::tr("Scripts");
    if (!id.contains('.')) return QObject::tr("Internal Commands");
    return QObject::tr("General");
}

/// All groups in display order, without "All" (the editors' group list).
QStringList CommandRegistry::categories()
{
    return {QObject::tr("File/Folder Actions"), QObject::tr("Selection"), QObject::tr("Navigation"),
            QObject::tr("View"), QObject::tr("Tabs and Windows"), QObject::tr("Scripts"), QObject::tr("Internal Commands"), QObject::tr("General")};
}

/// item.run: fills {path} {name} {stem} {ext} {dir} {dest} in each argument from the focused item;
/// an argument that is exactly {paths} becomes one argument per selected item. Paths in native form.
/// Example: expandRunArguments({"{stem}.bak"}, "C:/a/b.txt", {}, "") == {"b.bak"}
QStringList CommandRegistry::expandRunArguments(const QStringList& args, const QString& focused,
                                                const QStringList& selected, const QString& dest)
{
    const QFileInfo fi(focused);
    const QString name = fi.fileName();
    const int dot = name.lastIndexOf('.');
    const QList<QPair<QString, QString>> codes{
        {"{path}", QDir::toNativeSeparators(fi.absoluteFilePath())},
        {"{name}", name},
        {"{stem}", dot > 0 ? name.left(dot) : name},
        {"{ext}", dot > 0 ? name.mid(dot + 1) : QString()},
        {"{dir}", QDir::toNativeSeparators(fi.absolutePath())},
        {"{dest}", QDir::toNativeSeparators(dest)},
    };
    QStringList out;
    for (const QString& a : args) {
        if (a == QLatin1String("{paths}")) {
            for (const QString& s : selected) out << QDir::toNativeSeparators(s);
            continue;
        }
        QString v = a;
        if (!focused.isEmpty())
            for (const auto& c : codes) v.replace(c.first, c.second);
        else
            v.replace(QLatin1String("{dest}"), QDir::toNativeSeparators(dest));
        out << v;
    }
    return out;
}
