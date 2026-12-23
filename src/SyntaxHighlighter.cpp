// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "SyntaxHighlighter.h"
#include "ButtonStyle.h"
#include <QApplication>
#include <QFileInfo>
#include <QHash>
#include <QPalette>
#include <QTextDocument>
#include <QTextLayout>

namespace {

using RE = QRegularExpression;

// What gets coloured: plain rules first, then the "scanner" (strings and line comments, matched left to
// right so that a // inside a string stays a string), then block comments across lines.
struct Def {
    QList<QPair<QString, QString>> rules;     // pattern, role ("function" etc.); group 1 if the pattern has one
    QList<QPair<QString, QString>> scanner;   // pattern, role
    QString blockStart, blockEnd, blockRole = QStringLiteral("comment");
    bool caseInsensitive = false;
};

QString words(const char* list)
{
    return QStringLiteral("\\b(?:") + QString::fromLatin1(list).simplified().replace(' ', '|') + QStringLiteral(")\\b");
}

const QString kNumber = QStringLiteral("\\b(?:0[xX][0-9a-fA-F']+|0[bB][01']+|\\d[\\d']*(?:\\.\\d*)?(?:[eE][+-]?\\d+)?)[uUlLfF]*\\b");
const QString kDq = QStringLiteral("\"(?:[^\"\\\\]|\\\\.)*\"?");
const QString kSq = QStringLiteral("'(?:[^'\\\\]|\\\\.)*'?");
const QString kBq = QStringLiteral("`(?:[^`\\\\]|\\\\.)*`?");
const QString kCall = QStringLiteral("\\b([A-Za-z_]\\w*)\\s*(?=\\()");
const QString kSlash = QStringLiteral("//.*");
const QString kHash = QStringLiteral("#.*");

Def cLike(const char* keywords, const char* types)
{
    Def d;
    d.rules = {{kCall, "function"}, {words(keywords), "keyword"}, {words(types), "type"}, {kNumber, "number"}};
    d.scanner = {{kDq, "string"}, {kSq, "string"}, {kSlash, "comment"}};
    d.blockStart = "/*";
    d.blockEnd = "*/";
    return d;
}

QHash<QString, Def> definitions()
{
    QHash<QString, Def> h;
    Def cpp = cLike("alignas alignof asm auto break case catch class concept const consteval constexpr constinit const_cast "
                    "continue co_await co_return co_yield decltype default delete do dynamic_cast else enum explicit export "
                    "extern false final for friend goto if inline mutable namespace new noexcept nullptr operator override "
                    "private protected public register reinterpret_cast requires return sizeof static static_assert "
                    "static_cast struct switch template this thread_local throw true try typedef typeid typename union "
                    "using virtual volatile while signals slots emit Q_OBJECT Q_SIGNALS Q_SLOTS Q_EMIT",
                    "bool char char8_t char16_t char32_t double float int long short signed unsigned void wchar_t size_t "
                    "ptrdiff_t");
    cpp.rules << qMakePair(QStringLiteral("\\b(?:u?int(?:8|16|32|64)_t|q(?:u)?int(?:8|16|32|64)|qreal|Q[A-Z]\\w*)\\b"),
                           QStringLiteral("type"))
              << qMakePair(QStringLiteral("^\\s*#\\s*\\w+(?:\\s*<[^>]*>)?"), QStringLiteral("preproc"));
    h["cpp"] = cpp;
    h["csharp"] = cLike("abstract as async await base break case catch checked class const continue default delegate do "
                        "else enum event explicit extern false finally fixed for foreach get goto if implicit in interface "
                        "internal is lock namespace new null operator out override params private protected public "
                        "readonly record ref return sealed set sizeof stackalloc static struct switch this throw true try "
                        "typeof unchecked unsafe using var virtual volatile when where while yield",
                        "bool byte char decimal double dynamic float int long nint nuint object sbyte short string uint "
                        "ulong ushort void");
    h["csharp"].rules << qMakePair(QStringLiteral("^\\s*#\\s*\\w+"), QStringLiteral("preproc"));
    h["java"] = cLike("abstract assert break case catch class const continue default do else enum extends final finally "
                      "for goto if implements import instanceof interface native new null package private protected "
                      "public record return static strictfp super switch synchronized this throw throws transient try "
                      "var void volatile while true false yield sealed permits",
                      "boolean byte char double float int long short String Object");
    h["java"].rules << qMakePair(QStringLiteral("@\\w+"), QStringLiteral("preproc"));
    Def js = cLike("async await break case catch class const continue debugger default delete do else export extends "
                   "false finally for from function get if import in instanceof let new null of return set static super "
                   "switch this throw true try typeof undefined var void while with yield",
                   "Array Boolean Date Error Map Math Number Object Promise RegExp Set String Symbol JSON console window "
                   "document");
    js.scanner.insert(2, qMakePair(kBq, QStringLiteral("string")));
    h["javascript"] = js;
    Def ts = js;
    ts.rules << qMakePair(words("abstract any as declare enum implements interface keyof namespace never private "
                                "protected public readonly type unknown boolean number string void"),
                          QStringLiteral("type"));
    h["typescript"] = ts;
    Def rust = cLike("as async await break const continue crate dyn else enum extern false fn for if impl in let loop "
                     "match mod move mut pub ref return self Self static struct super trait true type unsafe use where "
                     "while",
                     "bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 u128 usize String Vec Option "
                     "Result Box Some None Ok Err");
    rust.scanner = {{kDq, "string"}, {kSlash, "comment"}};
    rust.rules << qMakePair(QStringLiteral("\\b\\w+!"), QStringLiteral("preproc"))
               << qMakePair(QStringLiteral("#!?\\[[^\\]]*\\]"), QStringLiteral("preproc"));
    h["rust"] = rust;
    Def go = cLike("break case chan const continue default defer else fallthrough for func go goto if import interface "
                   "map package range return select struct switch type var true false nil iota",
                   "bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint "
                   "uint8 uint16 uint32 uint64 uintptr any");
    go.scanner.insert(2, qMakePair(kBq, QStringLiteral("string")));
    h["go"] = go;
    Def php = cLike("abstract and array as break callable case catch class clone const continue declare default do echo "
                    "else elseif empty enddeclare endfor endforeach endif endswitch endwhile extends final finally fn for "
                    "foreach function global goto if implements include include_once instanceof insteadof interface isset "
                    "list match namespace new or print private protected public readonly require require_once return "
                    "static switch throw trait try unset use var while xor yield true false null",
                    "bool int float string void mixed object iterable self parent");
    php.rules << qMakePair(QStringLiteral("\\$\\w+"), QStringLiteral("type"))
              << qMakePair(QStringLiteral("<\\?(?:php)?|\\?>"), QStringLiteral("preproc"));
    php.scanner << qMakePair(kHash, QStringLiteral("comment"));
    h["php"] = php;

    Def py;
    py.rules = {{kCall, "function"},
                {words("and as assert async await break class continue def del elif else except False finally for from "
                       "global if import in is lambda None nonlocal not or pass raise return True try while with yield "
                       "match case"), "keyword"},
                {words("self cls int float str bool list dict set tuple bytes object type len print range"), "type"},
                {kNumber, "number"},
                {"^\\s*@[\\w.]+", "preproc"}};
    py.scanner = {{"[rRbBfFuU]{0,2}" + kDq, "string"}, {"[rRbBfFuU]{0,2}" + kSq, "string"}, {kHash, "comment"}};
    py.blockStart = py.blockEnd = "\"\"\"";
    py.blockRole = "string";
    h["python"] = py;

    Def sh;
    sh.rules = {{words("if then else elif fi for while until do done case esac in function return local export readonly "
                       "declare unset shift exit break continue source alias set trap eval exec select time"), "keyword"},
                {"\\$\\{[^}]*\\}|\\$\\w+|\\$[@#?*$!0-9-]", "type"},
                {kNumber, "number"},
                {"^\\s*[\\w-]+(?=\\s*\\(\\)\\s*\\{?)", "function"}};
    sh.scanner = {{kDq, "string"}, {"'[^']*'?", "string"}, {"(?:^|(?<=\\s))#.*", "comment"}};
    h["shell"] = sh;

    Def ps;
    ps.caseInsensitive = true;
    ps.rules = {{"\\b[A-Za-z]+-[A-Za-z]\\w*", "function"},
                {words("begin break catch class continue data define do dynamicparam else elseif end enum exit filter "
                       "finally for foreach from function if in param process return switch throw trap try until using "
                       "var while -eq -ne -gt -ge -lt -le -like -notlike -match -notmatch -and -or -not"), "keyword"},
                {"\\$[\\w:]+|\\[[\\w.]+\\]", "type"},
                {kNumber, "number"}};
    ps.scanner = {{kDq, "string"}, {"'[^']*'?", "string"}, {kHash, "comment"}};
    ps.blockStart = "<#";
    ps.blockEnd = "#>";
    h["powershell"] = ps;

    Def bat;
    bat.caseInsensitive = true;
    bat.rules = {{words("echo set if else goto call for in do exit setlocal endlocal not exist defined errorlevel pushd popd "
                        "shift start cd chdir copy move del erase md mkdir rd rmdir ren rename type cls pause title choice "
                        "equ neq lss leq gtr geq off on"), "keyword"},
                 {"%~?\\w+%?|%%~?\\w|!\\w+!", "type"},
                 {"^\\s*:\\w+", "function"},
                 {"^\\s*@", "preproc"}};
    bat.scanner = {{"^\\s*(?:@?rem\\b|::).*", "comment"}, {kDq, "string"}};
    h["batch"] = bat;

    Def sql;
    sql.caseInsensitive = true;
    sql.rules = {{words("add all alter and as asc begin between by case check column commit constraint create cross "
                        "database default delete desc distinct drop else end exists foreign from full group having if in "
                        "index inner insert into is join key left like limit not null on or order outer primary "
                        "references right rollback select set table then top transaction trigger truncate union unique "
                        "update values view when where with returning over partition"), "keyword"},
                 {words("int integer bigint smallint tinyint decimal numeric float real double char varchar nvarchar text "
                        "date time timestamp datetime boolean bool blob serial uuid"), "type"},
                 {kCall, "function"},
                 {kNumber, "number"}};
    sql.scanner = {{"'(?:[^']|'')*'?", "string"}, {kDq, "string"}, {"--.*", "comment"}};
    sql.blockStart = "/*";
    sql.blockEnd = "*/";
    h["sql"] = sql;

    Def json;
    json.rules = {{words("true false null"), "keyword"}, {"-?" + kNumber, "number"}};
    json.scanner = {{kDq + "(?=\\s*:)", "type"}, {kDq, "string"}, {kSlash, "comment"}};
    h["json"] = json;

    Def xml;
    xml.rules = {{"</?[\\w:.-]+|/?>", "keyword"},
                 {"\\b[\\w:.-]+(?=\\s*=)", "type"},
                 {"&#?\\w+;", "number"},
                 {"<\\?.*?\\?>|<!DOCTYPE[^>]*>", "preproc"}};
    xml.scanner = {{"(?<==)\\s*" + kDq, "string"}, {"(?<==)\\s*" + kSq, "string"}};
    xml.blockStart = "<!--";
    xml.blockEnd = "-->";
    h["xml"] = xml;

    Def css;
    css.rules = {{"[\\w-]+(?=\\s*:[^:])", "type"},
                 {"@[\\w-]+|!important", "keyword"},
                 {"#[0-9a-fA-F]{3,8}\\b|-?\\b\\d+(?:\\.\\d+)?(?:px|em|rem|%|pt|vh|vw|s|ms|deg)?\\b", "number"},
                 {"[.#][\\w-]+(?=[^;{}]*\\{)", "function"}};
    css.scanner = {{kDq, "string"}, {kSq, "string"}};
    css.blockStart = "/*";
    css.blockEnd = "*/";
    h["css"] = css;

    Def ini;
    ini.rules = {{"^\\s*\\[[^\\]]*\\]", "keyword"},
                 {"^\\s*[^=;#\\[\\s][^=]*?(?=\\s*=)", "type"},
                 {words("true false yes no on off"), "keyword"},
                 {kNumber, "number"}};
    ini.scanner = {{"^\\s*[;#].*", "comment"}, {kDq, "string"}};
    h["ini"] = ini;

    Def yaml;
    yaml.rules = {{"^\\s*-?\\s*[\\w.$-]+(?=\\s*:(?:\\s|$))", "type"},
                  {words("true false null yes no on off"), "keyword"},
                  {kNumber, "number"},
                  {"^---|^\\.\\.\\.|[&*][\\w-]+|![\\w!-]+", "preproc"}};
    yaml.scanner = {{kDq, "string"}, {"'(?:[^']|'')*'?", "string"}, {"(?:^|(?<=\\s))#.*", "comment"}};
    h["yaml"] = yaml;

    Def cmake;
    cmake.caseInsensitive = false;
    cmake.rules = {{kCall, "function"},
                   {"\\b[A-Z][A-Z0-9_]{2,}\\b", "keyword"},
                   {"\\$\\{[^}]*\\}|\\$ENV\\{[^}]*\\}|\\$<[^>]*>", "type"},
                   {kNumber, "number"}};
    cmake.scanner = {{kDq, "string"}, {kHash, "comment"}};
    h["cmake"] = cmake;

    Def md;
    md.rules = {{"^#{1,6}\\s.*", "keyword"},
                {"\\*\\*[^*]+\\*\\*|__[^_]+__", "type"},
                {"\\[[^\\]]*\\]\\([^)]*\\)", "function"},
                {"^\\s*(?:[-*+]|\\d+\\.)\\s", "preproc"},
                {"^\\s*>.*", "comment"}};
    md.scanner = {{"`[^`]+`", "string"}};
    md.blockStart = md.blockEnd = "```";
    md.blockRole = "string";
    h["markdown"] = md;

    Def lua;
    lua.rules = {{kCall, "function"},
                 {words("and break do else elseif end false for function goto if in local nil not or repeat return then "
                        "true until while"), "keyword"},
                 {kNumber, "number"}};
    lua.scanner = {{kDq, "string"}, {kSq, "string"}, {"--(?!\\[\\[).*", "comment"}};
    lua.blockStart = "--[[";
    lua.blockEnd = "]]";
    h["lua"] = lua;

    Def make;
    make.rules = {{"^[\\w.$()/%-]+(?=\\s*::?(?!=))", "function"},
                  {"\\$\\(\\w+\\)|\\$\\{\\w+\\}|\\$[@<^?*%]", "type"},
                  {"^\\s*(?:ifeq|ifneq|ifdef|ifndef|else|endif|include|define|endef|export|override)\\b", "keyword"},
                  {"^\\s*[\\w.-]+(?=\\s*[:+?]?=)", "type"}};
    make.scanner = {{kHash, "comment"}};
    h["makefile"] = make;
    return h;
}

} // namespace

SyntaxHighlighter::SyntaxHighlighter(QTextDocument* doc) : QSyntaxHighlighter(doc)
{
    const bool dark = ButtonStyle::isDark();
    auto fmt = [](const QString& color, bool bold = false, bool italic = false) {
        QTextCharFormat f;
        f.setForeground(QColor(color));
        if (bold) f.setFontWeight(QFont::Bold);
        f.setFontItalic(italic);
        return f;
    };
    m_formats["keyword"]  = fmt(dark ? "#cc7832" : "#0033b3", true);
    m_formats["type"]     = fmt(dark ? "#4ec9b0" : "#008080");
    m_formats["string"]   = fmt(dark ? "#6a8759" : "#067d17");
    m_formats["number"]   = fmt(dark ? "#6897bb" : "#1750eb");
    m_formats["comment"]  = fmt(dark ? "#808080" : "#8c8c8c", false, true);
    m_formats["preproc"]  = fmt(dark ? "#bbb529" : "#9e880d");
    m_formats["function"] = fmt(dark ? "#ffc66d" : "#00627a");
    for (auto it = m_formats.begin(); it != m_formats.end(); ++it) it->setProperty(QTextFormat::UserProperty, it.key());
}

QStringList SyntaxHighlighter::languages()
{
    return {"batch", "cmake", "cpp", "csharp", "css", "go", "ini", "java", "javascript", "json", "lua", "makefile",
            "markdown", "php", "powershell", "python", "rust", "shell", "sql", "typescript", "xml", "yaml"};
}

QString SyntaxHighlighter::languageFor(const QString& fileName)
{
    const QString name = QFileInfo(fileName).fileName().toLower();
    if (name == "cmakelists.txt") return "cmake";
    if (name == "makefile" || name == "gnumakefile" || name.endsWith(".mk") || name.endsWith(".mak")) return "makefile";
    if (name == ".bashrc" || name == ".profile" || name == ".bash_profile" || name == ".zshrc") return "shell";
    if (name == ".gitconfig" || name == ".editorconfig" || name == ".directory" || name == "desktop.ini") return "ini";
    static const QHash<QString, QString> byExt{
        {"c", "cpp"}, {"cc", "cpp"}, {"cpp", "cpp"}, {"cxx", "cpp"}, {"c++", "cpp"}, {"h", "cpp"}, {"hh", "cpp"},
        {"hpp", "cpp"}, {"hxx", "cpp"}, {"inl", "cpp"}, {"ino", "cpp"}, {"m", "cpp"}, {"mm", "cpp"},
        {"cs", "csharp"}, {"java", "java"}, {"kt", "java"}, {"kts", "java"}, {"scala", "java"}, {"groovy", "java"},
        {"gradle", "java"}, {"js", "javascript"}, {"mjs", "javascript"}, {"cjs", "javascript"}, {"jsx", "javascript"},
        {"qml", "javascript"}, {"ts", "typescript"}, {"tsx", "typescript"}, {"mts", "typescript"},
        {"rs", "rust"}, {"go", "go"}, {"php", "php"}, {"py", "python"}, {"pyw", "python"}, {"pyi", "python"},
        {"sh", "shell"}, {"bash", "shell"}, {"zsh", "shell"}, {"ksh", "shell"}, {"ps1", "powershell"},
        {"psm1", "powershell"}, {"psd1", "powershell"}, {"bat", "batch"}, {"cmd", "batch"}, {"sql", "sql"},
        {"json", "json"}, {"jsonc", "json"}, {"geojson", "json"}, {"xml", "xml"}, {"html", "xml"}, {"htm", "xml"},
        {"xhtml", "xml"}, {"svg", "xml"}, {"ui", "xml"}, {"qrc", "xml"}, {"xaml", "xml"}, {"xsd", "xml"},
        {"xsl", "xml"}, {"plist", "xml"}, {"csproj", "xml"}, {"vcxproj", "xml"}, {"props", "xml"},
        {"targets", "xml"}, {"manifest", "xml"}, {"css", "css"}, {"scss", "css"}, {"less", "css"}, {"qss", "css"},
        {"ini", "ini"}, {"cfg", "ini"}, {"conf", "ini"}, {"desktop", "ini"}, {"reg", "ini"}, {"inf", "ini"},
        {"toml", "ini"}, {"properties", "ini"}, {"yml", "yaml"}, {"yaml", "yaml"}, {"cmake", "cmake"},
        {"md", "markdown"}, {"markdown", "markdown"}, {"lua", "lua"}};
    return byExt.value(QFileInfo(name).suffix());
}

const SyntaxHighlighter::Lang& SyntaxHighlighter::lang(const QString& language)
{
    static const QHash<QString, Lang> all = [] {
        QHash<QString, Lang> out;
        const QHash<QString, Def> defs = definitions();
        for (auto it = defs.cbegin(); it != defs.cend(); ++it) {
            const Def& d = it.value();
            const auto opts = d.caseInsensitive ? RE::CaseInsensitiveOption : RE::NoPatternOption;
            Lang l;
            for (const auto& r : d.rules) {
                RE re(r.first, opts | RE::UseUnicodePropertiesOption);
                l.rules << Rule{re, r.second, re.captureCount() >= 1 ? 1 : 0};
            }
            // the scanner: one alternation, one named group per entry, plus the block comment start
            QStringList alts;
            for (int i = 0; i < d.scanner.size(); ++i)
                alts << QStringLiteral("(?<s%1>%2)").arg(i).arg(d.scanner[i].first);
            if (!d.blockStart.isEmpty()) alts << QStringLiteral("(?<blk>%1)").arg(RE::escape(d.blockStart));
            Rule scan{RE(alts.join('|'), opts), QStringLiteral("scanner")};
            l.rules << scan;
            for (const auto& s : d.scanner) l.rules << Rule{RE(), s.second, -1};   // roles of the s<i> groups
            l.blockStart = d.blockStart;
            l.blockEnd = d.blockEnd;
            l.blockRole = d.blockRole;
            out.insert(it.key(), l);
        }
        out.insert(QString(), Lang());
        return out;
    }();
    static const Lang none;
    const auto it = all.constFind(language);
    return it == all.constEnd() ? none : it.value();
}

void SyntaxHighlighter::setLanguage(const QString& language)
{
    if (language == m_language) return;
    m_language = language;
    rehighlight();
}

QTextCharFormat SyntaxHighlighter::format(const QString& role) const { return m_formats.value(role); }

void SyntaxHighlighter::highlightBlock(const QString& text)
{
    setCurrentBlockState(0);
    if (m_language.isEmpty()) return;
    const Lang& l = lang(m_language);
    if (l.rules.isEmpty()) return;

    // 1. plain rules
    const Rule* scanner = nullptr;
    QStringList scanRoles;
    for (const Rule& r : l.rules) {
        if (r.group < 0) { scanRoles << r.role; continue; }
        if (r.role == QLatin1String("scanner")) { scanner = &r; continue; }
        auto it = r.re.globalMatch(text);
        while (it.hasNext()) {
            const auto m = it.next();
            if (m.capturedLength(r.group) > 0) setFormat(m.capturedStart(r.group), m.capturedLength(r.group), format(r.role));
        }
    }

    // 2. strings, line comments and block comments, left to right
    const QTextCharFormat blockFmt = format(l.blockRole);
    int i = 0;
    bool inBlock = previousBlockState() == 1 && !l.blockEnd.isEmpty();
    while (i <= text.size()) {
        if (inBlock) {
            const int end = text.indexOf(l.blockEnd, i);
            if (end < 0) {
                setFormat(i, text.size() - i, blockFmt);
                setCurrentBlockState(1);
                return;
            }
            setFormat(i, end + l.blockEnd.size() - i, blockFmt);
            i = end + l.blockEnd.size();
            inBlock = false;
            continue;
        }
        if (!scanner || scanner->re.pattern().isEmpty()) break;
        const auto m = scanner->re.match(text, i);
        if (!m.hasMatch() || m.capturedLength() == 0) break;
        if (m.capturedLength(QStringLiteral("blk")) > 0) {
            // the delimiter itself is coloured, then the search for the end starts after it
            setFormat(m.capturedStart(), m.capturedLength(), blockFmt);
            i = m.capturedEnd();
            inBlock = true;
            continue;
        }
        for (int g = 0; g < scanRoles.size(); ++g)
            if (m.capturedLength(QStringLiteral("s%1").arg(g)) > 0) {
                setFormat(m.capturedStart(), m.capturedLength(), format(scanRoles[g]));
                break;
            }
        i = m.capturedEnd();
    }
}

QString SyntaxHighlighter::roleAt(const QString& language, const QString& text, int pos)
{
    QTextDocument doc;
    doc.setPlainText(text);
    SyntaxHighlighter h(&doc);
    h.setLanguage(language);
    h.rehighlight();
    // pos counts over the whole text, lines included
    const QTextBlock b = doc.findBlock(pos);
    const int inBlock = pos - b.position();
    const QList<QTextLayout::FormatRange> ranges = b.layout()->formats();
    QString role;
    for (const auto& r : ranges)   // later ranges win, as when painting
        if (inBlock >= r.start && inBlock < r.start + r.length) role = r.format.property(QTextFormat::UserProperty).toString();
    return role;
}
