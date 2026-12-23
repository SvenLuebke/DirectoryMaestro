// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

struct VolumeInfo {
    enum Kind { Local, Removable, Network };
    QString rootPath;
    QString label;
    Kind kind = Local;
    QString source;   // network drives: the share ("\\server\share", "//nas/media", "host:/export")
    bool operator==(const VolumeInfo& o) const
    { return rootPath == o.rootPath && label == o.label && kind == o.kind && source == o.source; }
};

// Network or removable, from the file system type and the mount point (Linux and other unix systems;
// Windows asks GetDriveType). Public for the tests.
VolumeInfo::Kind classifyVolume(const QString& fsType, const QString& rootPath, const QString& device);

class QSocketNotifier;

// Keeps the list of mounted volumes up to date WITHOUT touching the GUI thread:
// the kernel signals changes of /proc/self/mountinfo (no polling), and the actual
// scan (statfs per mount, which can block on stale network mounts) runs in a worker.
class MountWatcher : public QObject
{
    Q_OBJECT
public:
    static MountWatcher& instance();
    QList<VolumeInfo> volumes() const { return m_volumes; }
    void refresh(bool force = false);   // async; without `force` it is throttled
    // Tests: a fixed list instead of the scanned one (empty list + false = back to scanning)
    void setVolumesForTest(const QList<VolumeInfo>& v, bool fixed = true);

signals:
    void volumesChanged();

private:
    MountWatcher();
    void scanFinished(const QList<VolumeInfo>& v);

    QList<VolumeInfo> m_volumes;
    QSocketNotifier* m_notifier = nullptr;
    QTimer m_debounce;
    QElapsedTimer m_age;
    int m_fd = -1;
    bool m_running = false, m_again = false, m_fixed = false;
};
