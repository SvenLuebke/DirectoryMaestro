// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QString>
#include <QStringList>
#include <QWidget>
#include <atomic>
#include <functional>
#include <memory>

class Window;
class QCheckBox;
class QJsonObject;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

// Find (Ctrl+F): a panel docked at the bottom of the window, like the job queue. Finds files and
// folders below a folder by name (wildcards "*.txt;report*" or a regular expression) and, optionally,
// files whose content matches a text (plain, wildcards or a regular expression; line by line). The
// search runs on a worker thread; the hits appear in a find-results tab of the window (FindResults),
// a normal file display. Refine searches the results shown instead of the folder.
class FindPanel : public QWidget
{
    Q_OBJECT
public:
    enum NameMode { NameWildcards, NameRegex };
    enum TextMode { TextPlain, TextWildcards, TextRegex };
    struct Options {
        QString folder;
        QString names;                   // NameWildcards: patterns split by ';' (a word without * or ? matches anywhere)
        NameMode nameMode = NameWildcards;
        QString text;                    // empty: names only
        TextMode textMode = TextPlain;
        bool subfolders = true;
        bool caseSensitive = false;
        QStringList within;              // Refine: these items are tested (folder and subfolders are not used)
    };
    struct Hit {
        QString path;
        int line = 0;          // content search: the first matching line (1-based)
        QString lineText;      // ... and its text (shortened around the match)
    };
    // Empty if the options are usable, else what is wrong (an invalid regular expression)
    static QString check(const Options& o);
    static QString wildcardPattern(const QString& text);   // Containing with wildcards as a regular expression
    // Blocking; found() for each hit, cancelled() polled.
    static void search(const Options& o, const std::function<void(const Hit&)>& found,
                       const std::function<bool()>& cancelled);

    FindPanel(Window* window, QWidget* parent = nullptr);
    ~FindPanel() override;
    void setFolder(const QString& folder);
    QString folder() const;
    bool keepFolder() const;    // on: the folder stays; off: it follows the folder the window shows
    void setKeepFolder(bool on);
    void setPattern(const QString& names, const QString& text = {});
    void focusInput();          // the name field, its text selected
    void start();               // searches the folder; the hits go to a find-results tab
    void refine();              // searches the find results shown (or the last ones) again
    void stop();
    bool isSearching() const { return m_running; }
    QString resultsUrl() const { return m_url; }   // of the running / last search ("find:<n>")
    QStringList results() const;                   // its paths

    // Everything entered is kept in <config>/find.json (written shortly after a change, and when the
    // panel goes): the fields, the options, and the last 20 names, texts and folders searched, offered
    // as completions (Down in an empty field lists them all). A new panel starts with them.
    static QString stateFile();
    void saveState();
    void loadState();
    // The fields and options alone (no histories), in the format of find.json; also kept in layouts.
    QJsonObject fields() const;
    void setFields(const QJsonObject& o);

signals:
    void closeRequested();      // Esc while not searching
    void keepFolderToggled(bool on);   // off: the folder follows the window's folder again

protected:
    void keyPressEvent(QKeyEvent* e) override;
    bool eventFilter(QObject* obj, QEvent* e) override;   // Down in an empty field: the history

private:
    void run(bool refine);
    QString refineBase() const;   // the results Refine works on ("" = none)
    void updateButtons();
    void chooseFolder();
    void remember();   // what was searched goes to the top of the histories
    void scheduleSave();
    class QTimer* m_saveTimer = nullptr;
    bool m_loadingState = false;
    QStringList m_nameHistory, m_textHistory, m_folderHistory;
    Window* m_window;
    QLineEdit *m_names, *m_text, *m_folder;
    QComboBox *m_nameMode, *m_textMode;
    QCheckBox *m_sub, *m_case, *m_keep, *m_toPreview;
    QPushButton *m_startBtn, *m_refineBtn;
    QLabel* m_status;
    QString m_url;
    bool m_running = false;
    std::shared_ptr<std::atomic_bool> m_cancel;
};
