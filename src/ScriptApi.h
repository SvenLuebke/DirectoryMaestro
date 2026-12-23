// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJSValue>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVariantMap>
#include <functional>

class FilePane;
class Window;
class QJSEngine;

// Scripts run in a thread of their own (Scripting::start). What touches windows, lists or dialogs is done on the
// GUI thread while the script waits (onGui in ScriptApi.cpp); files and programs are handled in the script's thread.
// Each function is described at its definition in ScriptApi.cpp.

// One side as scripts see it: window.source (the active side) and window.dest (the other side in
// dual-pane, else the last used other window). Names and relative paths are taken in its folder.
// What it is reads without parentheses (side.path, side.selected); what it does is a function (side.select()).
// Made on the GUI thread (it watches a pane), then moved to the script's thread; m_pane is read on the GUI thread only.
class ScriptPane : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path READ path)              // its folder
    Q_PROPERTY(QStringList selected READ selected)  // the selected items (full paths)
    Q_PROPERTY(QString focused READ focused)        // the item with the focus ("" if none)
public:
    explicit ScriptPane(FilePane* pane);
    QString path() const;
    QStringList selected() const;
    QString focused() const;
    Q_INVOKABLE int select(const QStringList& namesOrPaths);   // selects these; returns how many were found
    Q_INVOKABLE bool goTo(const QString& path);           // opens a folder there
    Q_INVOKABLE void refresh();                           // reads its folder again
    Q_INVOKABLE QString toString() const { return path(); }   // "in " + window.dest, or a side as a path: its folder

private:
    QPointer<FilePane> m_pane;   // read on the GUI thread only
};

// The `window` object scripts see. Everything works on the window the script was started from.
// Paths use the system's separators on the way out and accept either kind on the way in.
class ScriptApi : public QObject
{
    Q_OBJECT
    // What the window is reads without parentheses, read afresh each time; what it does is a function.
    Q_PROPERTY(QJSValue source READ source)            // the active side: window.source.selected
    Q_PROPERTY(QJSValue dest READ dest)                // the other side (null if none): window.dest.path
    Q_PROPERTY(bool isDual READ isDual)                // the window shows two sides
    Q_PROPERTY(QStringList selected READ selected)     // = source.selected
    Q_PROPERTY(QString focused READ focused)           // = source.focused
public:
    ScriptApi(const QPointer<Window>& l, QJSEngine* engine);
    // The sides handed out: deleted by the caller once the engine is gone.
    QList<ScriptPane*> takeSides() { QList<ScriptPane*> out; out.swap(m_sides); return out; }
    void setScriptName(const QString& name) { m_name = name; }   // "hello.js": the start of output() lines

    // --- where we are: the sides (ScriptPane), and shortcuts for the source
    QJSValue source() const;
    QJSValue dest() const;
    bool isDual() const;
    QStringList selected() const;
    QString focused() const;
    // --- window
    Q_INVOKABLE bool run(const QString& commandId, const QVariantMap& args = {});   // any command
    Q_INVOKABLE bool goTo(const QString& path);                // = source.goTo(path)
    Q_INVOKABLE void newTab(const QString& path);
    Q_INVOKABLE int select(const QStringList& namesOrPaths);   // = source.select(...)
    Q_INVOKABLE void refresh();                                // = source.refresh()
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
    QJSValue side(bool dest) const;
    QPointer<Window> m_window;   // read on the GUI thread only
    mutable QList<ScriptPane*> m_sides;
    QJSEngine* m_engine;
    QString m_name = QStringLiteral("script");
};
