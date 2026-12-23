// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDialog>
#include <QJsonObject>
#include <functional>

class Window;
class CommandForm;
class QCheckBox;

/// The Command Editor: one toolbar button or menu entry (Alt+click on it), or a key without a button (the
/// Shortcuts tab of Customize Toolbars): the command with its value written after it ("nav.goto D:\Projects";
/// the folder button fills in a folder), label, tooltip, picture and shortcut, in the fields every entry
/// editor shares (CommandForm). Opened on a bar's entry, "Advanced..." opens Customize Toolbars on it and OK
/// saves at once; opened on an entry given to it, OK only accepts and result() is the edited entry.
// Each function is described at its definition in ButtonEditDialog.cpp.
class ButtonEditDialog : public QDialog
{
    Q_OBJECT
public:
    ButtonEditDialog(Window* l, const QString& barId, const QString& path, QWidget* parent = nullptr);
    enum class Kind { BarEntry, Button, Key };   ///< Button: a bar's entry kept elsewhere; Key: no button at all
    ButtonEditDialog(Window* l, const QJsonObject& item, Kind kind, QWidget* parent = nullptr);
    Kind kind() const { return m_kind; }
    void setKeyCheck(std::function<QString(const QString& portableKey)> check);

    bool isValid() const { return m_valid; }   // false: the entry is gone or not a button
    QJsonObject result() const;
    bool save();
    QString barId() const { return m_bar; }
    QString path() const { return m_path; }
    void removeOnCancel(const QString& path);
    void closeForEditor();

public slots:
    void reject() override;

private:
    void build(bool topLevelButton);
    bool acceptable();

    Window* m_window;
    Kind m_kind = Kind::BarEntry;
    QString m_bar, m_path;
    QJsonObject m_item;
    bool m_valid = false;
    CommandForm* m_form = nullptr;
    QCheckBox* m_showLabel = nullptr;   ///< top-level toolbar buttons only
    QString m_removeOnCancel;   ///< a new entry's path in m_bar: Cancel removes it again (empty: none)
    bool m_keep = false;   ///< closing for Customize Toolbars: the new entry stays
};
