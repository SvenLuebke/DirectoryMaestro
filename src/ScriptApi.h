#pragma once
#include <QJSValue>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>
#include <functional>

class Window;
class QJSEngine;

// The `window` object scripts see. Everything works on the window the script was started from.
// Paths use the system's separators on the way out and accept either kind on the way in.
class ScriptApi : public QObject
{
    Q_OBJECT
public:
    ScriptApi(Window* l, QJSEngine* engine, std::function<void()> pauseWatchdog);
    void setScriptName(const QString& name) { m_name = name; }   // "hello.js": the start of output() lines

    // --- where we are
    Q_INVOKABLE QString source() const;            // folder of the source pane
    Q_INVOKABLE QString dest() const;              // folder of the destination ("" if none)
    Q_INVOKABLE QStringList selected() const;      // selected items (full paths)
    Q_INVOKABLE QString focused() const;           // the item with the focus ("" if none)
    // --- window
    Q_INVOKABLE bool run(const QString& commandId, const QVariantMap& args = {});   // any command
    Q_INVOKABLE bool goTo(const QString& path);
    Q_INVOKABLE void newTab(const QString& path);
    Q_INVOKABLE int select(const QStringList& namesOrPaths);   // selects these items in the source; returns how many
    Q_INVOKABLE void refresh();
    // --- talking to the user
    Q_INVOKABLE void message(const QString& text);              // status bar
    Q_INVOKABLE void alert(const QString& text);
    Q_INVOKABLE bool confirm(const QString& text);
    Q_INVOKABLE QJSValue input(const QString& prompt, const QString& text = {});   // null if cancelled
    // Tools > Log, Output tab: a line "<script>: text"; level "warning" or "error" marks it (orange / red).
    // The window is not opened by this: showOutput() does that. console.log / warn / error write there too.
    Q_INVOKABLE void output(const QString& text, const QString& level = {});
    Q_INVOKABLE void showOutput();   // opens Tools > Log on its Output tab (or brings it to the front)
    Q_INVOKABLE void clearOutput();  // empties the Output tab
    // --- files
    Q_INVOKABLE bool exists(const QString& path) const;
    Q_INVOKABLE bool isDir(const QString& path) const;
    Q_INVOKABLE QJSValue info(const QString& path) const;      // {name, path, size, modified, isDir}
    Q_INVOKABLE QStringList list(const QString& dir) const;    // names in a folder (hidden ones too)
    Q_INVOKABLE QJSValue readText(const QString& path) const;  // null if it cannot be read
    Q_INVOKABLE bool writeText(const QString& path, const QString& text);
    Q_INVOKABLE bool mkdir(const QString& path);
    Q_INVOKABLE bool rename(const QString& path, const QString& newName);   // a new name in the same folder, or a path
    Q_INVOKABLE void copy(const QStringList& paths, const QString& destDir);  // queued jobs, like F5 / F6
    Q_INVOKABLE void move(const QStringList& paths, const QString& destDir);
    Q_INVOKABLE void trash(const QStringList& paths);
    // Batch rename with the dialog's options {pattern, find, replace, regex, caseSensitive, case, start, step, digits}
    Q_INVOKABLE bool batchRename(const QStringList& paths, const QVariantMap& options);
    // --- programs
    Q_INVOKABLE bool exec(const QString& program, const QStringList& args = {});   // started, not waited for
    Q_INVOKABLE QJSValue execWait(const QString& program, const QStringList& args = {}, int timeoutMs = 30000);   // {exitCode, stdout, stderr}

private:
    QString clean(const QString& p) const;
    QPointer<Window> m_window;
    QJSEngine* m_engine;
    std::function<void()> m_pause;   // dialogs and waiting do not count against the time limit
    QString m_name = QStringLiteral("script");
};
