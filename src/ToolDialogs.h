// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDialog>
#include <QImage>
#include <QStringList>
#include <QWidget>
#include <atomic>
#include <memory>

class Window;
class QCheckBox;
class QDateTimeEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;

// Show: a picture viewer for the selected pictures (or all pictures of the folder). Left / Right
// (Backspace / Space) go through them, F or double-click toggles full screen, Esc closes.
class ImageViewer : public QWidget
{
    Q_OBJECT
public:
    ImageViewer(const QStringList& files, int start, QWidget* parent = nullptr);
    QString currentFile() const { return m_files.value(m_index); }
    void showIndex(int i);
    static bool isImage(const QString& path);

protected:
    void keyPressEvent(QKeyEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    QStringList m_files;
    int m_index = 0;
    QImage m_image;
};

// Properties outside Windows (there Explorer's own dialog is shown): name, place, type, size
// (folders counted in the background), times, owner, permissions.
class PropertiesDialog : public QDialog
{
    Q_OBJECT
public:
    explicit PropertiesDialog(const QStringList& paths, QWidget* parent = nullptr);
};

// SetAttr without arguments: attributes (Windows) or permissions (elsewhere) and the modified time
// of the selected items. Boxes start partly checked when the items differ; untouched ones stay.
class SetAttrDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SetAttrDialog(const QStringList& paths, QWidget* parent = nullptr);
    QString attrChange() const;    // "+r-h" (Windows) / "u+x,g-w" style is not used: "+0400-0002" octal bits
    bool changeTime() const;
    QDateTime time() const;

private:
    QList<QCheckBox*> m_boxes;
    QList<uint> m_bits;
    QCheckBox* m_timeOn;
    QDateTimeEdit* m_time;
};

// Help: every command with its id and how to call it.
class HelpDialog : public QDialog
{
    Q_OBJECT
public:
    explicit HelpDialog(QWidget* parent = nullptr);
};

// Edit > Undo History...: the latest file actions, newest first; "Undo to Here" takes back the
// selected one and every newer one.
class UndoHistoryDialog : public QDialog
{
    Q_OBJECT
public:
    explicit UndoHistoryDialog(Window* window, QWidget* parent = nullptr);
    void refill();
    bool undoTo(int row);   // row 0 = the newest step
private:
    class QTreeWidget* m_list;
    class QLabel* m_info;
    Window* m_window;
};

// Settings > Reset Configuration...: on the left what to reset (all configuration, only the layout in use,
// everything, or an own choice), on the right the parts as check boxes (SettingsSets::resetItems; what each holds: the line
// below them, for the box under the mouse); an optional backup (zip) first, then restart or quit.
class ResetConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ResetConfigDialog(QWidget* parent = nullptr);
    int parts() const;
    void choose(int row);
    void setParts(int parts);
    int choice() const;
    bool backup() const;
    QString backupPath() const;
    bool restart() const { return m_restart; }
protected:
    bool eventFilter(QObject* watched, QEvent* e) override;
private:
    void boxesChanged();
    class QListWidget* m_choices;
    class QLabel* m_about;
    class QLabel* m_hint;   // what the box under the mouse (or with the focus) holds
    QList<QPair<int, class QCheckBox*>> m_boxes;   // (SettingsSets::ResetPart, its box)
    class QCheckBox* m_backup;
    class QLineEdit* m_path;
    class QPushButton* m_restartButton;
    class QPushButton* m_quitButton;
    bool m_restart = true;
};

namespace Attr {
// Applies "+r-h+a" (Windows letters r h s a) or octal permission changes "+0100-0002" to a path.
bool apply(const QString& path, const QString& change, QString* err);
QString describe(const QString& path);   // "rha" / "rwxr-xr-x"
}
