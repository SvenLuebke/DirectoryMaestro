// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDateTime>
#include <QImage>
#include <QKeySequence>
#include <QRegularExpression>
#include <QTimer>
#include <QWidget>

class QLabel;
class QPushButton;
class QToolButton;
class QPlainTextEdit;
class QStackedWidget;
class SyntaxHighlighter;
class ImagePreview;

// The preview pane (View > Preview Pane), docked to a window: shows the focused item of the
// SOURCE pane. Pictures scaled to fit (and zoomed with the wheel), text files as text, source code
// coloured (built-in SyntaxHighlighter, no extra library), other files as a hex dump of their start,
// folders with how many items they hold. The mode buttons show a file another way (Text, Hex, and
// Image for pictures) until the next item. Loading runs in the background; the newest request wins.
struct DisplayConfig;

class PreviewPane : public QWidget
{
    Q_OBJECT
public:
    explicit PreviewPane(QWidget* parent = nullptr);

    // Shows `path` after a short pause (keys held down skip the files in between). "" clears.
    void showPath(const QString& path, bool again = false);
    void showNow(const QString& path);   // without the pause
    QString path() const { return m_path; }
    QString title() const { return m_titleText; }   // what the dock's title shows: the name, " *" while changed

    // What was found for a file (also used by the tests)
    struct Content {
        QString kind;        // "image", "text", "binary", "folder", "none", "error"
        QString language;    // for "text": SyntaxHighlighter language ("" = plain text)
        QImage image;
        QString text;        // text, hex dump, or the message for none / error
        QString info;        // the line under the title: size, picture size, encoding, lines
        bool truncated = false;
        bool fromEnd = false;   // text: the end of the file is shown (truncated: not its start)
        // text: how the file is written, so that saving keeps it ("UTF-8", "UTF-8 BOM", "UTF-16LE",
        // "UTF-16BE", "8-bit"), its line ends, and when it was changed (to notice edits from elsewhere)
        QString encoding;
        bool crlf = false;
        QDateTime modified;
        QStringList modes;   // how the file can be shown: "image" (pictures), "text", "hex"
        QSize fullSize;      // image: its size in the file (`image` may be a smaller copy)
    };
    // mode: "" = as its content says; "image", "text" or "hex" to show it that way
    static Content load(const QString& path, int maxTextBytes = 512 * 1024, const QString& mode = QString(),
                        bool fromEnd = false);
    static QImage readPicture(const QString& path, int maxSide, QSize* full = nullptr);
    // The mode buttons: how the item is shown now ("image", "text", "hex"; "" for folders and messages),
    // the ones that apply to it, and another one (kept until the next item)
    QString mode() const;
    QStringList modes() const { return m_shown.modes; }
    void setMode(const QString& mode);
    // A long text file from its end (the newest lines of a log) or its start: the "End" button; kept while the
    // same file is shown (also when it is read again), the next file starts as "Start at the end" says
    bool showsEnd() const { return m_end; }
    void setShowEnd(bool on);
    double imageScale() const;   // a picture's scale on screen in its own pixels (1 = 100 %); 0 = no picture
    QString shownKind() const { return m_kind; }
    QString shownLanguage() const;
    QString shownText() const;
    bool wordWrap() const { return m_wrap; }
    void setWordWrap(bool on);
    bool lineNumbers() const { return m_lineNumbers; }
    void setLineNumbers(bool on);
    void applyDisplay(const DisplayConfig& cfg);
    static void storeOption(bool wrap, bool on);

    // Editing a text file in the preview (complete local text files only): Edit, then Save (Ctrl+S)
    // or Cancel. Saving keeps the encoding, a BOM and the line ends.
    bool canEdit() const;
    bool isEditing() const { return m_editing; }
    bool isLoading() const { return m_loading; }   // a newer item is being read: what is shown is the old one
    // Edit / Save / Cancel: the window puts this row into the title bar of the preview dock
    QWidget* editBar() const { return m_editBar; }
    bool isModified() const;
    void startEditing();
    bool save();                       // false: not written (the message is shown)
    void cancelEditing();              // the text as it is in the file
    // unsaved changes: asks Save / Discard / Keep editing; false = keep editing (stay)
    bool maybeSave();
    static bool writeText(const QString& path, const QString& text, const QString& encoding, bool crlf, QString* error);

    // Find in the text shown (text files, the hex dump): a bar under it with the matches highlighted.
    // Enter / F3 next, Shift+Enter / Shift+F3 previous (both go round), Esc closes. Ctrl+F opens it while
    // the preview has the focus, or File Find is open and the focus is not in a file list (file.find decides).
    bool canFind() const;                     // text is shown

    // The keys the preview keeps while its text or picture has the focus, instead of the window's commands with the same
    // key (Ctrl+C would copy the files, Ctrl+A select all of the list). The one list: add a key here.
    // While editing, the text box keeps its usual editing keys anyway. (Ctrl+F: file.find decides, see above.)
    static QList<QKeySequence::StandardKey> ownKeys();
    bool openFind();                          // false when there is no text to search
    void closeFind();
    // File Find's "Containing" text: the find bar opens with it for every text shown until it is closed
    void takeSearch(const QString& text, bool regex, bool caseSensitive);
    bool findIsRegex() const;
    bool findNext(bool backward = false);     // false: not found
    void findFirst();
    bool findBarVisible() const;
    int findMatches() const { return int(m_matchStarts.size()); }
    int findCurrent() const;                  // 1-based number of the selected match, 0 = none
    // The marks on the text's scrollbar: where the matches are (0..1 of the text), the selected one (-1: none)
    QList<double> scrollMarks() const;
    double currentScrollMark() const;

signals:
    void loaded(const QString& path);   // the content of `path` is on screen
    void titleChanged(const QString& title);   // see title()

protected:
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool eventFilter(QObject* obj, QEvent* e) override;

private:
    void present(const QString& path, const Content& c);
    void updateEditUi();
    void updateZoomButton();
    void updateModeIcons();
    void highlightMatches();   // all matches of the find text, and the count
    void hideFind();           // the bar goes away for now (no text shown); closeFind also ends a taken search
    QRegularExpression findRegex() const;
    void showFindCount();
    void updateScrollMarks();
    QWidget* m_findBar = nullptr;
    class QLineEdit* m_findEdit = nullptr;
    class QCheckBox* m_findCase = nullptr;
    class QCheckBox* m_findRegex = nullptr;
    bool m_autoFind = false;   // a search taken from File Find: the bar opens by itself
    QLabel* m_findCount = nullptr;
    QList<int> m_matchStarts;

    QString m_titleText;
    void setTitle(const QString& text);
    QLabel* m_info;
    QStackedWidget* m_stack;
    QLabel* m_message;
    ImagePreview* m_image;
    QPlainTextEdit* m_text;
    SyntaxHighlighter* m_highlighter;
    QTimer m_delay;
    QString m_path;      // asked for
    QString m_pending;
    QString m_kind;
    int m_gen = 0;
    bool m_wrap = false;
    bool m_lineNumbers = false;
    bool m_editing = false;
    bool m_loading = false;    // showNow() asked for an item that is not on screen yet
    bool m_pinned = false;     // "Keep editing" was chosen: stays on the file, asks no more
    QString m_followLater;     // the item to show once editing ends
    bool writeCurrent();       // writes the edited text; false on an error (shown)
    QString m_shownPath;   // the item whose content is on screen (shown again: the same place in it)
    bool m_stickToEnd = false;   // from the end: stays at the last line while the text is laid out, until scrolled away
    Content m_shown;     // what is on screen (for editing: encoding, line ends, the text as loaded)
    QWidget* m_editBar;
    QToolButton* m_modeImage;
    QToolButton* m_modeText;
    QToolButton* m_modeHex;
    QToolButton* m_endButton;
    bool m_end = false;    // a long text from its end (setShowEnd)
    int m_textBytes = 512 * 1024;      // DisplayConfig::previewTextKB
    QStringList m_endPatterns{QStringLiteral("*.log")};   // DisplayConfig::previewEndPatterns
    QToolButton* m_zoom;   // the picture's zoom; a click: fitted / 100 %
    QString m_mode;        // asked for with the mode buttons ("" = as the content says)
    QToolButton* m_edit;
    QToolButton* m_save;
    QToolButton* m_cancel;
};
