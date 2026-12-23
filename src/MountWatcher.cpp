// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "MountWatcher.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QSocketNotifier>
#include <QStorageInfo>
#include "Async.h"

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <winnetwk.h>
#  include <dbt.h>
#  include <QAbstractNativeEventFilter>
#  include <QCoreApplication>
#  include <functional>

// WM_DEVICECHANGE goes to every top-level window: a USB stick or a card was put in or taken out, a
// network drive was connected (when the tool that did it says so)
class DeviceChangeFilter : public QAbstractNativeEventFilter
{
public:
    explicit DeviceChangeFilter(std::function<void()> changed) : m_changed(std::move(changed)) {}
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr*) override
    {
        if (type != "windows_generic_MSG") return false;
        const MSG* msg = static_cast<const MSG*>(message);
        if (msg->message == WM_DEVICECHANGE && (msg->wParam == DBT_DEVICEARRIVAL || msg->wParam == DBT_DEVICEREMOVECOMPLETE))
            m_changed();
        return false;
    }
private:
    std::function<void()> m_changed;
};
#endif
#ifdef Q_OS_LINUX
#  include <fcntl.h>
#  include <unistd.h>
#endif

[[maybe_unused]] static bool interestingVolume(const QStorageInfo& v)
{
#ifdef Q_OS_WIN
    return v.isValid() && v.isReady();   // every drive, including C:
#else
    static const QSet<QByteArray> skipFs{
        "tmpfs", "devtmpfs", "proc", "sysfs", "cgroup", "cgroup2", "squashfs", "overlay", "devpts",
        "securityfs", "pstore", "bpf", "tracefs", "debugfs", "configfs", "fusectl", "mqueue",
        "hugetlbfs", "autofs", "binfmt_misc", "efivarfs", "ramfs", "fuse.gvfsd-fuse", "fuse.portal"};
    if (!v.isValid() || !v.isReady() || v.isRoot()) return false;
    if (skipFs.contains(v.fileSystemType())) return false;
    const QString r = v.rootPath();
    for (const char* prefix : {"/boot", "/snap", "/sys", "/proc", "/dev", "/run/user", "/var/lib/docker"})
        if (r.startsWith(QLatin1String(prefix))) return false;
    return true;
#endif
}

VolumeInfo::Kind classifyVolume(const QString& fsType, const QString& rootPath, const QString& device)
{
    static const QSet<QString> netFs{
        "nfs", "nfs4", "cifs", "smb3", "smbfs", "ncpfs", "afs", "9p", "ceph", "glusterfs", "davfs", "lustre",
        "fuse.sshfs", "fuse.rclone", "fuse.s3fs", "fuse.davfs2", "fuse.gcsfuse", "fuse.smbnetfs", "fuse.curlftpfs"};
    if (netFs.contains(fsType.toLower())) return VolumeInfo::Network;
    if (device.startsWith(QLatin1String("//")) || device.startsWith(QLatin1String("\\\\"))) return VolumeInfo::Network;
    // desktop automounts of USB sticks, SD cards and discs
    if (rootPath.startsWith(QLatin1String("/media/")) || rootPath.startsWith(QLatin1String("/run/media/"))
        || rootPath.startsWith(QLatin1String("/Volumes/")))
        return VolumeInfo::Removable;
#ifdef Q_OS_LINUX
    // a block device the kernel calls removable (/sys/block/sdb/removable = 1)
    if (device.startsWith(QLatin1String("/dev/"))) {
        QString dev = QFileInfo(device).canonicalFilePath().mid(5);   // "sdb1"
        QString disk = dev;
        while (!disk.isEmpty() && disk.back().isDigit()) disk.chop(1);   // sdb1 -> sdb (not for nvme0n1p1)
        for (const QString& d : {dev, disk}) {
            QFile f(QStringLiteral("/sys/block/%1/removable").arg(d));
            if (!d.isEmpty() && f.open(QIODevice::ReadOnly)) return f.read(1) == "1" ? VolumeInfo::Removable : VolumeInfo::Local;
        }
    }
#endif
    return VolumeInfo::Local;
}

// Runs on a worker thread: QStorageInfo does statfs() on every mount.
#ifdef Q_OS_WIN
// Windows: the drive letters and their types need no disk access (GetLogicalDrives, GetDriveType).
// Only removable drives (a medium in them?) and network drives (reachable?) are asked, and only
// when `quick` is false: those can take seconds (a sleeping NAS, a disc spinning up).
static QList<VolumeInfo> scanVolumes(bool quick)
{
    QList<VolumeInfo> out;
    DWORD oldMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &oldMode);   // no "insert a disk" box
    const DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        const QString label = QString(QChar(u'A' + i)) + u':';
        const std::wstring root = (label + u'\\').toStdWString();
        const UINT type = GetDriveTypeW(root.c_str());
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN) continue;
        VolumeInfo info;
        info.rootPath = label + u'/';
        info.label = label;
        if (type == DRIVE_REMOTE) info.kind = VolumeInfo::Network;
        else if (type == DRIVE_REMOVABLE || type == DRIVE_CDROM) info.kind = VolumeInfo::Removable;
        if (info.kind != VolumeInfo::Local) {
            if (quick) continue;   // the full scan brings them
            if (!GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, nullptr, nullptr, 0)) continue;   // no medium / not reachable
        }
        if (info.kind == VolumeInfo::Network) {
            wchar_t remote[1024];   // the share behind the letter: "\\server\share"
            DWORD len = 1024;
            const std::wstring letter = label.toStdWString();
            if (WNetGetConnectionW(letter.c_str(), remote, &len) == NO_ERROR) info.source = QString::fromWCharArray(remote);
        }
        out.append(info);
    }
    SetThreadErrorMode(oldMode, nullptr);
    return out;
}
#else
static QList<VolumeInfo> scanVolumes(bool /*quick*/)
{
    QList<VolumeInfo> out;
    for (const QStorageInfo& v : QStorageInfo::mountedVolumes()) {
        if (!interestingVolume(v)) continue;
        VolumeInfo info;
        info.rootPath = v.rootPath();
        QString label = v.name().isEmpty() ? QFileInfo(v.rootPath()).fileName() : v.name();
        if (label.isEmpty()) label = v.rootPath();
        const QString device = QString::fromLocal8Bit(v.device());
        info.kind = classifyVolume(QString::fromLatin1(v.fileSystemType()), v.rootPath(), device);
        if (info.kind == VolumeInfo::Network) info.source = device;
        info.label = label;
        out.append(info);
    }
    return out;
}
#endif

MountWatcher& MountWatcher::instance()
{
    static MountWatcher* w = new MountWatcher;   // intentionally never destroyed (workers may outlive statics)
    return *w;
}

MountWatcher::MountWatcher()
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(300);
    connect(&m_debounce, &QTimer::timeout, this, [this] { refresh(true); });


#ifdef Q_OS_LINUX
    // The kernel reports a mount table change as POLLPRI|POLLERR on this file.
    m_fd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (m_fd >= 0) {
        m_notifier = new QSocketNotifier(m_fd, QSocketNotifier::Exception, this);
        connect(m_notifier, &QSocketNotifier::activated, this, [this] {
            // Re-read the file so the condition is cleared (never leave it armed: that would spin the CPU).
            m_notifier->setEnabled(false);
            char buf[4096];
            ::lseek(m_fd, 0, SEEK_SET);
            while (::read(m_fd, buf, sizeof buf) > 0) {}
            m_notifier->setEnabled(true);
            m_debounce.start();   // mounts often change in bursts
        });
    }
#else
#ifdef Q_OS_WIN
    // drives that come and go are reported at once; the poll below catches the rest (e.g. "net use")
    if (QCoreApplication::instance())
        QCoreApplication::instance()->installNativeEventFilter(new DeviceChangeFilter([this] { m_debounce.start(); }));
#endif
    // Poll as well. The scan runs in a worker, so this never blocks the GUI; on Windows it only asks the
    // removable and network drives for their state.
    auto* poll = new QTimer(this);
    poll->setInterval(5000);
    connect(poll, &QTimer::timeout, this, [this] { refresh(true); });
    poll->start();
#endif
    refresh(true);
}

void MountWatcher::scanFinished(const QList<VolumeInfo>& v)
{
    m_running = false;
    if (m_fixed) return;
    if (v != m_volumes) {
        m_volumes = v;
        emit volumesChanged();
    }
    if (m_again) { m_again = false; refresh(true); }
}

void MountWatcher::setVolumesForTest(const QList<VolumeInfo>& v, bool fixed)
{
    m_fixed = fixed;
    if (!fixed) { refresh(true); return; }
    m_volumes = v;
    emit volumesChanged();
}

void MountWatcher::refresh(bool force)
{
    if (m_fixed) return;
    if (m_running) { m_again = true; return; }
    if (!force && m_age.isValid() && m_age.elapsed() < 1500) return;
    m_running = true;
    m_age.start();
#ifdef Q_OS_WIN
    // the first time: the local disks at once (no disk access), the removable and network drives with
    // the full scan, which may wait for a slow one
    if (m_volumes.isEmpty())
        Async::run(this, [] { return scanVolumes(true); }, [this](QList<VolumeInfo> v) {
            if (m_running && !m_fixed && m_volumes.isEmpty() && !v.isEmpty()) {
                m_volumes = v;
                emit volumesChanged();
            }
        });
#endif
    Async::run(this, [] { return scanVolumes(false); }, [this](QList<VolumeInfo> v) { scanFinished(v); });
}
