// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
// Tools > Log: two tabs. "File Actions" is the log of FileLog.h as a table (newest first), with a filter;
// "Output" shows the text messages of Messages.h (what did not work, warnings).
#include "Messages.h"
#include "FileLog.h"

#include <QAbstractTableModel>
#include <QPointer>
#include <QWidget>

class QComboBox;
class QPlainTextEdit;
class QTabWidget;
class QLineEdit;
class QSortFilterProxyModel;
class QTableView;

namespace FileLog {

// Time, Action, Source, Destination, Result: newest first
class Model : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column { Time, Action, Source, Dest, Result, ColumnCount };
    explicit Model(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& idx, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation o, int role = Qt::DisplayRole) const override;
    Entry entry(int row) const { return m_rows.value(row); }
    void reload();
private:
    QList<Entry> m_rows;   // newest first
};

}   // namespace FileLog

class FileLogWindow : public QWidget
{
    Q_OBJECT
public:
    enum Tab { FileActions, Output };
    // one window for the whole application; tab -1: a new window starts on File Actions, an open one
    // stays on the tab it shows
    static FileLogWindow* showWindow(int tab = -1);
    static void followReports();   // once at start: Messages::report() opens the Output tab
    explicit FileLogWindow(QWidget* parent = nullptr);
    ~FileLogWindow() override;
    QTableView* table() const { return m_table; }
    QString selectionText() const;        // the selected rows, tab separated (what Copy puts on the clipboard)
    QTabWidget* tabs() const { return m_tabs; }
    QPlainTextEdit* output() const { return m_output; }

private:
    void applyFilter();
    FileLog::Model* m_model;
    QSortFilterProxyModel* m_proxy;
    QTableView* m_table;
    QLineEdit* m_filter;
    QComboBox* m_which;
    QTabWidget* m_tabs;
    QPlainTextEdit* m_output;
    void appendOutput(const Messages::Line& line);
};
