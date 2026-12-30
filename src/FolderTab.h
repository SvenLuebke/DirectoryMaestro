// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QIcon>
#include <QImage>
#include <QWidget>
#include <QVariantMap>

class FilePane;

// The content of one window tab: one file pane. A window in dual layout has two sides, each with
// its own row of these tabs; both sides use exactly this class (and FilePane) - the window only
// knows which side is active (SOURCE) and which is the other one (DEST).
class FolderTab : public QWidget
{
    Q_OBJECT
public:
    explicit FolderTab(const QString& path, bool showHidden, QWidget* parent = nullptr);

    FilePane* source() const { return m_pane; }
    FilePane* pane() const { return m_pane; }
    void setActive(bool on);                // the path field shows it (Preferences > Tabs colours)
    void setShowHidden(bool on);
    QString title() const;                  // the own name, else the source folder's name
    QString folderName() const;
    // Tab context menu: an own name (kept in layouts) and a lock: a locked tab cannot be closed and
    // keeps its folders; going somewhere else from it opens a new tab (openInNewTab).
    QString label() const { return m_label; }
    void setLabel(const QString& label);
    bool isLocked() const { return m_locked; }
    void setLocked(bool on);
    // The folder's own icon (desktop.ini on Windows, .directory elsewhere) per Preferences > Tabs
    QIcon icon() const { return m_icon; }
    void updateIcon();
    // tests: what an icon lookup found for a folder ("custom" or not) without the GUI
    struct FolderIcon { QImage image; QString themeName; bool custom = false; };
    static FolderIcon lookUpIcon(const QString& folder);

signals:
    void titleChanged(const QString& title);
    void iconChanged();
    void openInNewTab(const QString& path);    // a locked tab was asked to go elsewhere
    void activated();                       // its pane was clicked / focused: this side becomes SOURCE
    void jobsEnqueued();                    // a drop in the pane queued a job
    void sourceChanged();                   // the pane navigated, or its stats changed
    void currentItemChanged();              // the focused item of the pane moved (preview)
    void readAgain();                       // the pane's folder was read again (preview)
    void commandRequested(const QString& command, const QVariantMap& args);   // from a double-click

private:
    FilePane* m_pane;
    QString m_label;
    bool m_locked = false;
    QIcon m_icon;
    int m_iconGen = 0;
};
