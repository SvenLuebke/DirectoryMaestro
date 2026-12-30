// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "DragImage.h"
#include "Platform.h"
#include "ArchiveMime.h"
#ifdef Q_OS_WIN
#  include "WinDragNative.h"
#  include <QDir>
#  include <QFileInfo>
#  include <QUrl>
#endif

#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <QMouseEvent>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QPointer>
#include <QApplication>
#include <QCursor>
#include <QDrag>
#include <QFontMetrics>
#include <QIcon>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QSet>
#include <QStyle>
#include <QtMath>

namespace DragImage {

namespace {
QString g_mode = QStringLiteral("rows");
int g_opacity = 100;

QPixmap withOpacity(const QPixmap& src, int percent)
{
    if (percent >= 100 || src.isNull()) return src;
    QPixmap out(src.size());
    out.setDevicePixelRatio(src.devicePixelRatio());
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setOpacity(percent / 100.0);
    p.drawPixmap(0, 0, src);
    return out;
}

qreal ratioOf(QWidget* w) { return w ? w->devicePixelRatioF() : qApp->devicePixelRatio(); }

// The rows as they look in the list (the visible ones; at most what fits on the screen).
QPixmap rowsPicture(QAbstractItemView* view, const QModelIndexList& indexes, const QPoint& pointer, QPoint* hot)
{
    QWidget* vp = view->viewport();
    const QRect visible = vp->rect();
    QRegion region;
    for (const QModelIndex& i : indexes) {
        // the whole row: every column that is shown
        QRect r = view->visualRect(i);
        const QModelIndex last = i.siblingAtColumn(view->model()->columnCount(i.parent()) - 1);
        if (last.isValid()) r = r.united(view->visualRect(last));
        r.setLeft(qMax(r.left(), visible.left()));
        r.setRight(qMin(r.right(), visible.right()));
        if (r.intersects(visible)) region += r.intersected(visible);
    }
    if (region.isEmpty()) return {};
    const QRect bounds = region.boundingRect();
    const QPixmap all = vp->grab(bounds);
    QPixmap out(all.size());
    out.setDevicePixelRatio(all.devicePixelRatio());
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setClipRegion(region.translated(-bounds.topLeft()));
    p.drawPixmap(0, 0, all);
    p.end();
    *hot = pointer - bounds.topLeft();
    return out;
}

QIcon iconOf(const QModelIndex& i, QAbstractItemView* view)
{
    QIcon icon = i.data(Qt::DecorationRole).value<QIcon>();
    if (icon.isNull()) icon = view->style()->standardIcon(QStyle::SP_FileIcon);
    return icon;
}

QPixmap namesPicture(QAbstractItemView* view, const QModelIndexList& indexes, QPoint* hot)
{
    const int maxLines = 8;
    const QFontMetrics fm(view->font());
    const int iconSize = qMax(16, fm.height());
    const int lineH = qMax(iconSize, fm.height()) + 4;
    const int shown = int(qMin<qsizetype>(indexes.size(), maxLines));
    const int extra = int(indexes.size()) - shown;
    QStringList names;
    int width = 0;
    for (int k = 0; k < shown; ++k) {
        const QString n = fm.elidedText(indexes[k].data().toString(), Qt::ElideMiddle, 360);
        names << n;
        width = qMax(width, fm.horizontalAdvance(n));
    }
    const QString more = extra > 0 ? QCoreApplication::translate("DragImage", "+ %n more", nullptr, extra) : QString();
    if (!more.isEmpty()) width = qMax(width, fm.horizontalAdvance(more));
    const int pad = 6;
    const QSize size(pad * 2 + iconSize + 6 + width, pad * 2 + lineH * (shown + (extra > 0 ? 1 : 0)));
    const qreal dpr = ratioOf(view);
    QPixmap out(size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    QColor bg = view->palette().color(QPalette::Highlight);
    bg.setAlpha(220);
    QPainterPath path;
    path.addRoundedRect(QRectF(0.5, 0.5, size.width() - 1, size.height() - 1), 5, 5);
    p.fillPath(path, bg);
    p.setPen(view->palette().color(QPalette::HighlightedText));
    p.setFont(view->font());
    for (int k = 0; k < shown; ++k) {
        const int y = pad + k * lineH;
        iconOf(indexes[k], view).paint(&p, QRect(pad, y + (lineH - iconSize) / 2, iconSize, iconSize));
        p.drawText(QRect(pad + iconSize + 6, y, width, lineH), Qt::AlignVCenter | Qt::AlignLeft, names[k]);
    }
    if (extra > 0) {
        QFont f = view->font();
        f.setItalic(true);
        p.setFont(f);
        p.drawText(QRect(pad + iconSize + 6, pad + shown * lineH, width, lineH), Qt::AlignVCenter | Qt::AlignLeft, more);
    }
    p.end();
    *hot = QPoint(-12, -8);   // the picture sits just below and right of the pointer
    return out;
}

QPixmap iconPicture(QAbstractItemView* view, const QModelIndexList& indexes, QPoint* hot)
{
    const int s = 48;
    const qreal dpr = ratioOf(view);
    const QSize size(s + 14, s + 10);
    QPixmap out(size * dpr);
    out.setDevicePixelRatio(dpr);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);
    // a second icon behind the first when there are several
    if (indexes.size() > 1) {
        p.setOpacity(0.55);
        iconOf(indexes[1], view).paint(&p, QRect(8, 0, s, s));
        p.setOpacity(1.0);
    }
    iconOf(indexes[0], view).paint(&p, QRect(0, 6, s, s));
    if (indexes.size() > 1) {
        const QString n = QString::number(indexes.size());
        QFont f = view->font();
        f.setBold(true);
        p.setFont(f);
        const QFontMetrics fm(f);
        const int w = qMax(fm.height(), fm.horizontalAdvance(n) + 8);
        const QRect badge(size.width() - w - 1, size.height() - fm.height() - 1, w, fm.height());
        QPainterPath path;
        path.addRoundedRect(badge, fm.height() / 2.0, fm.height() / 2.0);
        p.fillPath(path, view->palette().color(QPalette::Highlight));
        p.setPen(view->palette().color(QPalette::HighlightedText));
        p.drawText(badge, Qt::AlignCenter, n);
    }
    p.end();
    *hot = QPoint(-10, -6);
    return out;
}

} // namespace

QStringList modes() { return {QStringLiteral("rows"), QStringLiteral("names"), QStringLiteral("icon"), QStringLiteral("none")}; }

void setStyle(const QString& m, int opacityPercent)
{
    g_mode = modes().contains(m) ? m : QStringLiteral("rows");
    g_opacity = qBound(10, opacityPercent, 100);
}

QString mode() { return g_mode; }
int opacity() { return g_opacity; }

QPixmap make(QAbstractItemView* view, const QModelIndexList& indexes, const QPoint& pointer, QPoint* hotSpot)
{
    QPoint hot;
    QPixmap pm;
    if (indexes.isEmpty() || g_mode == QLatin1String("none")) return {};
    if (g_mode == QLatin1String("names")) pm = namesPicture(view, indexes, &hot);
    else if (g_mode == QLatin1String("icon")) pm = iconPicture(view, indexes, &hot);
    else pm = rowsPicture(view, indexes, pointer, &hot);
    if (hotSpot) *hotSpot = hot;
    return withOpacity(pm, g_opacity);
}

QString& lastHint()
{
    static QString h;
    return h;
}

static void runDrag(QAbstractItemView* view, Qt::DropActions supported, Qt::DropAction defaultAction, Qt::MouseButton button);

namespace {
// After a drag the button release may never reach the list (Windows' own drag loop takes it), so the
// list still believes the button is down and the next mouse move would rubber-band select from where
// the drag started. Moves with a button "held" are ignored until the next real press or release.
class StaleButtonFilter : public QObject
{
public:
    using QObject::QObject;
    bool armed = false;
protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (!armed) return QObject::eventFilter(o, e);
        switch (e->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease:
            armed = false;
            break;
        case QEvent::MouseMove:
            if (static_cast<QMouseEvent*>(e)->buttons() != Qt::NoButton) return true;
            armed = false;   // the platform says no button: in step again
            break;
        default:
            break;
        }
        return QObject::eventFilter(o, e);
    }
};

/// The test hook of startDrag (setTestHook); empty: real drags.
std::function<void(QAbstractItemView*, Qt::MouseButton)>& testHook()
{
    static std::function<void(QAbstractItemView*, Qt::MouseButton)> hook;
    return hook;
}
}

/// Tests: startDrag calls `hook` (with the view and the button) instead of dragging; an empty hook ends that.
void setTestHook(std::function<void(QAbstractItemView*, Qt::MouseButton)> hook) { testHook() = std::move(hook); }

/// Drags the selection of `view` out, as QAbstractItemView would, with the picture of Preferences > Drag and
/// Drop. `button`: the button it is dragged with; with the right one it drops when that one is let go, and
/// the target asks what to do (our file displays: Copy here / Move here; Explorer: its menu). The selection
/// stays as it was. Used by FileView / FileIconView (left button) and FilePane (right button).
void startDrag(QAbstractItemView* view, Qt::DropActions supported, Qt::DropAction defaultAction, Qt::MouseButton button)
{
    // the selection as it was: a drag never changes it (moved items drop out of it by themselves)
    const QItemSelection before = view->selectionModel()->selection();
    const QPersistentModelIndex current = view->selectionModel()->currentIndex();
    if (testHook()) testHook()(view, button);   // tests: no real drag (the system's drag loop would block)
    else runDrag(view, supported, defaultAction, button);
    if (!view->selectionModel()) return;
    if (view->selectionModel()->selection() != before)
        view->selectionModel()->select(before, QItemSelectionModel::ClearAndSelect);
    if (current.isValid() && view->selectionModel()->currentIndex() != current)
        view->selectionModel()->setCurrentIndex(current, QItemSelectionModel::NoUpdate);
    // looked up by name: the filter has no Q_OBJECT, so findChild<StaleButtonFilter*> is not allowed
    static const QString kFilterName = QStringLiteral("maestroStaleButtonFilter");
    auto* f = static_cast<StaleButtonFilter*>(
        view->viewport()->findChild<QObject*>(kFilterName, Qt::FindDirectChildrenOnly));
    if (!f) {
        f = new StaleButtonFilter(view->viewport());
        f->setObjectName(kFilterName);
        view->viewport()->installEventFilter(f);
    }
    f->armed = true;
}

static void runDrag(QAbstractItemView* view, Qt::DropActions supported, Qt::DropAction defaultAction,
                    [[maybe_unused]] Qt::MouseButton button)   // only the Windows drag asks for it
{
    // one index per item (column 0), in the order shown, only what can be dragged
    QModelIndexList items;
    QSet<QPersistentModelIndex> seen;
    const QModelIndexList sel = view->selectionModel()->selectedIndexes();
    for (const QModelIndex& i : sel) {
        const QModelIndex c0 = i.siblingAtColumn(0);
        if (!c0.isValid() || seen.contains(c0) || !(view->model()->flags(c0) & Qt::ItemIsDragEnabled)) continue;
        seen.insert(c0);
        items << c0;
    }
    if (items.isEmpty()) return;
    std::sort(items.begin(), items.end(), [view](const QModelIndex& a, const QModelIndex& b) {
        return view->visualRect(a).top() < view->visualRect(b).top()
            || (view->visualRect(a).top() == view->visualRect(b).top() && view->visualRect(a).left() < view->visualRect(b).left());
    });
    QMimeData* mime = view->model()->mimeData(items);
    if (!mime) return;
    Qt::DropAction done = Qt::IgnoreAction;
#ifdef Q_OS_WIN
    // Plain local files: our own Windows drag (WinDragNative.h). Qt's empties its data as soon as the drop
    // returns, and targets that copy in the background then get nothing.
    QStringList files;
    if (!qobject_cast<ArchiveMimeData*>(mime) && mime->hasUrls() && !qEnvironmentVariableIsSet("DIRMAESTRO_QT_DRAG")) {
        for (const QUrl& u : mime->urls()) {
            if (!u.isLocalFile() || !QFileInfo::exists(u.toLocalFile())) { files.clear(); break; }
            files << QDir::toNativeSeparators(u.toLocalFile());
        }
    }
    if (!files.isEmpty()) {
        QPoint hot;
        const QPixmap pm = make(view, items, view->viewport()->mapFromGlobal(QCursor::pos()), &hot);
        const QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);   // BGRA in memory
        WinDragImage wi;
        wi.width = img.width();
        wi.height = img.height();
        wi.bgraPremultiplied = img.isNull() ? nullptr : img.constBits();
        wi.hotX = qRound(hot.x() * pm.devicePixelRatio());
        wi.hotY = qRound(hot.y() * pm.devicePixelRatio());
        std::vector<std::wstring> paths;
        for (const QString& f : files) paths.push_back(f.toStdWString());
        unsigned allowed = 0;
        if (supported & Qt::CopyAction) allowed |= 1;   // DROPEFFECT_COPY
        if (supported & Qt::MoveAction) allowed |= 2;   // DROPEFFECT_MOVE
        if (supported & Qt::LinkAction) allowed |= 4;   // DROPEFFECT_LINK
        const WinDragResult r = winDragFiles(paths, allowed ? allowed : 1u, img.isNull() ? nullptr : &wi,
                                             button == Qt::RightButton);
        delete mime;
        done = !r.dropped ? Qt::IgnoreAction : (r.effect & 2) ? Qt::MoveAction : (r.effect & 4) ? Qt::LinkAction : Qt::CopyAction;
        if (r.dropped) return;
    } else
#endif
    {
        auto* drag = new QDrag(view);
        drag->setMimeData(mime);
        QPoint hot;
        const QPixmap pm = make(view, items, view->viewport()->mapFromGlobal(QCursor::pos()), &hot);
        if (!pm.isNull()) {
            drag->setPixmap(pm);
            drag->setHotSpot(hot);
        } else {
            QPixmap empty(1, 1);   // "none": an empty picture, so the platform does not draw one of its own
            empty.fill(Qt::transparent);
            drag->setPixmap(empty);
        }
        Qt::DropAction def = defaultAction;
        if (def == Qt::IgnoreAction || !(supported & def)) def = (supported & Qt::CopyAction) ? Qt::CopyAction : Qt::MoveAction;
        done = drag->exec(supported, def);
        hideDropLabel();   // dropped outside, or Esc
    }
    // Dropped outside Directory Maestro and nothing took it: Windows silently blocks drag and drop between a
    // program running as administrator and one that is not (either way round). Say so.
    if (done == Qt::IgnoreAction && !QApplication::widgetAt(QCursor::pos())) {
        const QPoint at = QCursor::pos();
        const QString target = Platform::elevationBlockedTarget(at.x(), at.y());
        QString msg;
        if (Platform::isElevated())
            msg = QCoreApplication::translate("DragImage",
                "Directory Maestro runs as administrator: Windows does not allow dragging files to Explorer or other "
                "programs that are not running as administrator. Start Directory Maestro normally, or use Ctrl+C / Ctrl+V.");
        else if (!target.isEmpty())
            msg = QCoreApplication::translate("DragImage",
                "%1 runs as administrator: Windows does not allow dragging files onto it from a program that "
                "is not. Start %1 normally (or both as administrator), or use Ctrl+C / Ctrl+V.").arg(target);
        if (!msg.isEmpty()) {
            QWidget* w = view->window();
            if (w->metaObject()->indexOfMethod("showMessage(QString,int)") >= 0)   // a Window
                QMetaObject::invokeMethod(w, "showMessage", Q_ARG(QString, msg), Q_ARG(int, 15000));
            lastHint() = msg;
        }
    }
}

namespace {
bool s_dropLabel = true;
QPointer<QLabel> s_label;
}

void setDropLabelEnabled(bool on)
{
    s_dropLabel = on;
    if (!on) hideDropLabel();
}

bool dropLabelEnabled() { return s_dropLabel; }

void showDropLabel(const QPoint& globalPos, Qt::DropAction action, const QString& targetFolder)
{
    if (!s_dropLabel || targetFolder.isEmpty() || (action != Qt::MoveAction && action != Qt::CopyAction)) {
        hideDropLabel();
        return;
    }
    if (!s_label) {
        s_label = new QLabel(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
        s_label->setObjectName("dropLabel");
        s_label->setAttribute(Qt::WA_TransparentForMouseEvents);
        s_label->setAttribute(Qt::WA_ShowWithoutActivating);
        s_label->setForegroundRole(QPalette::ToolTipText);
        s_label->setBackgroundRole(QPalette::ToolTipBase);
        s_label->setAutoFillBackground(true);
        s_label->setMargin(3);
        s_label->setFrameShape(QFrame::Box);
    }
    QString name = QFileInfo(targetFolder).fileName();
    if (name.isEmpty()) name = QDir::toNativeSeparators(targetFolder);   // a drive or "/"
    const QString text = action == Qt::MoveAction ? QCoreApplication::translate("DragImage", "Move to %1").arg(name)
                                                  : QCoreApplication::translate("DragImage", "Copy to %1").arg(name);
    if (s_label->text() != text) {
        s_label->setText(text);
        s_label->adjustSize();
    }
    s_label->move(globalPos + QPoint(18, 22));   // below right of the pointer, clear of the drag picture's hot spot
    if (!s_label->isVisible()) s_label->show();
}

void hideDropLabel()
{
    if (s_label) {
        s_label->hide();
        s_label->clear();
    }
}

QString dropLabelText() { return s_label && s_label->isVisible() ? s_label->text() : QString(); }

} // namespace DragImage
