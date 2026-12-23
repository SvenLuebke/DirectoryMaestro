// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QDateTime>
#include <QDialog>
#include <QFileInfo>
#include <QList>
#include <QString>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTreeWidget;
class Window;

// Batch rename, core part (no widgets; used by the dialog and by scripts).
namespace BatchRename {

enum class Case { Keep, Lower, Upper, Title };

struct Options {
    // 1. new name from a pattern: [N] name without extension, [E] extension, [F] full name,
    //    [C] counter, [D] modified date (yyyyMMdd), [T] modified time (hhmmss), [P] parent folder.
    //    ".[E]" disappears for files without extension.
    QString pattern = QStringLiteral("[F]");
    int counterStart = 1, counterStep = 1, counterDigits = 1;
    // 2. find and replace on the result (plain text or regular expression with \1 / $1 groups)
    QString find, replace;
    bool regex = false, caseSensitive = false;
    // 3. upper/lower/title case
    Case caseMode = Case::Keep;
    bool keepExtension = true;   // find/replace and case leave the extension alone
};

struct Item {
    QString path;       // full path of the original
    QString newName;    // computed
    enum Status { Unchanged, Ok, Invalid, Duplicate, Exists } status = Unchanged;
    QString message;
};

// New names for the files, in the order given (the counter follows that order).
QList<Item> plan(const QStringList& paths, const Options& o);
QString expand(const QString& fileName, const QFileInfo& fi, int index, const Options& o);
bool hasErrors(const QList<Item>& items);
// Renames everything that changes; names may swap (a <-> b). Returns false and puts back what
// was renamed if anything fails; *error says what.
bool apply(const QList<Item>& items, QString* error);

}

class BatchRenameDialog : public QDialog
{
    Q_OBJECT
public:
    BatchRenameDialog(const QStringList& paths, QWidget* parent = nullptr);
    BatchRename::Options options() const;
    QList<BatchRename::Item> items() const { return m_items; }
    bool renameNow();   // what the Rename button does

private:
    void update();

    QStringList m_paths;
    QList<BatchRename::Item> m_items;
    QLineEdit *m_pattern, *m_find, *m_replace;
    QSpinBox *m_start, *m_step, *m_digits;
    QCheckBox *m_regex, *m_case, *m_keepExt;
    QComboBox* m_caseMode;
    QTreeWidget* m_preview;
    QLabel* m_status;
    QPushButton* m_ok;
};
