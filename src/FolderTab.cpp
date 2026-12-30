// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "IcoReader.h"
#include "FolderTab.h"
#include "FilePane.h"
#include "Archive.h"
#include "Async.h"
#include "DisplayConfig.h"
#include <QDir>
#include <QFile>
#include <QFileIconProvider>
#include <QPixmap>
#include <QPointer>
#include <QRegularExpression>
#ifdef Q_OS_WIN
#include "ShellIcon.h"
#include <windows.h>
#endif

#include <QFileInfo>
#include <QVBoxLayout>

FolderTab::FolderTab(const QString& path, bool showHidden, QWidget* parent)
    : QWidget(parent)
{
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    m_pane = new FilePane(path);
    m_pane->setShowHidden(showHidden);
    lay->addWidget(m_pane);
    FilePane* p = m_pane;
    connect(p, &FilePane::activated, this, &FolderTab::activated);
    connect(p, &FilePane::pathChanged, this, [this] {
        emit titleChanged(title());
        emit sourceChanged();
        updateIcon();
    });
    connect(p, &FilePane::jobEnqueued, this, &FolderTab::jobsEnqueued);
    connect(p, &FilePane::recursiveChanged, this, &FolderTab::sourceChanged);
    connect(p, &FilePane::foldersFirstChanged, this, &FolderTab::sourceChanged);
    connect(p, &FilePane::commandRequested, this, [this](const QString& cmd, const QVariantMap& args) {
        emit activated();   // commands act on the SOURCE side: make sure it is the one that was clicked
        emit commandRequested(cmd, args);
    });
    connect(p, &FilePane::currentItemChanged, this, &FolderTab::currentItemChanged);
    connect(p, &FilePane::readAgain, this, &FolderTab::readAgain);
    connect(p, &FilePane::statsChanged, this, &FolderTab::sourceChanged);
    updateIcon();
}

void FolderTab::setActive(bool on) { m_pane->setActive(on); }

void FolderTab::setShowHidden(bool on) { m_pane->setShowHidden(on); }

QString FolderTab::folderName() const
{
    const QString n = Vfs::fileName(m_pane->path());
    return n.isEmpty() ? QStringLiteral("/") : n;
}

QString FolderTab::title() const { return m_label.isEmpty() ? folderName() : m_label; }

void FolderTab::setLabel(const QString& label)
{
    if (label == m_label) return;
    m_label = label;
    emit titleChanged(title());
}

void FolderTab::setLocked(bool on)
{
    if (on == m_locked) return;
    m_locked = on;
    if (!on) {
        m_pane->setLockGuard({});
    } else {
        QPointer<FolderTab> self(this);
        m_pane->setLockGuard([self](const QString& path) {
            if (!self || !self->m_locked) return false;
            emit self->openInNewTab(path);
            return true;
        });
    }
    emit titleChanged(title());
    emit iconChanged();
}

// desktop.ini may be UTF-16 (with BOM) or ANSI
static QString readIni(const QString& file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray b = f.read(64 * 1024);
    if (b.startsWith("\xff\xfe")) return QString::fromUtf16(reinterpret_cast<const char16_t*>(b.constData() + 2), (b.size() - 2) / 2);
    return QString::fromLocal8Bit(b);
}

FolderTab::FolderIcon FolderTab::lookUpIcon(const QString& folder)
{
    FolderIcon out;
    if (folder.isEmpty() || Vfs::isVirtual(folder)) return out;
    // Windows: desktop.ini [.ShellClassInfo] IconResource= / IconFile=
    const QString ini = readIni(QDir(folder).filePath(QStringLiteral("desktop.ini")));
    static const QRegularExpression iconKey(QStringLiteral("^\\s*(IconResource|IconFile)\\s*=\\s*(.+)$"),
                                            QRegularExpression::MultilineOption | QRegularExpression::CaseInsensitiveOption);
    if (iconKey.match(ini).hasMatch()) {
        out.custom = true;
#ifdef Q_OS_WIN
        if (void* h = ShellIcon::load(QDir::toNativeSeparators(folder).toStdWString(), false)) {
            out.image = QImage::fromHICON(static_cast<HICON>(h));
            ShellIcon::destroy(h);
        }
#else
        QString res = iconKey.match(ini).captured(2).trimmed().section(',', 0, 0);
        res = QDir::fromNativeSeparators(res);
        if (QFileInfo(res).isRelative()) res = QDir(folder).filePath(res);
        out.image = IcoReader::readImage(res, 32);
#endif
        return out;
    }
    // KDE / freedesktop: .directory [Desktop Entry] Icon=name-or-path
    QFile dir(QDir(folder).filePath(QStringLiteral(".directory")));
    if (dir.open(QIODevice::ReadOnly | QIODevice::Text)) {
        static const QRegularExpression icon(QStringLiteral("^\\s*Icon\\s*=\\s*(.+)$"), QRegularExpression::MultilineOption);
        const auto m = icon.match(QString::fromUtf8(dir.read(64 * 1024)));
        if (m.hasMatch()) {
            QString v = m.captured(1).trimmed();
            out.custom = true;
            if (v.contains('/')) {
                if (QFileInfo(v).isRelative()) v = QDir(folder).filePath(v);
                out.image = IcoReader::readImage(v, 32);
            } else out.themeName = v;
        }
    }
    return out;
}

void FolderTab::updateIcon()
{
    const QString mode = DisplayConfig::load().tabIcons;   // "off", "custom", "all"
    const int gen = ++m_iconGen;
    if (mode == QLatin1String("off")) { m_icon = QIcon(); emit iconChanged(); return; }
    const QString folder = m_pane->path();
    QPointer<FolderTab> self(this);
    Async::run(this, [folder] { return lookUpIcon(folder); }, [self, gen, mode](FolderIcon fi) {
        if (!self || gen != self->m_iconGen) return;
        QIcon icon;
        if (!fi.image.isNull()) icon = QIcon(QPixmap::fromImage(fi.image));
        else if (!fi.themeName.isEmpty()) icon = QIcon::fromTheme(fi.themeName);
        if (icon.isNull() && mode == QLatin1String("all")) icon = QFileIconProvider().icon(QAbstractFileIconProvider::Folder);
        self->m_icon = icon;
        emit self->iconChanged();
    });
}


