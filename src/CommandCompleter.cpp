// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "CommandCompleter.h"
#include "CommandRegistry.h"
#include "Icons.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QKeyEvent>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QStandardItemModel>
#include <QTextBlock>
#include <QTextDocument>
#include <algorithm>

/// Proposals for `edit` from now on (the completer belongs to the edit)
CommandCompleter* CommandCompleter::attach(QPlainTextEdit* edit)
{
    if (auto* existing = edit->findChild<CommandCompleter*>(QString(), Qt::FindDirectChildrenOnly)) return existing;
    return new CommandCompleter(edit);
}

/// One line for the command fields' tooltips: that proposals come, and how
QString CommandCompleter::hint()
{
    return tr("While typing, commands and their switches are proposed (Ctrl+Space: always).");
}

/// Proposals for edit from now on (the completer belongs to the edit): the list opens when a character is
/// typed and follows the cursor while it is open. Example: new CommandCompleter(commandEdit)
CommandCompleter::CommandCompleter(QPlainTextEdit* edit)
    : QObject(edit), m_edit(edit)
{
    setObjectName("commandCompleter");
    m_model = new QStandardItemModel(this);
    m_completer = new QCompleter(m_model, this);
    m_completer->setWidget(edit);
    m_completer->setCompletionMode(QCompleter::UnfilteredPopupCompletion);   // the list is made here
    m_completer->setMaxVisibleItems(12);
    QAbstractItemView* popup = m_completer->popup();
    popup->setObjectName("commandProposals");
    popup->installEventFilter(this);   // after the completer's own filter, so it sees the keys first
    edit->installEventFilter(this);

    connect(m_completer, qOverload<const QModelIndex&>(&QCompleter::activated), this,
            [this](const QModelIndex& i) { insert(i.data(Qt::UserRole).toString()); });
    connect(edit->document(), &QTextDocument::contentsChange, this, [this](int pos, int removed, int added) {
        if (m_inserting || !m_edit->hasFocus()) return;
        const bool typed = removed == 0 && added == 1 && !m_edit->document()->characterAt(pos).isSpace();
        if (typed) scheduleRefresh(true);
        else if (m_completer->popup()->isVisible()) {
            if (added == 0 && removed == 1) scheduleRefresh(false);   // Backspace: the list follows
            else m_completer->popup()->hide();
        }
    });
    connect(edit, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        if (!m_inserting && m_completer->popup()->isVisible()) scheduleRefresh(false);
    });
}

/// Refreshes the list once the edit has moved its cursor (queued; several calls count once). open: open the
/// list if it is closed.
void CommandCompleter::scheduleRefresh(bool open)
{
    m_pendingOpen = m_pendingOpen || open;
    if (m_pending) return;
    m_pending = true;
    QMetaObject::invokeMethod(this, [this] {
        const bool open = m_pendingOpen;
        m_pending = m_pendingOpen = false;
        refresh(open);
    }, Qt::QueuedConnection);
}

/// Ctrl+Space in the edit opens the list; in the open list Enter, Return and Tab take the chosen proposal and
/// Esc closes the list (not the dialog).
bool CommandCompleter::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() != QEvent::KeyPress) return QObject::eventFilter(watched, event);
    auto* ke = static_cast<QKeyEvent*>(event);
    if (watched == m_edit) {   // Ctrl+Space: the list, also for an empty word
        if (ke->key() == Qt::Key_Space && (ke->modifiers() & Qt::ControlModifier) && !m_edit->isReadOnly()) {
            refresh(true);
            return true;
        }
        return false;
    }
    // the list is open (its keys come here first)
    QAbstractItemView* popup = m_completer->popup();
    switch (ke->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Tab: {
        const QModelIndex i = popup->currentIndex();
        if (!i.isValid()) return false;   // nothing chosen: the key goes on to the edit
        popup->hide();
        insert(i.data(Qt::UserRole).toString());
        return true;
    }
    case Qt::Key_Escape:   // closes the list, not the dialog
        popup->hide();
        return true;
    default:
        return false;
    }
}

/// Inside a comment or quotes at the end of `text` (the document up to the cursor)? As parseFunction
/// reads them: // and /* only at the start of a line or after a blank, not inside quotes.
static bool inCommentOrQuotes(const QString& text)
{
    bool block = false, quote = false, lineComment = false, afterBlank = true;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text.at(i);
        const QChar next = i + 1 < text.size() ? text.at(i + 1) : QChar();
        if (c == u'\n') { quote = lineComment = false; afterBlank = true; continue; }
        if (lineComment) continue;
        if (block) {
            if (c == u'*' && next == u'/') { block = false; ++i; afterBlank = false; }
            continue;
        }
        if (quote) { if (c == u'"') quote = false; afterBlank = false; continue; }
        if (c == u'"') quote = true;
        else if (afterBlank && c == u'/' && next == u'/') lineComment = true;
        else if (afterBlank && c == u'/' && next == u'*') { block = true; ++i; }
        afterBlank = c.isSpace();
    }
    return block || quote || lineComment;
}

/// The command named name (its id, also in other upper / lower case); nullptr if there is none.
static const Command* findCommand(const QString& name)
{
    const CommandRegistry& r = CommandRegistry::instance();
    if (const Command* c = r.find(name)) return c;
    for (const Command* c : r.all())
        if (c->id.compare(name, Qt::CaseInsensitive) == 0) return c;
    return nullptr;
}

/// What is typed at the cursor: the word with its start, whether it is the line's first word, the line's
/// command and the switches already written; not valid inside comments, quotes or values.
CommandCompleter::Context CommandCompleter::context() const
{
    Context c;
    if (m_edit->isReadOnly()) return c;
    const QTextCursor cur = m_edit->textCursor();
    if (cur.hasSelection()) return c;
    const QString docText = m_edit->toPlainText();
    if (inCommentOrQuotes(docText.left(cur.position()))) return c;
    const QString before = cur.block().text().left(cur.positionInBlock());
    int ws = before.size();
    while (ws > 0 && !before.at(ws - 1).isSpace()) --ws;
    c.word = before.mid(ws);
    if (c.word.contains(u'=') || c.word.contains(u'"')) return c;   // a value
    c.wordStart = cur.block().position() + ws;
    const QStringList words = before.left(ws).split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
    c.firstWord = words.isEmpty();
    if (!c.firstWord) {
        const Command* cmd = findCommand(words.first());
        if (cmd) {
            c.id = cmd->id;
            for (int i = 1; i < words.size(); ++i) c.used << words.at(i).section(u'=', 0, 0).toLower();
        } else if (!c.word.startsWith(u'{')) {
            return c;   // a program (only the codes are offered) or a typo
        }
    }
    c.valid = true;
    return c;
}

/// The proposals for context c, best first: commands for the first word, else the command's switches and
/// NAME= arguments not written yet, or the selection codes for a word starting with {.
QList<CommandCompleter::Proposal> CommandCompleter::proposalsFor(const Context& c) const
{
    QList<Proposal> out;
    if (!c.valid) return out;
    const QString w = c.word;
    auto starts = [&w](const QString& s) { return s.startsWith(w, Qt::CaseInsensitive); };

    if (c.firstWord) {
        if (w.startsWith(u'{')) return out;
        struct Ranked { int rank; Proposal p; };
        QList<Ranked> ranked;
        for (const Command* cmd : CommandRegistry::instance().all()) {
            QString name = cmd->text;
            name.remove(u'&');
            const QString tail = cmd->id.section(u'.', -1);
            int rank = -1;
            if (starts(cmd->id)) rank = 0;
            else if (starts(tail)) rank = 1;
            else if (cmd->id.contains(w, Qt::CaseInsensitive) || name.contains(w, Qt::CaseInsensitive)) rank = 2;
            if (rank < 0) continue;
            const bool takesMore = !CommandRegistry::mainArgument(cmd->id).isEmpty()
                                   || !CommandRegistry::switchesOf(cmd->id).isEmpty()
                                   || !CommandRegistry::keysOf(cmd->id).isEmpty();
            Proposal p;
            p.insert = takesMore ? cmd->id + u' ' : cmd->id;
            p.display = name.isEmpty() || name.compare(cmd->id, Qt::CaseInsensitive) == 0
                            ? cmd->id : QStringLiteral("%1  –  %2").arg(cmd->id, name);
            p.icon = cmd->iconName;
            p.tip = CommandRegistry::argumentExample(cmd->id);
            ranked << Ranked{rank, p};
        }
        std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) {
            return a.rank != b.rank ? a.rank < b.rank : a.p.insert.compare(b.p.insert, Qt::CaseInsensitive) < 0;
        });
        for (const Ranked& r : std::as_const(ranked)) out << r.p;
        return out;
    }

    if (w.startsWith(u'{')) {   // the selection codes
        for (const CommandRegistry::SelectionCode& code : CommandRegistry::selectionCodes())
            if (code.code.startsWith(w))   // case matters: {f} is one file, {F} all of them
                out << Proposal{code.code, QStringLiteral("%1  –  %2").arg(code.code, code.description), {}, {}};
        return out;
    }
    if (c.id.isEmpty()) return out;
    const bool internal = !c.id.contains(u'.');   // Copy MOVE, Go NEWTAB: written in capitals
    for (const QString& s : CommandRegistry::switchesOf(c.id)) {
        if (c.used.contains(s.toLower()) || !starts(s)) continue;
        const QString word = internal ? s.toUpper() : s;
        out << Proposal{word, QStringLiteral("%1  –  %2").arg(word, tr("switch")), {}, {}};
    }
    for (const QString& k : CommandRegistry::keysOf(c.id)) {
        if (c.used.contains(k.toLower()) || !starts(k)) continue;
        const QString word = (internal ? k.toUpper() : k) + u'=';
        out << Proposal{word, QStringLiteral("%1  –  %2").arg(word, tr("followed by a value")), {}, {}};
    }
    return out;
}

/// What would be offered at the cursor now (the text each proposal puts in place); for tests
QStringList CommandCompleter::proposals() const
{
    QStringList out;
    for (const Proposal& p : proposalsFor(context())) out << p.insert;
    return out;
}

/// Fills the list from the cursor's context and shows it at the cursor (open: also when it was closed);
/// nothing to offer, or only what is written already, closes it.
void CommandCompleter::refresh(bool open)
{
    QAbstractItemView* popup = m_completer->popup();
    const Context c = context();
    const QList<Proposal> list = proposalsFor(c);
    // nothing to offer, or only what is written already
    if (list.isEmpty() || (list.size() == 1 && list.first().insert.trimmed().compare(c.word, Qt::CaseInsensitive) == 0)) {
        popup->hide();
        return;
    }
    if (!open && !popup->isVisible()) return;
    m_wordStart = c.wordStart;
    m_model->clear();
    for (const Proposal& p : list) {
        auto* item = new QStandardItem(p.display);
        item->setData(p.insert, Qt::UserRole);
        if (!p.icon.isEmpty()) item->setIcon(Icons::get(p.icon));
        if (!p.tip.isEmpty()) item->setToolTip(tr("For example: %1").arg(p.tip));
        item->setEditable(false);
        m_model->appendRow(item);
    }
    m_completer->setCompletionPrefix(QString());
    popup->setCurrentIndex(m_completer->completionModel()->index(0, 0));
    QRect r = m_edit->cursorRect();
    r.translate(m_edit->viewport()->pos());
    r.setWidth(popup->sizeHintForColumn(0) + popup->verticalScrollBar()->sizeHint().width() + 8);
    m_completer->complete(r);
}

/// Puts `text` in place of the word at the cursor, as taking a proposal does
void CommandCompleter::insert(const QString& text)
{
    if (text.isEmpty()) return;
    const Context c = context();
    if (c.valid) m_wordStart = c.wordStart;
    QTextCursor cur = m_edit->textCursor();
    const int end = cur.position();
    if (m_wordStart > end) return;
    // the rest of the word after the cursor goes as well ("nav.go|to")
    const QTextBlock block = cur.block();
    if (m_wordStart < block.position()) return;   // the word is no longer on this line
    const QString blockText = block.text();
    int after = cur.positionInBlock();
    while (after < blockText.size() && !blockText.at(after).isSpace()) ++after;
    cur.setPosition(m_wordStart);
    cur.setPosition(block.position() + after, QTextCursor::KeepAnchor);
    m_inserting = true;
    cur.insertText(text);
    m_edit->setTextCursor(cur);
    m_inserting = false;
    m_completer->popup()->hide();
}
