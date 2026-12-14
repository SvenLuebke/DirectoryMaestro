#include "ButtonEditDialog.h"
#include "BarMenu.h"
#include "CommandRegistry.h"
#include "CommandCompleter.h"
#include "Icons.h"
#include "Window.h"
#include "ToolbarEditor.h"
#include "ToolbarBuilder.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

ButtonEditDialog::ButtonEditDialog(Window* l, const QString& barId, const QString& path, QWidget* parent)
    : QDialog(parent ? parent : l), m_window(l), m_bar(barId), m_path(path)
{
    m_item = BarMenu::item(barId, path);
    m_valid = !m_item.isEmpty() && m_item.value("type").toString().isEmpty();
    build(!path.contains(u'/'));
}

ButtonEditDialog::ButtonEditDialog(Window* l, const QJsonObject& item, Kind kind, QWidget* parent)
    : QDialog(parent ? parent : l), m_window(l), m_kind(kind), m_item(item)
{
    m_valid = m_item.value("type").toString().isEmpty();
    build(false);
}

void ButtonEditDialog::build(bool topLevelButton)
{
    setObjectName("buttonEditDialog");
    setWindowTitle(m_kind == Kind::Key ? tr("Command Editor: Key without a Button") : tr("Command Editor"));

    auto* root = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    root->addLayout(form);

    // the picture: a preview to click, the file or theme name beside it
    m_iconButton = new QToolButton;
    m_iconButton->setObjectName("buttonIconPreview");
    m_iconButton->setIconSize(QSize(32, 32));
    m_iconButton->setFixedSize(48, 48);
    m_iconButton->setToolTip(tr("Choose a picture file"));
    m_icon = new QLineEdit;
    m_icon->setObjectName("buttonIcon");
    auto* clearIcon = new QToolButton;
    clearIcon->setText(tr("Default"));
    clearIcon->setToolTip(tr("The command's own picture"));
    auto* iconRow = new QHBoxLayout;
    iconRow->addWidget(m_iconButton);
    iconRow->addWidget(m_icon, 1);
    iconRow->addWidget(clearIcon);
    form->addRow(tr("Picture:"), iconRow);

    m_label = new QLineEdit(m_item.value("label").toString());
    m_label->setObjectName("buttonLabel");
    auto* labelRow = new QHBoxLayout;
    labelRow->addWidget(m_label, 1);
    if (topLevelButton) {   // a button on the bar itself (menu entries always show their text)
        m_showLabel = new QCheckBox(tr("Show label"));
        m_showLabel->setObjectName("buttonShowLabel");
        m_showLabel->setTristate(true);   // partly checked: as the toolbar's button style says
        m_showLabel->setCheckState(!m_item.contains("showLabel") ? Qt::PartiallyChecked
                                   : m_item.value("showLabel").toBool() ? Qt::Checked : Qt::Unchecked);
        m_showLabel->setToolTip(tr("Partly checked: as the toolbar's button style says"));
        labelRow->addWidget(m_showLabel);
    }
    form->addRow(m_kind == Kind::Key ? tr("Name:") : tr("Label:"), labelRow);
    if (m_kind == Kind::Key) m_label->setToolTip(tr("Shown in the list of shortcuts (empty: the command's name)"));

    m_tip = new QLineEdit(m_item.value("tip").toString());
    m_tip->setObjectName("buttonTip");
    form->addRow(tr("Tooltip:"), m_tip);

    m_shortcut = new QKeySequenceEdit(QKeySequence(m_item.value("shortcut").toString()));
    m_shortcut->setObjectName("buttonShortcut");
    auto* clearKey = new QToolButton;
    clearKey->setText(tr("Clear"));
    auto* keyRow = new QHBoxLayout;
    keyRow->addWidget(m_shortcut, 1);
    keyRow->addWidget(clearKey);
    form->addRow(tr("Shortcut:"), keyRow);
    m_keyNote = new QLabel;
    m_keyNote->setObjectName("buttonShortcutNote");
    m_keyNote->setWordWrap(true);
    m_keyNote->setStyleSheet(QStringLiteral("color:#c0392b;"));
    m_keyNote->hide();
    form->addRow(QString(), m_keyNote);
    connect(m_shortcut, &QKeySequenceEdit::keySequenceChanged, this, &ButtonEditDialog::showKeyUse);
    if (m_kind == Kind::Key) {   // no button: no picture, no tooltip
        form->setRowVisible(iconRow, false);
        form->setRowVisible(m_tip, false);
    }

    m_command = new QPlainTextEdit(ToolbarEditor::commandText(m_item));
    m_command->setObjectName("buttonCommand");
    m_command->setTabChangesFocus(true);
    m_command->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_command->setFixedHeight(m_command->fontMetrics().lineSpacing() * 3 + 12);
    m_command->setToolTip(tr("The command, with its value after it: nav.goto D:\\Projects, item.run notepad.exe {path},\n"
                             "Go D:\\Projects NEWTAB. Several lines run one after the other.\n"
                             "A program with its arguments: echo.exe {F!}. Codes for the selection: {f} the first file,\n"
                             "{F} all files, {d} {D} folders, {o} {O} both; ! needed, ? may be missing.")
                          + u'\n' + CommandCompleter::hint());
    CommandCompleter::attach(m_command);
    auto* folder = new QToolButton;
    folder->setObjectName("buttonChooseFolder");
    folder->setIcon(Icons::get(QStringLiteral("folder-open")));
    folder->setToolTip(tr("Choose a folder: written after the command (Go To when there is none)"));
    auto* cmdRow = new QHBoxLayout;
    cmdRow->addWidget(m_command, 1);
    cmdRow->addWidget(ToolbarEditor::codesButton(m_command), 0, Qt::AlignTop);
    cmdRow->addWidget(folder, 0, Qt::AlignTop);
    form->addRow(tr("Command:"), cmdRow);
    m_status = new QLabel;
    m_status->setObjectName("buttonCommandStatus");
    m_status->setWordWrap(true);
    form->addRow(QString(), m_status);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* advanced = buttons->addButton(tr("Advanced..."), QDialogButtonBox::ResetRole);
    advanced->setVisible(m_kind == Kind::BarEntry);   // the others are edited from Customize Toolbars already
    advanced->setObjectName("buttonAdvanced");
    advanced->setToolTip(tr("Customize Toolbars, on this button"));
    root->addWidget(buttons);

    m_icon->setText(m_item.value("icon").toString());
    connect(m_icon, &QLineEdit::textChanged, this, &ButtonEditDialog::showState);
    connect(m_command, &QPlainTextEdit::textChanged, this, &ButtonEditDialog::showState);
    connect(m_label, &QLineEdit::textChanged, this, &ButtonEditDialog::showState);
    connect(m_iconButton, &QToolButton::clicked, this, &ButtonEditDialog::chooseIcon);
    connect(clearIcon, &QToolButton::clicked, m_icon, &QLineEdit::clear);
    connect(clearKey, &QToolButton::clicked, m_shortcut, &QKeySequenceEdit::clear);
    connect(folder, &QToolButton::clicked, this, &ButtonEditDialog::chooseFolder);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (m_kind == Kind::BarEntry ? save() : acceptable()) accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(advanced, &QPushButton::clicked, this, [this] {
        QPointer<Window> l(m_window);
        const QString bar = m_bar, p = m_path;
        reject();
        QTimer::singleShot(0, l, [l, bar, p] { if (l) ToolbarEditor::open(l, bar, p); });
    });
    if (m_kind == Kind::BarEntry) {   // the saved toolbars and keys: who else has the key
        const QString bar = m_bar, path = m_path;
        setKeyCheck([bar, path](const QString& key) {
            return ToolbarEditor::keyUsers(ToolbarBuilder::loadConfig(), key, bar, path).join(QStringLiteral(", "));
        });
    }
    setMinimumWidth(480);
    showState();
}

QJsonObject ButtonEditDialog::result() const
{
    QJsonObject o = m_item;
    auto setOrRemove = [&o](const char* key, const QString& v) { if (v.isEmpty()) o.remove(key); else o[key] = v; };
    setOrRemove("label", m_label->text().trimmed());
    setOrRemove("tip", m_tip->text().trimmed());
    setOrRemove("icon", m_icon->text().trimmed());
    setOrRemove("shortcut", m_shortcut->keySequence().toString(QKeySequence::PortableText).section(',', 0, 0));
    if (m_showLabel) {
        if (m_showLabel->checkState() == Qt::PartiallyChecked) o.remove("showLabel");
        else o["showLabel"] = m_showLabel->isChecked();
    }
    QString cmd = m_command->toPlainText();
    while (!cmd.isEmpty() && cmd.back().isSpace()) cmd.chop(1);
    if (!cmd.trimmed().isEmpty()) ToolbarEditor::storeCommand(o, cmd);   // empty: the old command stays
    return o;
}

bool ButtonEditDialog::save()
{
    if (!m_valid) return false;
    return BarMenu::replaceItem(m_bar, m_path, result());
}

bool ButtonEditDialog::acceptable()
{
    QString err;
    const QJsonObject o = result();
    if (o.value("command").toString().trimmed().isEmpty()) err = tr("Enter a command.");
    else if (m_kind == Kind::Key && o.value("shortcut").toString().isEmpty()) err = tr("Press the key for it in the Shortcut field.");
    if (err.isEmpty()) return true;
    m_status->setStyleSheet(QStringLiteral("color:#c0392b;"));
    m_status->setText(QStringLiteral("<small>%1</small>").arg(err.toHtmlEscaped()));
    m_status->show();
    return false;
}

void ButtonEditDialog::setKeyCheck(std::function<QString(const QString&)> check)
{
    m_keyCheck = std::move(check);
    showKeyUse();
}

void ButtonEditDialog::showKeyUse()
{
    const QString key = m_shortcut->keySequence().toString(QKeySequence::PortableText).section(',', 0, 0);
    const QString other = m_keyCheck && !key.isEmpty() ? m_keyCheck(key) : QString();
    m_keyNote->setText(other.isEmpty() ? QString()
                                       : QStringLiteral("<small>%1</small>").arg(tr("Also used by: %1. Only one of them works.").arg(other).toHtmlEscaped()));
    m_keyNote->setVisible(!other.isEmpty());
}

// The preview picture, and under the command: an error, or an example of what may follow it.
void ButtonEditDialog::showState()
{
    const QString text = m_command->toPlainText().trimmed();
    QString err;
    const Command* c = text.isEmpty() ? nullptr : CommandRegistry::leadCommand(text, &err);
    if (text.isEmpty()) err = m_kind == Kind::Key && m_item.value("command").toString().isEmpty() ? tr("Enter a command.")
                              : tr("A button needs a command: the previous one is kept");
    QIcon icon = Icons::get(m_icon->text().trimmed());
    if (icon.isNull() && c) icon = Icons::get(c->iconName);
    m_iconButton->setIcon(icon);
    m_icon->setPlaceholderText(c && !c->iconName.isEmpty() ? tr("default: %1").arg(c->iconName) : tr("picture file or theme icon name"));
    m_label->setPlaceholderText(c ? c->text : QString());
    QString example;
    if (err.isEmpty() && !text.contains(u'\n')) {
        QString id;
        QVariantMap args;
        if (CommandRegistry::parseLine(text, &id, &args)) example = CommandRegistry::argumentExample(id);
    }
    if (!err.isEmpty()) {
        m_status->setStyleSheet(QStringLiteral("color:#c0392b;"));
        m_status->setText(QStringLiteral("<small>%1</small>").arg(err.toHtmlEscaped()));
    } else {
        m_status->setStyleSheet(QString());
        m_status->setText(example.isEmpty() ? QString()
                                            : QStringLiteral("<small>%1</small>").arg(tr("For example: %1").arg(example).toHtmlEscaped()));
    }
    m_status->setVisible(!m_status->text().isEmpty());
}

// A folder, written as the command's value: "nav.goto D:\Projects" (a command that takes no folder,
// or none at all, becomes Go To).
void ButtonEditDialog::chooseFolder()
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
    m_command->setPlainText(CommandRegistry::formatLine(id, args));
}

void ButtonEditDialog::chooseIcon()
{
    QString start = Icons::resolveFile(m_icon->text().trimmed());
    if (start.isEmpty()) { QDir().mkpath(Icons::userFolder()); start = Icons::userFolder(); }
    const QString f = QFileDialog::getOpenFileName(this, tr("Icon File"), start,
                                                   tr("Pictures (%1)").arg(Icons::fileFilters().join(' '))
                                                       + QStringLiteral(";;") + tr("All files (*)"));
    if (!f.isEmpty()) m_icon->setText(QDir::toNativeSeparators(Icons::storedName(f)));
}
