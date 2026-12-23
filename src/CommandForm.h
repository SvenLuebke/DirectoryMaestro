// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJsonObject>
#include <QWidget>
#include <functional>

class QFormLayout;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QToolButton;

/// The fields of one command entry, laid out the same wherever an entry is edited: the Command Editor
/// (Alt+click on a button), Customize Toolbars > Toolbars and > Context Menus (both "Action
/// properties"). In this order:
///   Command   several lines, proposals while typing, {…} codes, a folder button; under it why it cannot run
///             or an example of what may follow it
///   Label     (the command's name when empty), optionally with a widget beside it ("Show label")
///   Tooltip
///   Icon      preview, picture file or theme name, Browse..., Default; under it where it comes from
///   Shortcut  with Clear; under it who else has the key (setKeyCheck)
/// Each user adds its own rows after these (addRow) and hides those that do not apply (setRowVisible).
/// The object names start with the prefix given: `<prefix>Command`, `<prefix>Label`, `<prefix>Tip`,
/// `<prefix>Icon`, `<prefix>IconPreview`, `<prefix>IconBrowse`, `<prefix>IconClear`, `<prefix>IconStatus`,
/// `<prefix>Shortcut`, `<prefix>ShortcutClear`, `<prefix>ShortcutNote`, `<prefix>CommandStatus`,
/// `<prefix>ChooseFolder`, `<prefix>Lock`.
// Each function is described at its definition in CommandForm.cpp.
class CommandForm : public QWidget
{
    Q_OBJECT
public:
    enum Row { CommandRow, LabelRow, TipRow, IconRow, ShortcutRow };
    explicit CommandForm(const QString& namePrefix, QWidget* parent = nullptr);

    void setRowVisible(Row row, bool on);
    void setCommandEditable(bool on, const QString& shownText = QString());
    bool commandEditable() const;
    void setCommandToolTip(const QString& text);
    void setShortcutToolTip(const QString& text);
    void setLabelToolTip(const QString& text);
    void setLabelTitle(const QString& text);
    void focusLabel();
    void setEmptyCommandMessage(const QString& text);
    void setKeyCheck(std::function<QString(const QString& portableKey)> check);
    void showError(const QString& text);

    // An action's fields in and out of its JSON: command, label, tip, icon, shortcut, locked
    void load(const QJsonObject& item);
    void store(QJsonObject& item) const;
    bool rowVisible(Row row) const;

    // The values; setting them does not count as an edit (no edited())
    QString command() const;
    void setCommand(const QString& text);
    QString label() const;
    void setLabel(const QString& text);
    QString tip() const;
    void setTip(const QString& text);
    QString icon() const;
    void setIcon(const QString& name);
    QString shortcut() const;
    void setShortcut(const QString& portable);

    // The lock at the end of the Label row ("locked")
    bool locked() const;
    void setLocked(bool on);
    void setLockAvailable(bool on);

    void addLabelExtra(QWidget* w);
    void addRow(const QString& label, QWidget* w);
    QFormLayout* formLayout() const { return m_form; }
    QPlainTextEdit* commandEdit() const { return m_command; }
    QLabel* commandStatus() const { return m_status; }

    static QToolButton* codesButton(QPlainTextEdit* edit, QWidget* parent = nullptr);

signals:
    void edited();   ///< the person changed something (the command as typed, the others when done)

private:
    void showCommandState();
    void showIconState();
    void showKeyUse();
    void chooseFolder();
    void chooseIcon();
    void changed();
    void showLockState();
    void applyCommandAccess();

    QFormLayout* m_form;
    QPlainTextEdit* m_command;
    QToolButton* m_folder;
    QToolButton* m_codes;
    bool m_editable = true;
    QLabel* m_status;
    QLineEdit* m_label;
    QWidget* m_labelRow;
    QToolButton* m_lock;
    bool m_lockAvailable = true;
    QLineEdit* m_tip;
    QWidget* m_iconRow;
    QToolButton* m_iconPreview;
    QLineEdit* m_icon;
    QLabel* m_iconStatus;
    QWidget* m_shortcutRow;
    QKeySequenceEdit* m_shortcut;
    QLabel* m_keyNote;
    QString m_emptyMessage;
    QString m_error;
    std::function<QString(const QString&)> m_keyCheck;
    bool m_loading = false;
};
