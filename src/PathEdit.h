// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QHash>
#include <QLineEdit>
#include <QList>
#include <QSet>

// Folder aliases: short names for folders ("docs" -> C:/Users/me/Documents), set up in
// Preferences > General > Path Aliases. Typed into the path field, alone or followed by more
// ("docs/2024"); "/docs" works too unless a real folder of that name exists.
namespace PathAliases {
struct Alias {
    QString name, path;
    bool operator==(const Alias& o) const { return name == o.name && path == o.path; }
};
QList<Alias> defaults();               // home ("~"), then "shell:" folders: desktop, documents, downloads, ...
bool isShellTarget(const QString& path);   // "shell:Downloads": Platform::knownFolder, looked up when used
void set(const QList<Alias>& aliases);
QList<Alias> all();
QString expandVariables(const QString& text);   // "%APPDATA%" (Windows), "$HOME" / "${HOME}" (elsewhere)
QString expandTarget(const QString& path);   // variables, "~" -> home folder, "shell:Downloads/x" -> the Downloads folder + "/x"
// The path the text stands for if it starts with an alias, else "" (also for real paths).
QString resolve(const QString& text);
} // namespace PathAliases

// The path field: while typing, the best matching file or folder (or alias) is shown in gray behind
// the cursor. Tab (or Right at the end) takes it; Up / Down go through the other matches.
// Folders are read on worker threads; sftp folders only when the server is connected already.
class PathEdit : public QLineEdit
{
    Q_OBJECT
public:
    explicit PathEdit(QWidget* parent = nullptr);

    QString ghostText() const;             // the gray rest of the name ("" = no proposal)
    QString hintText() const { return m_hint; }   // for an alias: where it leads
    QString proposal() const;              // the whole text Tab would put in
    bool acceptProposal();                 // what Tab does; false if there is none
    int matchCount() const { return int(m_matches.size()); }
    bool isWaiting() const { return !m_pending.isEmpty(); }   // a folder is being read (tests)

    struct Entry { QString name; bool isDir = false; };
    // Blocking; any kind of folder (local, archive, connected sftp). Hidden entries included.
    static QList<Entry> listFolder(const QString& dir, bool* ok = nullptr);

protected:
    bool event(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void focusInEvent(QFocusEvent* e) override;

private:
    struct Match { QString text; QString shownRest; QString hint; bool isDir = false; };
    void updateProposal();
    void clearProposal();
    void request(const QString& dir);
    QString separatorFor(const QString& text) const;

    QList<Match> m_matches;
    int m_current = 0;
    QString m_hint;
    QHash<QString, QList<Entry>> m_cache;   // folder -> content, while the field is in use
    QSet<QString> m_pending;
    QString m_forText;                      // the text the proposal was made for
};
