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
// SOURCE pane. Pictures scaled to fit, text files as text, source code coloured (built-in
// SyntaxHighlighter, no extra library), other files as a hex dump of their start, folders
// with how many items they hold. Loading runs in the background; the newest request wins.
struct DisplayConfig;

class PreviewPane : public QWidget
{
    Q_OBJECT
public:
    explicit PreviewPane(QWidget* parent = nullptr);

    // Shows `path` after a short pause (keys held down skip the files in between). "" clears.
    void showPath(const QString& path);
    void showNow(const QString& path);   // without the pause
    QString path() const { return m_path; }

    // What was found for a file (also used by the tests)
    struct Content {
        QString kind;        // "image", "text", "binary", "folder", "none", "error"
        QString language;    // for "text": SyntaxHighlighter language ("" = plain text)
        QImage image;
        QString text;        // text, hex dump, or the message for none / error
        QString info;        // the line under the title: size, picture size, encoding, lines
        bool truncated = false;
        // text: how the file is written, so that saving keeps it ("UTF-8", "UTF-8 BOM", "UTF-16LE",
        // "UTF-16BE", "8-bit"), its line ends, and when it was changed (to notice edits from elsewhere)
        QString encoding;
        bool crlf = false;
        QDateTime modified;
    };
    static Content load(const QString& path, int maxTextBytes = 512 * 1024);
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

    // The keys the preview keeps while its text has the focus, instead of the window's commands with the same
    // key (Ctrl+C would copy the files, Ctrl+A select all of the list). The one list: add a key here.
    // While editing, the text box keeps its usual editing keys anyway. (Ctrl+F: file.find decides, see above.)
    static QList<QKeySequence::StandardKey> ownKeys();
    bool openFind();                          // false when there is no text to search
    void closeFind();
    // File Find's "Containing" text: the find bar opens with it for every text shown until it is closed
    void takeSearch(const QString& text, bool regex, bool caseSensitive);
    bool findIsRegex() const;
    bool findNext(bool backward = false);     // false: not found
    bool findBarVisible() const;
    int findMatches() const { return int(m_matchStarts.size()); }
    int findCurrent() const;                  // 1-based number of the selected match, 0 = none
    // The marks on the text's scrollbar: where the matches are (0..1 of the text), the selected one (-1: none)
    QList<double> scrollMarks() const;
    double currentScrollMark() const;

signals:
    void loaded(const QString& path);   // the content of `path` is on screen

protected:
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool eventFilter(QObject* obj, QEvent* e) override;

private:
    void present(const QString& path, const Content& c);
    void updateEditUi();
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

    QLabel* m_title;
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
    Content m_shown;     // what is on screen (for editing: encoding, line ends, the text as loaded)
    QWidget* m_editBar;
    QToolButton* m_edit;
    QToolButton* m_save;
    QToolButton* m_cancel;
};
