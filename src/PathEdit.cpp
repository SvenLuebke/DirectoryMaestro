// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "PathEdit.h"
#include "Archive.h"
#include "Async.h"
#include "FileModel.h"
#include "Platform.h"
#include "Sftp.h"

#include <QDir>
#include <QFileInfo>
#include <QKeyEvent>
#include <QMutex>
#include <QPainter>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleOptionFrame>
#include <algorithm>

// ------------------------------------------------------------------ aliases

namespace PathAliases {

namespace {
QMutex g_mutex;
QList<Alias>& store()
{
    static QList<Alias> a = defaults();
    return a;
}
bool isSep(QChar c) { return c == u'/' || c == u'\\'; }
} // namespace

QList<Alias> defaults()
{
    // "shell:" targets are looked up each time (Platform::knownFolder), so they follow a folder the
    // person moved, and the config travels between accounts and systems. Only the folders this
    // system has (no Startup on Linux, no OneDrive where it is not set up).
    static const char* const kShell[][2] = {
        {"desktop", "Desktop"},   {"documents", "Documents"},         {"downloads", "Downloads"},
        {"pictures", "Pictures"}, {"photos", "Pictures"},             {"music", "Music"},
        {"videos", "Videos"},     {"temp", "Temp"},                   {"appdata", "AppData"},
        {"localappdata", "Local AppData"}, {"onedrive", "OneDrive"},  {"startup", "Startup"},
        {"sendto", "SendTo"},     {"startmenu", "Start Menu"},        {"screenshots", "Screenshots"},
    };
    QList<Alias> out{{QStringLiteral("home"), QStringLiteral("~")}};
    for (const auto& s : kShell)
        if (!Platform::knownFolder(QLatin1String(s[1])).isEmpty())
            out << Alias{QLatin1String(s[0]), QStringLiteral("shell:") + QLatin1String(s[1])};
    return out;
}

bool isShellTarget(const QString& path) { return path.startsWith(QLatin1String("shell:"), Qt::CaseInsensitive); }

void set(const QList<Alias>& aliases)
{
    QMutexLocker l(&g_mutex);
    store() = aliases;
}

QList<Alias> all()
{
    QMutexLocker l(&g_mutex);
    return store();
}

/// The environment variables in `text` replaced by their values: on Windows `%NAME%`, elsewhere `$NAME` and
/// `${NAME}` (a `$` is common in Windows paths, as in `\\server\c$`, and `%` is rare in Unix paths). A variable
/// that is not set stays as it is written, as in the Windows command prompt. Used by expandTarget, so path
/// fields, alias targets and commands that take a folder all understand them.
/// Example (Windows): expandVariables("%APPDATA%\\Code") == `C:\Users\me\AppData\Roaming\Code`
QString expandVariables(const QString& text)
{
#ifdef Q_OS_WIN
    static const QRegularExpression re(QStringLiteral("%([A-Za-z_][A-Za-z0-9_()]*)%"));
#else
    static const QRegularExpression re(QStringLiteral("\\$(?:\\{([A-Za-z_][A-Za-z0-9_]*)\\}|([A-Za-z_][A-Za-z0-9_]*))"));
#endif
    QString out;
    qsizetype last = 0;
    for (auto it = re.globalMatch(text); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        const QString name = m.captured(1).isEmpty() ? m.captured(2) : m.captured(1);
        out += text.mid(last, m.capturedStart() - last);
        out += qEnvironmentVariableIsSet(name.toLocal8Bit().constData()) ? qEnvironmentVariable(name.toLocal8Bit().constData())
                                                                        : m.captured(0);
        last = m.capturedEnd();
    }
    return last == 0 ? text : out + text.mid(last);
}

/// What a path or an alias target stands for: environment variables (expandVariables) replaced, then `~` as the
/// home folder and `shell:` names (Platform::knownFolder). Anything else comes back as it is.
/// Example: expandTarget("shell:Downloads/x") == the Downloads folder + "/x"
QString expandTarget(const QString& input)
{
    const QString path = expandVariables(input);
    if (path == QLatin1String("~") || path.startsWith(QLatin1String("~/")) || path.startsWith(QLatin1String("~\\")))
        return QDir::homePath() + path.mid(1);
    if (isShellTarget(path)) {   // "shell:Downloads", "shell:Local AppData/Temp"
        int end = 6;
        while (end < path.size() && !isSep(path.at(end))) ++end;
        const QString folder = Platform::knownFolder(path.mid(6, end - 6));
        if (folder.isEmpty()) return path;   // unknown here: stays as it is (and is no folder)
        return end < path.size() ? folder + path.mid(end) : folder;
    }
    return path;
}

QString resolve(const QString& input)
{
    const QString text = input.trimmed();
    // typed directly, as in Explorer's address bar: "shell:Downloads", "%APPDATA%\Code", "$HOME/src"
    if (isShellTarget(text) || (!Remote::isRemote(text) && expandVariables(text) != text)) {
        const QString p = expandTarget(text);
        // \ separates as / (as for aliases below), also on Linux where fromNativeSeparators keeps it
        return p == text ? QString() : QDir::cleanPath(QString(p).replace(u'\\', u'/'));
    }
    if (text.isEmpty() || Remote::isRemote(text) || text.startsWith('~')) return {};
    if (text.size() >= 2 && text.at(1) == u':') return {};                 // C:...
    if (text.startsWith(QLatin1String("\\\\")) || text.startsWith(QLatin1String("//"))) return {};   // network
    int start = 0;
    if (isSep(text.at(0))) {
        // "/docs": an alias only where no real folder or file has that name
        int end = 1;
        while (end < text.size() && !isSep(text.at(end))) ++end;
        if (QFileInfo::exists(text.left(end))) return {};
        start = 1;
    }
    int end = start;
    while (end < text.size() && !isSep(text.at(end))) ++end;
    const QString name = text.mid(start, end - start);
    if (name.isEmpty()) return {};
    for (const Alias& a : all()) {
        if (a.name.compare(name, Qt::CaseInsensitive) != 0 || a.path.isEmpty()) continue;
        QString target = expandTarget(a.path);
        QString rest = text.mid(end);
        while (!rest.isEmpty() && isSep(rest.at(0))) rest.remove(0, 1);
        if (rest.isEmpty()) return target;
        if (Remote::isRemote(target)) return Remote::join(target, QDir::fromNativeSeparators(rest));
        return QDir::cleanPath(QDir::fromNativeSeparators(target) + '/' + QDir::fromNativeSeparators(rest));
    }
    return {};
}

} // namespace PathAliases

// ------------------------------------------------------------------ the field

static bool isSepChar(QChar c) { return c == u'/' || c == u'\\'; }

PathEdit::PathEdit(QWidget* parent)
    : QLineEdit(parent)
{
    connect(this, &QLineEdit::textChanged, this, [this](const QString& t) { if (t != m_forText) clearProposal(); });
    connect(this, &QLineEdit::textEdited, this, [this] { updateProposal(); });
    connect(this, &QLineEdit::cursorPositionChanged, this, [this] { update(); });
    connect(this, &QLineEdit::selectionChanged, this, [this] { update(); });
}

QList<PathEdit::Entry> PathEdit::listFolder(const QString& dir, bool* ok)
{
    QList<Entry> out;
    if (ok) *ok = false;
    if (Remote::isRemote(dir)) {
        const Remote::Location loc = Remote::Location::parse(dir);
        auto c = Remote::Connection::existing(loc);   // never connects (that may ask for a password)
        QList<Remote::Entry> list;
        QString err;
        if (!c || !c->list(loc.path.isEmpty() ? QStringLiteral("/") : loc.path, &list, &err)) return out;
        for (const Remote::Entry& e : std::as_const(list))
            if (e.name != QLatin1String(".") && e.name != QLatin1String("..")) out << Entry{e.name, e.isDir};
        if (ok) *ok = true;
        return out;
    }
    QString archive, inner;
    if (!QFileInfo(dir).isDir() && Archive::split(dir, &archive, &inner)) {
        QList<Remote::Entry> list;
        QString err;
        if (!Archive::list(archive, inner, &list, &err)) return out;
        for (const Remote::Entry& e : std::as_const(list)) out << Entry{e.name, e.isDir};
        if (ok) *ok = true;
        return out;
    }
    QDir d(dir);
    if (!d.exists()) return out;
    const auto infos = d.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo& fi : infos) out << Entry{fi.fileName(), fi.isDir()};
    if (ok) *ok = true;
    return out;
}

QString PathEdit::separatorFor(const QString& text) const
{
    if (Remote::isRemote(text)) return QStringLiteral("/");
    for (int i = text.size() - 1; i >= 0; --i)   // the kind the person typed last
        if (isSepChar(text.at(i))) return QString(text.at(i));
    return QString(QDir::separator());
}

void PathEdit::clearProposal()
{
    if (m_matches.isEmpty() && m_hint.isEmpty()) return;
    m_matches.clear();
    m_current = 0;
    m_hint.clear();
    update();
}

void PathEdit::updateProposal()
{
    const QString t = text();
    m_matches.clear();
    m_current = 0;
    m_hint.clear();
    m_forText = t;
    if (t.isEmpty()) { update(); return; }

    // where the last name starts
    int split = -1;
    const bool remote = Remote::isRemote(t);
    for (int i = t.size() - 1; i >= 0; --i)
        if (remote ? t.at(i) == u'/' : isSepChar(t.at(i))) { split = i; break; }
    if (remote && split < t.indexOf(QLatin1String("://")) + 3) split = -1;   // still typing the server name
    const QString partial = t.mid(split + 1);

    // an alias name being typed: "doc", "/doc"
    const bool aliasish = !remote && (split < 0 || (split == 0 && isSepChar(t.at(0))));
    QList<Match> aliasMatches;
    if (aliasish && !partial.isEmpty()) {
        for (const PathAliases::Alias& a : PathAliases::all()) {
            if (!a.name.startsWith(partial, Qt::CaseInsensitive) || a.path.isEmpty()) continue;
            const QString target = PathAliases::expandTarget(a.path);
            const QString shown = Vfs::shownPath(target);
            QString full = shown;
            if (!Remote::isRemote(full) && !isSepChar(full.back())) full += QDir::separator();
            aliasMatches << Match{full, a.name.mid(partial.size()), QStringLiteral("\u2192 ") + shown, true};
        }
    }

    // files and folders
    if (split >= 0 && !partial.isEmpty()) {
        const QString dirText = t.left(split + 1);
        QString dir = PathAliases::resolve(dirText);
        if (dir.isEmpty()) dir = dirText;
        if (dir.startsWith('~')) dir = PathAliases::expandTarget(dir);
        if (!remote) dir = QDir::fromNativeSeparators(dir);
        const auto it = m_cache.constFind(dir);
        if (it == m_cache.constEnd()) {
            request(dir);
        } else {
            QList<Entry> hits;
            const bool hidden = partial.startsWith('.');
            for (const Entry& e : *it)
                if (e.name.startsWith(partial, Qt::CaseInsensitive) && e.name.size() > 0 && (hidden || !e.name.startsWith('.')))
                    hits << e;
            std::sort(hits.begin(), hits.end(), [](const Entry& a, const Entry& b) {
                // folders first, then natural order
                if (a.isDir != b.isDir) return a.isDir;
                return naturalCompare(a.name, b.name) < 0;
            });
            for (const Entry& e : std::as_const(hits)) {
                if (e.name.size() == partial.size() && !e.isDir) continue;   // complete already
                QString full = dirText + e.name;
                if (e.isDir) full += separatorFor(t);
                m_matches << Match{full, e.name.mid(partial.size()), QString(), e.isDir};
            }
        }
    }
    m_matches << aliasMatches;   // real paths first: "/home" stays the folder on Linux
    if (!m_matches.isEmpty()) m_hint = m_matches.first().hint;
    update();
}

void PathEdit::request(const QString& dir)
{
    if (m_pending.contains(dir)) return;
    m_pending.insert(dir);
    Async::run(this, [dir] {
        bool ok = false;
        QList<Entry> l = listFolder(dir, &ok);
        return std::make_pair(ok, l);
    }, [this, dir](std::pair<bool, QList<Entry>> r) {
        m_pending.remove(dir);
        m_cache.insert(dir, r.second);   // also when unreadable: no new attempt for every key
        if (text() == m_forText && hasFocus()) updateProposal();
    });
}

QString PathEdit::ghostText() const
{
    return m_matches.isEmpty() ? QString() : m_matches.at(m_current).shownRest;
}

QString PathEdit::proposal() const
{
    return m_matches.isEmpty() ? QString() : m_matches.at(m_current).text;
}

bool PathEdit::acceptProposal()
{
    if (m_matches.isEmpty()) return false;
    const QString t = proposal();
    setText(t);   // clears the proposal
    setCursorPosition(int(t.size()));
    updateProposal();   // a folder: what is inside it next (once read)
    return true;
}

bool PathEdit::event(QEvent* e)
{
    // Tab normally moves the focus; with a proposal it takes it
    if (e->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(e);
        if (ke->key() == Qt::Key_Tab && !(ke->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier))
            && !m_matches.isEmpty() && cursorPosition() == text().size()) {
            acceptProposal();
            return true;
        }
    }
    return QLineEdit::event(e);
}

void PathEdit::keyPressEvent(QKeyEvent* e)
{
    if (!m_matches.isEmpty() && e->modifiers() == Qt::NoModifier) {
        if (e->key() == Qt::Key_Right && cursorPosition() == text().size() && !hasSelectedText()) {
            acceptProposal();
            return;
        }
        if (e->key() == Qt::Key_Down || e->key() == Qt::Key_Up) {   // the other matches
            const int n = int(m_matches.size());
            m_current = (m_current + (e->key() == Qt::Key_Down ? 1 : n - 1)) % n;
            m_hint = m_matches.at(m_current).hint;
            update();
            return;
        }
    }
    QLineEdit::keyPressEvent(e);
}

void PathEdit::focusInEvent(QFocusEvent* e)
{
    m_cache.clear();   // folders may have changed since the last time
    QLineEdit::focusInEvent(e);
}

void PathEdit::paintEvent(QPaintEvent* e)
{
    QLineEdit::paintEvent(e);
    if (m_matches.isEmpty() || hasSelectedText() || cursorPosition() != text().size()) return;
    const QString ghost = ghostText();
    QString extra = m_hint;
    if (m_matches.size() > 1) extra = (extra.isEmpty() ? QString() : extra + QStringLiteral("  "))
                                      + QStringLiteral("(%1/%2)").arg(m_current + 1).arg(m_matches.size());
    if (ghost.isEmpty() && extra.isEmpty()) return;
    QStyleOptionFrame opt;
    initStyleOption(&opt);
    const QRect area = style()->subElementRect(QStyle::SE_LineEditContents, &opt, this);
    const QRect cr = cursorRect();
    int x = cr.center().x() + 1;
    QPainter p(this);
    p.setClipRect(area);
    QColor c = palette().color(QPalette::PlaceholderText);
    p.setPen(c);
    const QFontMetrics fm(font());
    const int base = cr.top() + (cr.height() - fm.height()) / 2 + fm.ascent();
    p.drawText(x, base, ghost);
    x += fm.horizontalAdvance(ghost);
    if (!extra.isEmpty()) {
        c.setAlphaF(c.alphaF() * 0.7f);
        p.setPen(c);
        p.drawText(x + fm.horizontalAdvance(QStringLiteral("   ")), base, extra);
    }
}
