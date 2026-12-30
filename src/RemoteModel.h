// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include "Sftp.h"

#include <QAbstractTableModel>
#include <QIcon>
#include <atomic>
#include <memory>

// The content of one remote folder, or of a folder inside an archive (/data/backup.zip/photos):
// a flat table with the same columns as FileModel.
// Listing happens on a worker thread; load() returns at once and loaded() / failed() follow.
class RemoteModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    explicit RemoteModel(QObject* parent = nullptr);

    void load(const QString& url);          // the folder; "sftp://host" alone = the login folder; or archive[/inner]
    bool isArchive() const;                 // showing the inside of an archive
    bool isResults() const;                 // showing find results (find:<n>): local files from many folders
    void reload() { if (!m_url.isEmpty()) load(m_url); }
    QString url() const { return m_url; }   // with the resolved folder once loaded
    bool isLoading() const { return m_loading; }
    bool changed() const { return m_changed; }   // the last load or setShowHidden changed rows
    QString error() const { return m_error; }
    void setShowHidden(bool on);

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& idx, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& idx) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    Qt::DropActions supportedDragActions() const override   // nothing is ever moved out of an archive
    { return isArchive() ? Qt::CopyAction : Qt::CopyAction | Qt::MoveAction; }

    const Remote::Entry& entry(int row) const { return m_rows.at(row); }
    QString pathAt(int row) const;          // full sftp:// URL, or archive path
    QString typeText(const Remote::Entry& e) const;

private:
    QIcon localIcon(const Remote::Entry& e) const;   // find results: the system icon of the file
    mutable QHash<QString, QIcon> m_localIcons;
public:

signals:
    void loaded(const QString& url);
    void failed(const QString& url, const QString& message);

private:
    void applyRows();
    static QString keyOf(const Remote::Entry& e) { return e.path.isEmpty() ? e.name : e.path; }

    QString m_url;
    QList<Remote::Entry> m_all;     // as listed
    QList<Remote::Entry> m_rows;    // shown (hidden files filtered)
    bool m_showHidden = false;
    bool m_loading = false;
    bool m_changed = false;
    QString m_error;
    int m_generation = 0;
    QIcon m_dirIcon, m_fileIcon, m_linkDirIcon;
};
