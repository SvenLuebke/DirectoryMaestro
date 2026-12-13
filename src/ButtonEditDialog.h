#pragma once
#include <QDialog>
#include <QJsonObject>
#include <functional>

class Window;
class QCheckBox;
class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QToolButton;

// The Command Editor: one toolbar button or menu entry (Alt+click on it), or a key without a button (the
// Shortcuts tab of Customize Toolbars): picture, label, tooltip, shortcut and the command with its value
// written after it ("nav.goto D:\Projects"; the folder button fills in a folder). Opened on a bar's entry,
// "Advanced..." opens Customize Toolbars on it and OK saves at once; opened on an entry given to it, OK only
// accepts and result() is the edited entry.
class ButtonEditDialog : public QDialog
{
    Q_OBJECT
public:
    ButtonEditDialog(Window* l, const QString& barId, const QString& path, QWidget* parent = nullptr);
    enum class Kind { BarEntry, Button, Key };   // Button: a bar's entry kept elsewhere; Key: no button at all
    ButtonEditDialog(Window* l, const QJsonObject& item, Kind kind, QWidget* parent = nullptr);
    Kind kind() const { return m_kind; }
    // Who else uses a key ("" = nobody): shown under the shortcut
    void setKeyCheck(std::function<QString(const QString& portableKey)> check);

    bool isValid() const { return m_valid; }   // false: the entry is gone or not a button
    QJsonObject result() const;                 // the entry as OK would save it
    bool save();                                // writes it; every window rebuilds its bars
    QString barId() const { return m_bar; }
    QString path() const { return m_path; }

private:
    void showState();
    void build(bool topLevelButton);
    bool acceptable();   // Button/Key: a command (and for Key a key) is there; else says so
    void showKeyUse();
    void chooseFolder();
    void chooseIcon();

    Window* m_window;
    Kind m_kind = Kind::BarEntry;
    std::function<QString(const QString&)> m_keyCheck;
    QLabel* m_keyNote = nullptr;
    QString m_bar, m_path;
    QJsonObject m_item;
    bool m_valid = false;
    QToolButton* m_iconButton;
    QLineEdit* m_icon;
    QLineEdit* m_label;
    QLineEdit* m_tip;
    QKeySequenceEdit* m_shortcut;
    QPlainTextEdit* m_command;
    QLabel* m_status;
    QCheckBox* m_showLabel = nullptr;   // top-level toolbar buttons only
};
