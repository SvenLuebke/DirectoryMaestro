// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "FolderCompare.h"
#include <QPointer>
#include <QWidget>
#include <atomic>
#include <memory>

class Window;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QToolButton;

// Tools > Compare Folders: what differs between two folders, and copying it across so that both hold the
// newest files. A bar in the window's dock with Find (Window::showCompare). The file lists show the result:
// their Compare column, and only the kinds of items the panel's Show buttons choose (FolderCompare::publish).
// The comparing itself is FolderCompare. Each function is described at its definition in ComparePanel.cpp.
class ComparePanel : public QWidget
{
    Q_OBJECT
public:
    explicit ComparePanel(Window* window, QWidget* parent = nullptr);
    ~ComparePanel() override;

    void setFolders(const QString& left, const QString& right);
    QString left() const { return m_left; }
    QString right() const { return m_right; }
    void clear();
    void compare();
    bool isComparing() const { return m_comparing; }
    QList<FolderCompare::Row> rows() const { return m_rows; }
    void setDirection(FolderCompare::Direction direction);
    void setDeep(bool deep);
    void setShown(int show);
    int shown() const;
    int choose(const QStringList& paths, const QString& clicked);
    int synchronize(bool ask = true);
    QString summary() const;

signals:
    void compared();   // a comparison finished (also one that failed)

private:
    void updateSummary();
    FolderCompare::Direction direction() const;

    QPointer<Window> m_window;
    QString m_left, m_right;
    bool m_leftWritable = true, m_rightWritable = true;
    QList<FolderCompare::Row> m_rows;
    QString m_error;
    int m_unreadable = 0;
    bool m_comparing = false;
    bool m_comparedDeep = false;   // the rows hold the subfolders too
    int m_generation = 0;
    int m_jobsLeft = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;

    QToolButton* m_show[4];        // Same, Different, Copy to the right, Copy to the left (FolderCompare::Show)
    QCheckBox* m_deep;
    QCheckBox* m_contents;         // files of the same size compared byte by byte
    QComboBox* m_direction;
    QLabel* m_summary;             // what is going on (comparing, copying, an error); empty when idle
    QLabel* m_counts[2][2];        // [files, folders][to the right, to the left]: what Synchronize copies
    QPushButton* m_again;
    QPushButton* m_sync;
};
