// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "CommandForm.h"
#include "CommandCompleter.h"
#include "CommandRegistry.h"
#include "Commands.h"
#include "DisplayConfig.h"
#include "ToolbarBuilder.h"
#include "Icons.h"
#include "ToolbarEditor.h"

#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QToolButton>

namespace {
/// A hidden, word-wrapping note under a field, named name (for tests).
QLabel* noteLabel(const QString& name)
{
    auto* l = new QLabel;
    l->setObjectName(name);
    l->setWordWrap(true);
    l->hide();
    return l;
}

/// One form row: the stretched widgets, then the others (aligned to the top); *first (if given) gets the row.
QWidget* rowOf(std::initializer_list<QWidget*> stretched, std::initializer_list<QWidget*> rest, QWidget** first = nullptr)
{
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    for (QWidget* s : stretched) h->addWidget(s, 1);
    for (QWidget* r : rest) h->addWidget(r, 0, Qt::AlignTop);
    if (first) *first = w;
    return w;
}

/// text in small print (escaped), for the notes under the fields.
QString small(const QString& text) { return QStringLiteral("<small>%1</small>").arg(text.toHtmlEscaped()); }
}

/// Builds the rows Command, Label, Tooltip, Icon and Shortcut with their buttons and notes; the object names
/// start with prefix. Example: auto* form = new CommandForm("item", box)
CommandForm::CommandForm(const QString& prefix, QWidget* parent)
    : QWidget(parent)
{
    setObjectName(prefix + QStringLiteral("Form"));
    m_form = new QFormLayout(this);
    m_form->setContentsMargins(0, 0, 0, 0);

    // ---- Command
    m_command = new QPlainTextEdit;
    m_command->setObjectName(prefix + QStringLiteral("Command"));
    m_command->setTabChangesFocus(true);
    m_command->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_command->setFixedHeight(m_command->fontMetrics().lineSpacing() * 4 + 12);
    m_command->setPlaceholderText(tr("A command, or one per line (run top to bottom; comments: // or /* */)"));
    m_command->setToolTip(tr("A command, with its value after it: nav.goto D:\\Projects, item.run notepad.exe {path},\n"
                             "view.sortBy size order=descending, or a one-line command (Copy D:\\Backup MOVE).\n"
                             "Several lines run one after the other; the action takes its name and icon from the first.\n"
                             "// comments to the end of the line, /* ... */ also over several lines\n"
                             "(at the start of a line or after a blank, not inside quotes).\n"
                             "A program with its arguments also works: echo.exe {F!}  (on the PATH, or its full path).\n"
                             "Codes for the selection: {f} the first file, {F} all files, {d} {D} folders, {o} {O} both;\n"
                             "{f!} needs one (else nothing runs), {f?} may be missing;\n"
                             "{fd!} the same in the destination (the other side), {fs!} in the source.")
                          + u'\n' + CommandCompleter::hint());
    CommandCompleter::attach(m_command);
    m_folder = new QToolButton;
    m_folder->setObjectName(prefix + QStringLiteral("ChooseFolder"));
    m_folder->setIcon(Icons::get(QStringLiteral("folder-open")));
    m_folder->setToolTip(tr("Choose a folder: written after the command (Go To when there is none)"));
    m_codes = codesButton(m_command);
    // the scripts folder, as the action "Open Scripts Folder...": each *.js file there is a command of its own
    auto* scripts = new QToolButton;
    scripts->setObjectName(prefix + QStringLiteral("OpenScripts"));
    scripts->setIcon(Icons::get(QStringLiteral("system-run")));
    scripts->setToolTip(tr("Open the scripts folder: each JavaScript file (*.js) there is a command of its own\n"
                           "(after Settings > Reload Scripts)"));
    connect(scripts, &QToolButton::clicked, this, [] { CmdRun::SettingsOpenScripts(nullptr, {}); });
    m_form->addRow(tr("Command"), rowOf({m_command}, {m_codes, m_folder, scripts}));
    m_status = noteLabel(prefix + QStringLiteral("CommandStatus"));
    m_form->addRow(QString(), m_status);

    // ---- Label (and what a user puts beside it)
    m_label = new QLineEdit;
    m_label->setObjectName(prefix + QStringLiteral("Label"));
    m_lock = new QToolButton;
    m_lock->setObjectName(prefix + QStringLiteral("Lock"));
    m_lock->setCheckable(true);
    m_lock->setAutoRaise(true);
    m_lock->setIcon(Icons::get(QStringLiteral("builtin:lock")));
    m_form->addRow(tr("Label"), rowOf({m_label}, {m_lock}, &m_labelRow));
    connect(m_lock, &QToolButton::toggled, this, [this] { showLockState(); changed(); });
    showLockState();

    // ---- Tooltip
    m_tip = new QLineEdit;
    m_tip->setObjectName(prefix + QStringLiteral("Tip"));
    m_tip->setPlaceholderText(tr("(the command's name)"));
    m_form->addRow(tr("Tooltip"), m_tip);

    // ---- Icon: a preview to click (choose a file), the file or theme name, Browse..., Default
    m_iconPreview = new QToolButton;
    m_iconPreview->setObjectName(prefix + QStringLiteral("IconPreview"));
    m_iconPreview->setIconSize(QSize(24, 24));
    m_iconPreview->setFixedSize(32, 32);
    m_iconPreview->setAutoRaise(true);
    m_iconPreview->setToolTip(tr("Choose a picture file"));
    m_icon = new QLineEdit;
    m_icon->setObjectName(prefix + QStringLiteral("Icon"));
    auto* browse = new QToolButton;
    browse->setObjectName(prefix + QStringLiteral("IconBrowse"));
    browse->setText(tr("Browse..."));
    browse->setToolTip(tr("Use a picture file (PNG, ICO, SVG, ...) as the icon"));
    auto* clearIcon = new QToolButton;
    clearIcon->setObjectName(prefix + QStringLiteral("IconClear"));
    clearIcon->setText(tr("Default"));
    clearIcon->setToolTip(tr("Back to the command's own icon"));
    m_iconRow = new QWidget;
    {
        auto* h = new QHBoxLayout(m_iconRow);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(m_iconPreview);
        h->addWidget(m_icon, 1);
        h->addWidget(browse);
        h->addWidget(clearIcon);
    }
    m_form->addRow(tr("Icon"), m_iconRow);
    m_iconStatus = noteLabel(prefix + QStringLiteral("IconStatus"));
    m_form->addRow(QString(), m_iconStatus);

    // ---- Shortcut
    m_shortcut = new QKeySequenceEdit;
    m_shortcut->setObjectName(prefix + QStringLiteral("Shortcut"));
    auto* clearKey = new QToolButton;
    clearKey->setObjectName(prefix + QStringLiteral("ShortcutClear"));
    clearKey->setText(tr("Clear"));
    m_shortcutRow = rowOf({m_shortcut}, {clearKey});
    m_form->addRow(tr("Shortcut"), m_shortcutRow);
    m_keyNote = noteLabel(prefix + QStringLiteral("ShortcutNote"));
    m_keyNote->setStyleSheet(QStringLiteral("color:#c0392b;"));
    m_form->addRow(QString(), m_keyNote);

    // ---- wiring: the command counts as typed, the others when done
    connect(m_command, &QPlainTextEdit::textChanged, this, [this] {
        m_error.clear();
        showCommandState();
        showIconState();
        changed();
    });
    connect(m_label, &QLineEdit::editingFinished, this, &CommandForm::changed);
    connect(m_tip, &QLineEdit::editingFinished, this, &CommandForm::changed);
    connect(m_icon, &QLineEdit::textChanged, this, &CommandForm::showIconState);
    connect(m_icon, &QLineEdit::editingFinished, this, &CommandForm::changed);
    connect(m_iconPreview, &QToolButton::clicked, this, &CommandForm::chooseIcon);
    connect(browse, &QToolButton::clicked, this, &CommandForm::chooseIcon);
    connect(clearIcon, &QToolButton::clicked, this, [this] { m_icon->clear(); changed(); });
    connect(m_shortcut, &QKeySequenceEdit::keySequenceChanged, this, [this] { showKeyUse(); changed(); });
    connect(clearKey, &QToolButton::clicked, m_shortcut, &QKeySequenceEdit::clear);
    connect(m_folder, &QToolButton::clicked, this, &CommandForm::chooseFolder);
    showCommandState();
    showIconState();
}

/// Emits edited(), unless the fields are being filled by the program.
void CommandForm::changed()
{
    if (!m_loading) emit edited();
}

/// Shows an action's fields: its command (when the caller made the command editable; set that first), label,
/// tooltip, icon, shortcut and lock. An empty item clears them. Does not count as an edit. The one loading of
/// these fields, for the Command Editor and the Toolbars and Context Menus tabs.
/// Example: form->load(QJsonObject{{"command", "nav.home"}, {"label", "Home"}})
void CommandForm::load(const QJsonObject& item)
{
    if (m_editable) setCommand(ToolbarEditor::commandText(item));
    setLabel(item.value("label").toString());
    setTip(item.value("tip").toString());
    setIcon(item.value("icon").toString());
    setShortcut(item.value("shortcut").toString());
    setLocked(item.value("locked").toBool());
}

/// Writes the fields back into item; an empty field removes its key. Only the rows shown are taken (a menu
/// has no shortcut, a menu entry no tooltip). The command only when it can be edited and is not empty (an
/// empty one keeps the old command); a different command drops the old arguments and the entry's "id".
/// The one saving of these fields (see load).
void CommandForm::store(QJsonObject& item) const
{
    auto setOrRemove = [&item](const char* key, const QString& v) {
        if (v.trimmed().isEmpty()) item.remove(QLatin1String(key)); else item[QLatin1String(key)] = v.trimmed();
    };
    setOrRemove("label", label());
    if (rowVisible(TipRow)) setOrRemove("tip", tip());
    if (rowVisible(IconRow)) setOrRemove("icon", icon());
    if (rowVisible(ShortcutRow)) setOrRemove("shortcut", shortcut());
    if (locked()) item["locked"] = true; else item.remove("locked");
    const QString typed = command();
    if (!commandEditable() || typed.trimmed().isEmpty() || typed.trimmed() == ToolbarEditor::commandText(item)) return;
    const Command* was = CommandRegistry::leadCommand(ToolbarEditor::commandText(item));
    const Command* now = CommandRegistry::leadCommand(typed);
    if (was != now) {   // a different command: the old arguments and object name no longer fit
        item.remove("command");
        item.remove("args");
        item.remove("id");
    }
    ToolbarEditor::storeCommand(item, typed);
}

/// Whether row is shown (set by setRowVisible; also before the form itself is shown).
bool CommandForm::rowVisible(Row row) const
{
    QWidget* w = row == CommandRow ? m_command->parentWidget() : row == LabelRow ? m_labelRow
               : row == TipRow ? static_cast<QWidget*>(m_tip) : row == IconRow ? m_iconRow : m_shortcutRow;
    int r = -1;
    m_form->getWidgetPosition(w, &r, nullptr);
    return r >= 0 && m_form->isRowVisible(r);
}

/// Shows or hides a row with its note. Example: form->setRowVisible(CommandForm::TipRow, false)
void CommandForm::setRowVisible(Row row, bool on)
{
    switch (row) {
    case CommandRow:
        m_form->setRowVisible(m_command->parentWidget(), on);
        m_form->setRowVisible(m_status, on);
        if (on) showCommandState();
        break;
    case LabelRow: m_form->setRowVisible(m_labelRow, on); break;
    case TipRow: m_form->setRowVisible(m_tip, on); break;
    case IconRow:
        m_form->setRowVisible(m_iconRow, on);
        m_form->setRowVisible(m_iconStatus, on);
        if (on) showIconState();
        break;
    case ShortcutRow:
        m_form->setRowVisible(m_shortcutRow, on);
        m_form->setRowVisible(m_keyNote, on);
        if (on) showKeyUse();
        break;
    }
}

/// Whether the entry has a command of its own; read-only (a menu): shownText stands in its place.
void CommandForm::setCommandEditable(bool on, const QString& shownText)
{
    m_loading = true;
    m_editable = on;
    applyCommandAccess();
    if (!on) m_command->setPlainText(shownText);
    m_loading = false;
    showCommandState();
    showIconState();
}

/// Whether the command can be edited now (not a menu, not locked outside Expert mode).
bool CommandForm::commandEditable() const { return !m_command->isReadOnly(); }

/// The command field's tooltip: text plus the line on proposals (CommandCompleter::hint).
void CommandForm::setCommandToolTip(const QString& text)
{
    m_command->setToolTip(text + u'\n' + CommandCompleter::hint());
}

/// The shortcut field's tooltip.
void CommandForm::setShortcutToolTip(const QString& text) { m_shortcut->setToolTip(text); }
/// The label field's tooltip.
void CommandForm::setLabelToolTip(const QString& text) { m_label->setToolTip(text); }

/// Puts the cursor into the label field, its text selected.
void CommandForm::focusLabel()
{
    m_label->setFocus();
    m_label->selectAll();
}

/// The name of the Label row ("Name" for a key without a button).
void CommandForm::setLabelTitle(const QString& text)
{
    if (auto* l = qobject_cast<QLabel*>(m_form->labelForField(m_labelRow))) l->setText(text);
}

/// The note shown under an empty command ("" = none).
void CommandForm::setEmptyCommandMessage(const QString& text)
{
    m_emptyMessage = text;
    showCommandState();
}

/// How to find who else has a key: check gets the portable key and returns the users ("" = nobody),
/// shown under the shortcut.
void CommandForm::setKeyCheck(std::function<QString(const QString&)> check)
{
    m_keyCheck = std::move(check);
    showKeyUse();
}

/// Shows text (red) under the command until the next change.
void CommandForm::showError(const QString& text)
{
    m_error = text;
    showCommandState();
}

/// The command as typed, without trailing blanks; empty when it is read-only (a menu, or locked outside
/// Expert mode): then the old one stays.
QString CommandForm::command() const
{
    if (m_command->isReadOnly()) return QString();
    QString cmd = m_command->toPlainText();
    while (!cmd.isEmpty() && cmd.back().isSpace()) cmd.chop(1);
    return cmd;
}

/// Fills the command field (does not count as an edit).
void CommandForm::setCommand(const QString& text)
{
    m_loading = true;
    m_command->setPlainText(text);
    m_loading = false;
}

/// The label (trimmed; "" = the command's name).
QString CommandForm::label() const { return m_label->text().trimmed(); }
/// Fills the label field.
void CommandForm::setLabel(const QString& text) { m_label->setText(text); }
/// The tooltip (trimmed).
QString CommandForm::tip() const { return m_tip->text().trimmed(); }
/// Fills the tooltip field.
void CommandForm::setTip(const QString& text) { m_tip->setText(text); }
/// The icon as typed (picture file or theme name, trimmed).
QString CommandForm::icon() const { return m_icon->text().trimmed(); }

/// Fills the icon field (does not count as an edit).
void CommandForm::setIcon(const QString& name)
{
    m_loading = true;
    m_icon->setText(name);
    m_loading = false;
}

/// The key, its first chord only, portable ("Ctrl+Shift+F"); "" = none.
QString CommandForm::shortcut() const
{
    return m_shortcut->keySequence().toString(QKeySequence::PortableText).section(u',', 0, 0);
}

/// Fills the shortcut field (does not count as an edit) and shows who else has the key.
void CommandForm::setShortcut(const QString& portable)
{
    m_loading = true;
    m_shortcut->setKeySequence(QKeySequence(portable));
    m_loading = false;
    showKeyUse();
}

/// Puts w beside the label field, before the lock (e.g. "Show label").
void CommandForm::addLabelExtra(QWidget* w)
{
    auto* h = static_cast<QHBoxLayout*>(m_labelRow->layout());
    h->insertWidget(h->indexOf(m_lock), w);
}

/// Whether the lock is on ("locked": the action is deleted and its command changed only in Expert mode).
bool CommandForm::locked() const { return m_lock->isChecked(); }

/// Sets the lock (does not count as an edit). In Expert mode it is clicked to lock or unlock; otherwise it
/// shows only on a locked action, greyed, and the command is read-only.
void CommandForm::setLocked(bool on)
{
    m_loading = true;
    m_lock->setChecked(on);
    m_loading = false;
    showLockState();
}

/// Whether the entry can be locked at all; false: the lock is never shown (a key without a button).
void CommandForm::setLockAvailable(bool on)
{
    m_lockAvailable = on;
    showLockState();
}

/// Makes the command read-only (with its buttons greyed) when the entry has no command of its own
/// (setCommandEditable) or is locked outside Expert mode.
void CommandForm::applyCommandAccess()
{
    const bool lockedOut = m_lockAvailable && m_lock->isChecked() && !DisplayConfig::expert();
    const bool on = m_editable && !lockedOut;
    m_command->setReadOnly(!on);
    m_codes->setEnabled(on);
    m_folder->setEnabled(on);
}


/// Shows the lock (in Expert mode, or on a locked action) with its tooltip, and the command's access.
void CommandForm::showLockState()
{
    const bool expert = DisplayConfig::expert(), on = m_lock->isChecked();
    m_lock->setVisible(m_lockAvailable && (expert || on));
    m_lock->setEnabled(expert);
    m_lock->setToolTip(!expert ? ToolbarBuilder::lockedMessage()
                       : on    ? tr("Locked: this action can be deleted and its command changed only in Expert mode. "
                                    "Click to unlock it.")
                               : tr("Not locked. Click to lock it: then it can be deleted and its command changed "
                                    "only in Expert mode."));
    applyCommandAccess();
}

/// A row of the user's own after the common rows.
void CommandForm::addRow(const QString& label, QWidget* w) { m_form->addRow(label, w); }

/// Under the command: why it cannot run (red), else an example of what may follow its name (gray)
void CommandForm::showCommandState()
{
    QString err = m_error, example;
    const Command* lead = nullptr;
    if (!m_command->isReadOnly()) {
        const QString text = m_command->toPlainText().trimmed();
        if (text.isEmpty()) {
            if (err.isEmpty()) err = m_emptyMessage;
        } else {
            QString unknown;
            lead = CommandRegistry::leadCommand(text, &unknown);
            if (err.isEmpty()) err = unknown;
            QString id;
            QVariantMap args;
            if (err.isEmpty() && !text.contains(u'\n') && CommandRegistry::parseLine(text, &id, &args))
                example = CommandRegistry::argumentExample(id);
        }
    }
    m_label->setPlaceholderText(lead ? lead->text : tr("(the command's name)"));
    m_tip->setPlaceholderText(lead ? lead->text : tr("(the command's name)"));
    m_status->setStyleSheet(err.isEmpty() ? QString() : QStringLiteral("color:#c0392b;"));
    m_status->setEnabled(!err.isEmpty());   // an example is drawn gray
    m_status->setText(!err.isEmpty() ? small(err) : example.isEmpty() ? QString() : small(tr("For example: %1").arg(example)));
    m_status->setVisible(!m_status->text().isEmpty() && m_command->isVisibleTo(this));
}

/// The icon the entry will show, and why: its own file, the theme, or a warning when the file is missing
void CommandForm::showIconState()
{
    const Command* lead = m_command->isReadOnly() ? nullptr : CommandRegistry::leadCommand(m_command->toPlainText().trimmed());
    const QString fallback = lead ? lead->iconName : QString();
    m_icon->setPlaceholderText(fallback.isEmpty() ? tr("picture file or theme icon name (none)")
                                                  : tr("picture file or theme icon name (default: %1)").arg(fallback));
    const QString v = m_icon->text().trimmed();
    QIcon icon = Icons::get(v);
    QString state;
    bool bad = false;
    if (v.isEmpty()) {
        state = Icons::theme().isEmpty() ? QString() : tr("Icon theme: %1").arg(Icons::theme());
    } else if (Icons::isFile(v)) {
        const QString f = Icons::resolveFile(v);
        if (f.isEmpty()) { state = tr("File not found: the default icon is shown instead"); bad = true; }
        else if (icon.isNull()) { state = tr("This picture cannot be read: the default icon is shown instead"); bad = true; }
        else state = QDir::toNativeSeparators(f);
    } else if (icon.isNull()) {
        state = tr("No icon with this name in the icon theme or the system");
        bad = true;
    }
    if (icon.isNull()) icon = Icons::get(fallback);
    m_iconPreview->setIcon(icon);
    m_iconStatus->setText(state.isEmpty() ? QString() : small(state));
    m_iconStatus->setStyleSheet(bad ? QStringLiteral("color:#c0392b;") : QString());
    m_iconStatus->setVisible(!state.isEmpty() && m_iconRow->isVisibleTo(this));
}

/// Under the shortcut: who else has the key ("Also used by: ..."), from setKeyCheck.
void CommandForm::showKeyUse()
{
    const QString key = shortcut();
    const QString other = m_keyCheck && !key.isEmpty() ? m_keyCheck(key) : QString();
    m_keyNote->setText(other.isEmpty() ? QString() : small(tr("Also used by: %1. Only one of them works.").arg(other)));
    m_keyNote->setVisible(!other.isEmpty() && m_shortcutRow->isVisibleTo(this));
}

/// A folder, written as the command's value: "nav.goto D:\Projects" (a command that takes no folder,
/// or none at all, becomes Go To).
void CommandForm::chooseFolder()
{
    QString id;
    QVariantMap args;
    const QString text = m_command->toPlainText().trimmed();
    const bool parsed = !text.contains(u'\n') && CommandRegistry::parseLine(text, &id, &args);
    static const QStringList folderKeys{"path", "dir", "to"};
    QString key = parsed ? CommandRegistry::mainArgument(id) : QString();
    if (!folderKeys.contains(key)) key.clear();   // the command's main value is not a folder
    if (key.isEmpty()) { id = QString(Cmd::NavGoto); args.clear(); key = QStringLiteral("path"); }
    const QString start = args.value(key).toString();
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Folder"), start.isEmpty() ? QDir::homePath() : start);
    if (dir.isEmpty()) return;
    args[key] = QDir::toNativeSeparators(dir);
    m_command->setPlainText(CommandRegistry::formatLine(id, args));   // counts as typed
}

/// The Browse... button: a picture file for the icon (starting in the icon folder); stored as Icons::storedName.
void CommandForm::chooseIcon()
{
    QString start = Icons::resolveFile(m_icon->text().trimmed());
    if (start.isEmpty()) { QDir().mkpath(Icons::userFolder()); start = Icons::userFolder(); }
    const QString f = QFileDialog::getOpenFileName(this, tr("Icon File"), start,
                                                   tr("Pictures (%1)").arg(Icons::fileFilters().join(' '))
                                                       + QStringLiteral(";;") + tr("All files (*)"));
    if (f.isEmpty()) return;
    m_icon->setText(QDir::toNativeSeparators(Icons::storedName(f)));
    changed();
}

/// The {…} button: a menu of the selection codes, inserted at the cursor
QToolButton* CommandForm::codesButton(QPlainTextEdit* edit, QWidget* parent)
{
    auto* b = new QToolButton(parent);
    b->setObjectName("commandCodes");
    b->setText(QStringLiteral("{…}"));
    b->setToolTip(tr("Insert a code for the selected files and folders"));
    b->setPopupMode(QToolButton::InstantPopup);
    auto* m = new QMenu(b);
    m->setObjectName("commandCodesMenu");
    QString group;
    for (const CommandRegistry::SelectionCode& c : CommandRegistry::selectionCodes()) {
        // the source's required ones, its optional ones, then the destination's ("!", "?", "d!", "d?")
        const QString g = c.code.mid(2, c.code.size() - 3);
        if (!group.isEmpty() && g != group) m->addSeparator();
        group = g;
        QAction* a = m->addAction(QStringLiteral("%1\t%2").arg(c.code, c.description));
        a->setData(c.code);
        QObject::connect(a, &QAction::triggered, edit, [edit, code = c.code] {
            QTextCursor cur = edit->textCursor();
            const QString before = cur.block().text().left(cur.positionInBlock());
            cur.insertText((before.isEmpty() || before.endsWith(u' ') ? QString() : QStringLiteral(" ")) + code);
            edit->setTextCursor(cur);
            edit->setFocus();
        });
    }
    m->addSeparator();
    QAction* help = m->addAction(tr("! = needed: without such an item nothing runs.   ? = may be missing."));
    help->setEnabled(false);
    b->setMenu(m);
    return b;
}
