// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Icons.h"
#include "IcoReader.h"
#include "CommandRegistry.h"
#include "Platform.h"
#include "ToolbarBuilder.h"
#include "Utils.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QRegularExpression>
#include <QApplication>
#include <QHash>
#include <QStyle>
#include <QFont>
#include <QFontDatabase>
#include <QPainter>
#include <QPalette>
#include <QPixmap>

static QIcon drawLayoutIcon(bool dual)
{
    QIcon icon;
    const QColor fg = QApplication::palette().color(QPalette::WindowText);
    for (int s : {16, 24, 32, 48}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, false);
        QPen pen(fg);
        pen.setWidth(qMax(1, s / 16));
        p.setPen(pen);
        const int m = s / 8;
        const QRect r(m, m + s / 8, s - 2 * m - 1, s - 2 * m - s / 4 - 1);
        p.drawRect(r);
        p.fillRect(QRect(r.left() + 1, r.top() + 1, r.width() - 1, s / 8), fg); // title strip
        if (dual)
            p.drawLine(r.center().x(), r.top() + s / 8, r.center().x(), r.bottom());
        icon.addPixmap(pm);
    }
    return icon;
}

static QIcon drawFilterIcon()
{
    QIcon icon;
    const QColor fg = QApplication::palette().color(QPalette::Highlight);
    for (int s : {16, 24, 32}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        const qreal u = s / 16.0;
        const QPointF funnel[] = {{1 * u, 2 * u}, {15 * u, 2 * u}, {9.5 * u, 8 * u}, {9.5 * u, 14 * u},
                                  {6.5 * u, 12.5 * u}, {6.5 * u, 8 * u}};
        p.drawPolygon(funnel, 6);
        icon.addPixmap(pm);
    }
    return icon;
}

// Windows has no icon theme: map the common theme names to the style's built-in icons.
static QIcon styleFallback(const QString& name)
{
    static const QHash<QString, QStyle::StandardPixmap> map{
        {"go-up", QStyle::SP_ArrowUp},
        {"go-previous", QStyle::SP_ArrowBack},
        {"go-next", QStyle::SP_ArrowForward},
        {"go-home", QStyle::SP_DirHomeIcon},
        {"view-refresh", QStyle::SP_BrowserReload},
        {"folder-new", QStyle::SP_FileDialogNewFolder},
        {"folder-open", QStyle::SP_DirOpenIcon},
        {"edit-delete", QStyle::SP_TrashIcon},
        {"drive-harddisk", QStyle::SP_DriveHDIcon},
        {"window-close", QStyle::SP_TitleBarCloseButton},
        {"application-exit", QStyle::SP_DialogCloseButton},
    };
    const auto it = map.constFind(name);
    return it == map.constEnd() ? QIcon() : QApplication::style()->standardIcon(it.value());
}

static QIcon drawLockIcon()
{
    QIcon icon;
    const QColor fg = QApplication::palette().color(QPalette::WindowText);
    for (int s : {16, 24, 32}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal u = s / 16.0;
        p.setPen(QPen(fg, 1.6 * u));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(4.5 * u, 1.5 * u, 7 * u, 9 * u), 0, 180 * 16);   // shackle
        p.drawLine(QPointF(4.5 * u, 6 * u), QPointF(4.5 * u, 7.5 * u));
        p.drawLine(QPointF(11.5 * u, 6 * u), QPointF(11.5 * u, 7.5 * u));
        p.setPen(Qt::NoPen);
        p.setBrush(fg);
        p.drawRoundedRect(QRectF(2.5 * u, 7 * u, 11 * u, 8 * u), 1.5 * u, 1.5 * u);   // body
        icon.addPixmap(pm);
    }
    return icon;
}

// A glyph of Windows' icon font (Segoe Fluent Icons on Windows 11, Segoe MDL2 Assets on 10): the same
// look as the icons Qt takes from it for theme names such as edit-copy. Null where neither font exists.
static QIcon fontGlyphIcon(char16_t glyph)
{
    static const QString family = [] {
        for (const char* f : {"Segoe Fluent Icons", "Segoe MDL2 Assets"})
            if (QFontDatabase::hasFamily(QLatin1String(f))) return QString::fromLatin1(f);
        return QString();
    }();
    if (family.isEmpty()) return {};
    QIcon icon;
    for (int s : {16, 20, 24, 32, 48}) {
        QPixmap pm(s, s);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::TextAntialiasing);
        QFont f(family);
        f.setPixelSize(s);
        p.setFont(f);
        p.setPen(QApplication::palette().color(QPalette::WindowText));
        p.drawText(QRect(0, 0, s, s), Qt::AlignCenter, QString(QChar(glyph)));
        icon.addPixmap(pm);
    }
    return icon;
}

static QIcon systemIcon(const QString& name)
{
    if (name == QLatin1String("builtin:move")) {   // Move to Destination: like Copy's icon, a "move to folder"
        const QIcon glyph = fontGlyphIcon(u'\uE8DE');
        if (!glyph.isNull()) return glyph;
        for (const char* t : {"go-jump", "edit-cut"}) {
            const QIcon themed = QIcon::fromTheme(QLatin1String(t));
            if (!themed.isNull()) return themed;
        }
        return QApplication::style()->standardIcon(QStyle::SP_ArrowRight);
    }
    if (name == QLatin1String("builtin:lock")) {
        const QIcon themed = QIcon::fromTheme("object-locked");
        return themed.isNull() ? drawLockIcon() : themed;
    }
    if (name == QLatin1String("builtin:layout-single")) return drawLayoutIcon(false);
    if (name == QLatin1String("builtin:layout-dual"))   return drawLayoutIcon(true);
    if (name == QLatin1String("builtin:filter")) {
        const QIcon themed = QIcon::fromTheme("view-filter");
        return themed.isNull() ? drawFilterIcon() : themed;
    }
    if (name == QLatin1String("builtin:recursive"))   // Recursive View: resources/icons (an icon theme may replace it)
        return QIcon(QStringLiteral(":/icons/recursive-file-view-toggle.svg"));
    if (name.startsWith(QLatin1String("builtin:"))) {   // builtin:pane-swap -> resources/icons/pane-swap.svg
        const QString file = QStringLiteral(":/icons/%1.svg").arg(name.mid(8));
        if (QFile::exists(file)) return QIcon(file);
    }
    const QIcon themed = QIcon::fromTheme(name);
    return themed.isNull() ? styleFallback(name) : themed;
}

/// icon with left and right exchanged, at the sizes bars and menus use (16, 24 and 32 px, also for 2x
/// screens). Used for the right pane's "to the other pane" button (Window::updatePathActions). A null icon
/// stays null.
QIcon Icons::mirrored(const QIcon& icon)
{
    if (icon.isNull()) return icon;
    QIcon out;
    for (int size : {16, 24, 32})
        for (qreal dpr : {1.0, 2.0}) {
            QPixmap pm = QPixmap::fromImage(Utils::flipped(icon.pixmap(QSize(size, size), dpr).toImage(), Qt::Horizontal));
            pm.setDevicePixelRatio(dpr);
            out.addPixmap(pm);
        }
    return out;
}

static QString g_theme;
static const char* const kBuiltInThemes = ":/themes";   // the themes shipped in the program (resources/themes)
static const char* const kExts[] = {"svg", "png", "ico", "xpm", "bmp", "jpg", "jpeg", "gif", "webp"};

namespace Icons {

QStringList fileFilters()
{
    QStringList out;
    const QList<QByteArray> fmts = QImageReader::supportedImageFormats();
    for (const char* e : kExts)
        if (fmts.contains(QByteArray(e)) || qstrcmp(e, "svg") == 0 || qstrcmp(e, "ico") == 0)   // .ico: own reader
            out << QStringLiteral("*.") + QLatin1String(e);
    return out;
}

bool isFile(const QString& name)
{
    if (name.isEmpty() || name.startsWith(QLatin1String("builtin:"))) return false;
    if (name.contains('/') || name.contains('\\')) return true;
    const QString ext = QFileInfo(name).suffix().toLower();
    for (const char* e : kExts) if (ext == QLatin1String(e)) return true;
    return false;
}

QString resolveFile(const QString& name)
{
    QString p = QDir::fromNativeSeparators(name);
    if (p.startsWith(QLatin1String("~/"))) p = QDir::homePath() + p.mid(1);
    if (QDir::isRelativePath(p)) p = ToolbarBuilder::configDir() + '/' + p;
    return QFileInfo(p).isFile() ? QFileInfo(p).absoluteFilePath() : QString();
}

QString storedName(const QString& path)
{
    const QString cfg = QDir(ToolbarBuilder::configDir()).absolutePath();
    const QString abs = QFileInfo(path).absoluteFilePath();
    if (Platform::isInside(abs, cfg)) return QDir(cfg).relativeFilePath(abs);
    return abs;
}

QIcon loadFile(const QString& path)
{
    QIcon icon;
    if (path.isEmpty()) return icon;
    if (QFileInfo(path).suffix().compare(QLatin1String("svg"), Qt::CaseInsensitive) == 0) {
        icon = QIcon(path);   // drawn at any size (Qt's SVG icon engine)
        return icon.availableSizes().isEmpty() && icon.pixmap(16).isNull() ? QIcon() : icon;
    }
    // .ico / .cur: read by IcoReader, so they work without Qt's qico image plugin (not always deployed)
    const QList<QImage> ico = IcoReader::read(path);
    if (!ico.isEmpty()) {
        for (const QImage& img : ico) icon.addPixmap(QPixmap::fromImage(img));
        return icon;
    }
    QImageReader r(path);
    do {   // every image of a multi-image file
        const QImage img = r.read();
        if (!img.isNull()) icon.addPixmap(QPixmap::fromImage(img));
    } while (r.jumpToNextImage());
    return icon;
}

QString userFolder() { return ToolbarBuilder::configDir() + QStringLiteral("/icons"); }

QStringList folders()
{
    QStringList out{userFolder()};
    const QString app = QCoreApplication::applicationDirPath() + QStringLiteral("/icons");
    if (QFileInfo(app).isDir()) out << app;
    out << QString::fromLatin1(kBuiltInThemes);   // last: a folder of yours with the same name wins
    return out;
}

bool isBuiltIn(const QString& folder) { return folder.startsWith(QLatin1String(kBuiltInThemes)); }

QStringList themes()
{
    QStringList out;
    for (const QString& f : folders())
        for (const QString& d : QDir(f).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase))
            if (!out.contains(d)) out << d;
    return out;
}

void setTheme(const QString& t) { g_theme = t; }
QString theme() { return g_theme; }

QString themeFolder(const QString& t)
{
    if (t.isEmpty()) return {};
    for (const QString& f : folders())
        if (QFileInfo(f + '/' + t).isDir()) return f + '/' + t;
    return {};
}

static QIcon fromFolder(const QString& folder, const QString& name)
{
    if (folder.isEmpty()) return {};
    QString base = name;
    base.replace(':', '-');
    for (const char* e : kExts) {
        const QString p = folder + '/' + base + '.' + QLatin1String(e);
        if (QFileInfo(p).isFile()) {
            const QIcon i = loadFile(p);
            if (!i.isNull()) return i;
        }
    }
    return {};
}

QIcon themed(const QString& name) { return fromFolder(themeFolder(g_theme), name); }

QIcon get(const QString& name)
{
    if (name.isEmpty()) return {};
    if (isFile(name)) return loadFile(resolveFile(name));   // empty if it cannot be read: callers fall back
    QIcon i = themed(name);
    if (i.isNull()) i = fromFolder(userFolder(), name);
    return i.isNull() ? systemIcon(name) : i;
}

QStringList usedNames()
{
    QStringList out;
    for (const Command* c : CommandRegistry::instance().all())
        if (!c->iconName.isEmpty() && !isFile(c->iconName) && !out.contains(c->iconName)) out << c->iconName;
    for (const char* b : {"builtin:filter", "builtin:pin", "builtin:toolbar-grip", "drive-harddisk", "drive-removable-media", "network-server",
                          "image-x-generic", "text-x-generic", "application-octet-stream", "go-bottom"})   // the preview's buttons
        if (!out.contains(QLatin1String(b))) out << QLatin1String(b);
    out.sort();
    return out;
}

QString createTheme(const QString& t)
{
    QString name = t.trimmed();
    name.remove(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")));
    if (name.isEmpty()) return {};
    const QString dir = userFolder() + '/' + name;
    if (!QDir().mkpath(dir)) return {};
    QFile f(dir + QStringLiteral("/names.txt"));
    if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QString text = QCoreApplication::translate("Icons",
            "Put a picture for each icon you want to replace into this folder, named after the icon:\n"
            "<name>.svg, <name>.png or <name>.ico (an .ico may hold several sizes). Icons without a\n"
            "picture here come from the system. \"builtin:filter\" is looked for as \"builtin-filter\".\n"
            "Choose the theme in Preferences > General > Icons.\n\nThe icon names Directory Maestro uses:\n");
        for (QString n : usedNames()) text += QStringLiteral("  ") + n.replace(':', '-') + '\n';
        f.write(text.toUtf8());
    }
    return dir;
}

}   // namespace Icons
