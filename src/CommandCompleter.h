#pragma once
#include <QObject>
#include <QStringList>

class QCompleter;
class QPlainTextEdit;
class QStandardItemModel;

// Proposals while a command is typed into a command field (Customize Toolbars, the Command Editor).
// The first word of a line offers the commands, with their name and picture: those whose id starts with
// the typed text first, then those whose part after the dot does ("goto" -> nav.goto), then any whose id
// or name contains it. A later word offers the switches and NAME= arguments of the line's command (not
// those already written), and a word starting with { the selection codes. Nothing inside comments or
// quotes, and nothing for values (after =). The list opens while typing, Ctrl+Space opens it at any time;
// Enter, Tab or a click puts the proposal in place of the word, Esc closes it.
class CommandCompleter : public QObject
{
    Q_OBJECT
public:
    // Proposals for `edit` from now on (the completer belongs to the edit)
    static CommandCompleter* attach(QPlainTextEdit* edit);

    // One line for the command fields' tooltips: that proposals come, and how
    static QString hint();

    QCompleter* completer() const { return m_completer; }
    // What would be offered at the cursor now (the text each proposal puts in place); for tests
    QStringList proposals() const;
    // Puts `text` in place of the word at the cursor, as taking a proposal does
    void insert(const QString& text);

private:
    explicit CommandCompleter(QPlainTextEdit* edit);
    bool eventFilter(QObject* watched, QEvent* event) override;

    struct Context {
        bool valid = false;
        bool firstWord = false;   // the command's name is typed
        int wordStart = 0;        // in the document
        QString word;             // from its start to the cursor
        QString id;               // the line's command (later words only; "" if none is known)
        QStringList used;         // switches and NAME= arguments already on the line (lower case)
    };
    struct Proposal {
        QString insert, display, icon, tip;
    };
    Context context() const;
    QList<Proposal> proposalsFor(const Context& c) const;
    void refresh(bool open);
    void scheduleRefresh(bool open);

    QPlainTextEdit* m_edit;
    QCompleter* m_completer;
    QStandardItemModel* m_model;
    int m_wordStart = 0;
    bool m_inserting = false;
    bool m_pending = false, m_pendingOpen = false;
};
