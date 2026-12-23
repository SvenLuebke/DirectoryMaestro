// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ButtonEditDialog.h"
#include "BarMenu.h"
#include "CommandForm.h"
#include "Window.h"
#include "ToolbarEditor.h"
#include "ToolbarBuilder.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

/// The Command Editor on a bar's entry (Alt+click on it): bar barId, index path ("2/0" = the first entry of the
/// 3rd item's menu). OK saves at once; not valid when there is no such command entry.
/// Example: new ButtonEditDialog(window, "main", "3")
ButtonEditDialog::ButtonEditDialog(Window* l, const QString& barId, const QString& path, QWidget* parent)
    : QDialog(parent ? parent : l), m_window(l), m_bar(barId), m_path(path)
{
    m_item = BarMenu::item(barId, path);
    m_valid = !m_item.isEmpty() && m_item.value("type").toString().isEmpty();
    build(!path.contains(u'/'));
}

/// The Command Editor on an entry given to it: a bar's entry kept elsewhere (Kind::Button) or a key without a
/// button (Kind::Key). OK only accepts; result() is the edited entry. Used by the Shortcuts tab.
ButtonEditDialog::ButtonEditDialog(Window* l, const QJsonObject& item, Kind kind, QWidget* parent)
    : QDialog(parent ? parent : l), m_window(l), m_kind(kind), m_item(item)
{
    m_valid = m_item.value("type").toString().isEmpty();
    build(false);
}

/// Builds the dialog for both constructors: the CommandForm filled from the entry, "Show label" for a
/// top-level button, no picture or tooltip for a key, OK / Cancel / Advanced... (bar entries only).
void ButtonEditDialog::build(bool topLevelButton)
{
    setObjectName("buttonEditDialog");
    setWindowTitle(m_kind == Kind::Key ? tr("Command Editor: Key without a Button") : tr("Command Editor"));

    auto* root = new QVBoxLayout(this);
    m_form = new CommandForm(QStringLiteral("button"));
    root->addWidget(m_form);
    m_form->load(m_item);
    m_form->setLockAvailable(m_kind != Kind::Key);
    m_form->setEmptyCommandMessage(m_kind == Kind::Key && m_item.value("command").toString().isEmpty()
                                       ? tr("Enter a command.") : tr("A button needs a command: the previous one is kept"));
    if (topLevelButton) {   // a button on the bar itself (menu entries always show their text)
        m_showLabel = new QCheckBox(tr("Show label"));
        m_showLabel->setObjectName("buttonShowLabel");
        m_showLabel->setTristate(true);   // partly checked: as the toolbar's button style says
        m_showLabel->setCheckState(!m_item.contains("showLabel") ? Qt::PartiallyChecked
                                   : m_item.value("showLabel").toBool() ? Qt::Checked : Qt::Unchecked);
        m_showLabel->setToolTip(tr("Partly checked: as the toolbar's button style says"));
        m_form->addLabelExtra(m_showLabel);
    }
    if (m_kind == Kind::Key) {   // no button: no picture, no tooltip
        m_form->setLabelTitle(tr("Name"));
        m_form->setLabelToolTip(tr("Shown in the list of shortcuts (empty: the command's name)"));
        m_form->setRowVisible(CommandForm::IconRow, false);
        m_form->setRowVisible(CommandForm::TipRow, false);
    }

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton* advanced = buttons->addButton(tr("Advanced..."), QDialogButtonBox::ResetRole);
    advanced->setVisible(m_kind == Kind::BarEntry);   // the others are edited from Customize Toolbars already
    advanced->setObjectName("buttonAdvanced");
    advanced->setToolTip(tr("Customize Toolbars, on this button"));
    root->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (m_kind == Kind::BarEntry ? save() : acceptable()) accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(advanced, &QPushButton::clicked, this, [this] {
        QPointer<Window> l(m_window);
        const QString bar = m_bar, p = m_path;
        closeForEditor();
        QTimer::singleShot(0, l, [l, bar, p] { if (l) ToolbarEditor::open(l, bar, p); });
    });
    if (m_kind == Kind::BarEntry) {   // the saved toolbars and keys: who else has the key
        const QString bar = m_bar, path = m_path;
        setKeyCheck([bar, path](const QString& key) {
            return ToolbarEditor::keyUsers(ToolbarBuilder::loadConfig(), key, bar, path).join(QStringLiteral(", "));
        });
    }
    setMinimumWidth(520);
}


/// The entry as OK would save it (command, label, tooltip, icon, shortcut, lock, per-button label; empty
/// values removed).
/// Marks the entry as just made by the bar's Add menu: Cancel (or Esc, or closing the dialog) removes the
/// entry at path from the bar again; path is the entry itself or the new menu / 3-click button it is in.
/// Example: dialog->removeOnCancel("4")
void ButtonEditDialog::removeOnCancel(const QString& path)
{
    m_removeOnCancel = path;
}

/// Closes without saving, for Customize Toolbars to take over (Advanced..., or Customize Toolbars opened):
/// a new entry stays, to be edited there.
void ButtonEditDialog::closeForEditor()
{
    m_keep = true;
    reject();
}

/// Closes without saving; a new entry from the Add menu (removeOnCancel) is removed from its bar again,
/// unless Customize Toolbars takes over (closeForEditor).
void ButtonEditDialog::reject()
{
    if (!m_keep && !m_removeOnCancel.isEmpty() && m_kind == Kind::BarEntry) {
        BarMenu::removeItem(m_bar, m_removeOnCancel);
        m_removeOnCancel.clear();
    }
    QDialog::reject();
}

QJsonObject ButtonEditDialog::result() const
{
    QJsonObject o = m_item;
    m_form->store(o);
    if (m_showLabel) {
        if (m_showLabel->checkState() == Qt::PartiallyChecked) o.remove("showLabel");
        else o["showLabel"] = m_showLabel->isChecked();
    }
    return o;
}

/// writes it; every window rebuilds its bars
bool ButtonEditDialog::save()
{
    if (!m_valid) return false;
    return BarMenu::replaceItem(m_bar, m_path, result());
}

/// Button/Key: a command (and for Key a key) is there; else says so
bool ButtonEditDialog::acceptable()
{
    QString err;
    const QJsonObject o = result();
    if (o.value("command").toString().trimmed().isEmpty()) err = tr("Enter a command.");
    else if (m_kind == Kind::Key && o.value("shortcut").toString().isEmpty()) err = tr("Press the key for it in the Shortcut field.");
    if (err.isEmpty()) return true;
    m_form->showError(err);
    return false;
}

/// Who else uses a key ("" = nobody): shown under the shortcut
void ButtonEditDialog::setKeyCheck(std::function<QString(const QString&)> check)
{
    m_form->setKeyCheck(std::move(check));
}
