// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QFrame>

class ElidedLabel;
class Job;
class QAction;
class QLabel;
class QToolButton;
class QVBoxLayout;

// Each function is described at its definition in JobPanel.cpp.

// A progress bar of two parts (top and bottom half; -1: off) with words over it ("Running 17%"), in every style.
class JobBar : public QWidget
{
    Q_OBJECT
public:
    explicit JobBar(QWidget* parent = nullptr);
    void setParts(int top, int bottom, const QString& text);
    int topPart() const { return m_top; }
    int bottomPart() const { return m_bottom; }
    QString text() const { return m_text; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;

private:
    int m_top = -1, m_bottom = -1;   // in thousandths; -1: off
    QString m_text;
};

// One job in one line: action | what -> where | bar with its state | Cancel or Details.
class JobRow : public QFrame
{
    Q_OBJECT
public:
    JobRow(Job* job, QWidget* parent = nullptr);
    bool isFinished() const;
    Job* job() const { return m_job; }
    int textWidth() const;
    void setTextColumn(int width);
    static QString stateText(int state, int percent, int errors);

signals:
    void textChanged();   // the text needs another width: the panel fits the column again

private:
    void refresh();
    static int verbWidth(const QFontMetrics& fm);
    static int stateWidth(const QFontMetrics& fm);
    Job* m_job;
    QLabel* m_action;          // "Copy"
    ElidedLabel* m_text;       // Job::route, cut in the middle
    JobBar* m_bar;             // top: the file being copied; bottom: the whole job; its state over it
    QToolButton *m_cancel, *m_details;
};

// Shows every job of the (process-wide) queue; one panel per window.
// At most JobQueue::maxShown() rows: the oldest finished ones go first; if more jobs than that are still
// running or waiting, the rest is counted in a line below.
class JobPanel : public QWidget
{
    Q_OBJECT
public:
    explicit JobPanel(QWidget* parent = nullptr);
    QList<JobRow*> rows() const;          // in order, shown or not
    int shownRows() const;
    void trim();
    QSize sizeHint() const override;   // one row high: the dock opens no bigger than one job
    QAction* clearAction() const { return m_clear; }   // Clear finished, a button in the dock's title bar

private:
    void addRow(Job* job);
    void fitColumn(bool fresh);
    QVBoxLayout* m_rows;
    QLabel* m_more;
    QAction* m_clear;
    int m_column = 0;   // the width of the rows' text column (fitColumn)
};
