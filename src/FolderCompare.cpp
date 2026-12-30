// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "FolderCompare.h"
#include "Archive.h"
#include "DisplayConfig.h"
#include "FolderSize.h"
#include "Job.h"
#include "Sftp.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QIcon>
#include <QLocale>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QSet>
#include <algorithm>

namespace FolderCompare {

namespace {

/// The side of a row from a walked item (none: the side has no such item).
Side sideOf(const FolderWalk::Item* i)
{
    Side s;
    if (!i) return s;
    s.exists = true;
    s.isDir = i->isDir;
    s.size = i->size;
    s.modified = i->modified;
    return s;
}

/// Whether `key` lies below one of the folders in `cut` (folders that are only on one side, or a file on the
/// other: everything in them is part of their own row).
bool below(const QString& key, const QSet<QString>& cut)
{
    for (qsizetype i = key.indexOf('/'); i > 0; i = key.indexOf('/', i + 1))
        if (cut.contains(key.left(i))) return true;
    return false;
}

} // namespace

/// The rows of a comparison from the items of both folders (FolderWalk::walk): one per file that differs or is
/// the same, one per folder that is only on one side (what is in it gets no rows), one per name that is a file
/// on one side and a folder on the other. Folders on both sides get no row; what is in them does. Each row
/// gets its state; actions are left to the caller (defaultAction). `caseless`: names that differ only in case
/// are the same (local folders on Windows). Sorted by path, case ignored. Used by compare; tests call it directly.
QList<Row> match(const QList<FolderWalk::Item>& left, const QList<FolderWalk::Item>& right, bool caseless)
{
    auto keyOf = [caseless](const QString& rel) { return caseless ? rel.toLower() : rel; };
    QHash<QString, const FolderWalk::Item*> l, r;
    for (const FolderWalk::Item& i : left) l.insert(keyOf(i.rel), &i);
    for (const FolderWalk::Item& i : right) r.insert(keyOf(i.rel), &i);
    QStringList keys = l.keys();
    for (auto it = r.cbegin(); it != r.cend(); ++it)
        if (!l.contains(it.key())) keys << it.key();
    std::sort(keys.begin(), keys.end());   // a folder comes before what is in it

    QList<Row> rows;
    QSet<QString> cut;
    for (const QString& key : std::as_const(keys)) {
        if (below(key, cut)) continue;
        const FolderWalk::Item* a = l.value(key);
        const FolderWalk::Item* b = r.value(key);
        if (a && b && a->isDir && b->isDir) continue;
        Row row;
        row.rel = a ? a->rel : b->rel;
        row.left = sideOf(a);
        row.right = sideOf(b);
        if (!b) row.state = State::LeftOnly;
        else if (!a) row.state = State::RightOnly;
        else if (a->isDir != b->isDir) row.state = State::Kinds;
        else if (Job::isNewer(a->modified, b->modified)) row.state = State::LeftNewer;
        else if (Job::isNewer(b->modified, a->modified)) row.state = State::RightNewer;
        else row.state = a->size == b->size ? State::Same : State::Differ;
        if ((a && a->isDir) || (b && b->isDir)) cut.insert(key);
        rows << row;
    }
    std::sort(rows.begin(), rows.end(), [](const Row& x, const Row& y) {
        return x.rel.compare(y.rel, Qt::CaseInsensitive) < 0;
    });
    return rows;
}

/// Whether the files `a` and `b` hold the same bytes (local files of the same size). Read in blocks; false when
/// one cannot be read, or when `cancelled` says so.
static bool sameContent(const QString& a, const QString& b, const std::function<bool()>& cancelled)
{
    QFile fa(a), fb(b);
    if (!fa.open(QIODevice::ReadOnly) || !fb.open(QIODevice::ReadOnly)) return false;
    constexpr qint64 kBlock = 1 << 20;
    while (!fa.atEnd()) {
        if (cancelled && cancelled()) return false;
        if (fa.read(kBlock) != fb.read(kBlock)) return false;
    }
    return fb.atEnd();
}

/// Whether "Compare contents" can be used for `left` and `right`: both local (reading every file of a server
/// or an archive would mean fetching or unpacking it).
bool canCompareContents(const QString& left, const QString& right)
{
    return !Vfs::isVirtual(left) && !Vfs::isVirtual(right);
}

/// Compares the folders `left` and `right` (local, `sftp://` or inside archives): both are walked
/// (FolderWalk::walk; `deep`: with their subfolders), then matched (match). With `contents` (local folders
/// only, canCompareContents) files of the same size on both sides are read: the same bytes make them the same
/// whatever their times, other bytes at the same time make them State::Content. The rows have no actions yet.
/// Blocking: call it from a worker thread (ComparePanel). `cancelled` is asked while walking and reading.
Result compare(const QString& left, const QString& right, bool deep, const std::function<bool()>& cancelled,
               bool contents)
{
    Result res;
    QList<FolderWalk::Item> items[2];
    const QString roots[2] = {left, right};
    for (int s = 0; s < 2; ++s) {
        const FolderWalk::Outcome o = FolderWalk::walk(roots[s], [&](const FolderWalk::Item& i) { items[s] << i; },
                                                       cancelled, deep);
        if (o.cancelled) { res.cancelled = true; return res; }
        if (!o.error.isEmpty()) {
            res.error = QStringLiteral("%1: %2").arg(Vfs::shownPath(roots[s]), o.error);
            return res;
        }
        res.unreadable += o.unreadable;
    }
    bool caseless = false;
#ifdef Q_OS_WIN
    caseless = !Vfs::isVirtual(left) && !Vfs::isVirtual(right);
#endif
    res.rows = match(items[0], items[1], caseless);
    if (contents && canCompareContents(left, right)) {
        for (Row& row : res.rows) {
            if (!row.left.exists || !row.right.exists || row.left.isDir || row.right.isDir || row.left.size != row.right.size)
                continue;
            if (cancelled && cancelled()) { res.cancelled = true; return res; }
            if (sameContent(pathIn(left, row.rel), pathIn(right, row.rel), cancelled)) row.state = State::Same;
            else if (row.state == State::Same) row.state = State::Content;
        }
    }
    return res;
}

/// What a row in `state` does when the person has not chosen: copy what is only on one side or newer there
/// to the other side, in the `direction` the dialog is set to. Rows that are the same, differ only in size, or
/// hold a file and a folder do nothing until chosen. Example: defaultAction(State::RightNewer, Direction::ToRight)
/// == Action::None (the newer file on the right is not overwritten by itself)
Action defaultAction(State state, Direction direction)
{
    const bool toRight = state == State::LeftOnly || state == State::LeftNewer;
    const bool toLeft = state == State::RightOnly || state == State::RightNewer;
    if (toRight && direction != Direction::ToLeft) return Action::ToRight;
    if (toLeft && direction != Direction::ToRight) return Action::ToLeft;
    return Action::None;
}

/// Whether `row` can do `action`: there must be something to copy, the side it goes to must be writable (not
/// an archive), and a file never replaces a folder (or the other way round). None is always allowed.
bool allows(const Row& row, Action action, bool leftWritable, bool rightWritable)
{
    if (action == Action::None) return true;
    if (row.state == State::Kinds) return false;
    if (action == Action::ToRight) return row.left.exists && rightWritable;
    return row.right.exists && leftWritable;
}

/// Whether files can be copied into `folder`: not into an archive (they are read-only here).
bool writable(const QString& folder)
{
    QString arc, inner;
    return !Archive::split(folder, &arc, &inner);
}

/// The state of a row in a few words, for the dialog's State column.
QString stateText(State state)
{
    switch (state) {
    case State::Same:       return QCoreApplication::translate("FolderCompare", "Same");
    case State::LeftOnly:   return QCoreApplication::translate("FolderCompare", "Only on the left");
    case State::RightOnly:  return QCoreApplication::translate("FolderCompare", "Only on the right");
    case State::LeftNewer:  return QCoreApplication::translate("FolderCompare", "Newer on the left");
    case State::RightNewer: return QCoreApplication::translate("FolderCompare", "Newer on the right");
    case State::Differ:     return QCoreApplication::translate("FolderCompare", "Same time, other size");
    case State::Content:    return QCoreApplication::translate("FolderCompare", "Same size and time, other content");
    case State::Kinds:      return QCoreApplication::translate("FolderCompare", "File and folder");
    }
    return {};
}

/// The size of one side as shown: empty for a folder or a missing item. The panel's list and the tooltip of
/// the Compare column.
QString sizeText(const Side& s)
{
    return s.exists && !s.isDir ? FolderSize::sizeText(s.size) : QString();
}

/// The time of one side, with seconds (times within 2 s count as the same, so they matter here).
QString timeText(const Side& s)
{
    if (!s.exists || !s.modified.isValid()) return {};
    const QDateTime t = s.modified.toLocalTime();
    return QLocale().toString(t.date(), QLocale::ShortFormat) + u' ' + t.time().toString(QStringLiteral("HH:mm:ss"));
}

/// The full path of `rel` below `folder`, for any kind of folder. Example: pathIn("D:/a", "sub/x.txt") == "D:/a/sub/x.txt"
QString pathIn(const QString& folder, const QString& rel)
{
    return Vfs::join(folder, rel);
}

/// The copy jobs that carry out the rows' actions: one for everything going to the right, one for everything
/// going to the left (none where nothing goes that way). Each item goes to the same place on the other side
/// (Job::setTargets) and replaces what is there without asking (Job::setAnswer; Preferences > Undo still
/// moves replaced files to the trash first). The jobs are not started: the caller enqueues them.
QList<Job*> jobs(const QList<Row>& rows, const QString& left, const QString& right)
{
    QList<Job*> out;
    for (const Action way : {Action::ToRight, Action::ToLeft}) {
        const QString& from = way == Action::ToRight ? left : right;
        const QString& to = way == Action::ToRight ? right : left;
        QStringList sources, targets;
        for (const Row& r : rows) {
            if (r.action != way) continue;
            sources << pathIn(from, r.rel);
            targets << pathIn(to, r.rel);
        }
        if (sources.isEmpty()) continue;
        auto* job = new Job(Job::Copy, sources, to);
        job->setTargets(targets);
        job->setAnswer(Job::Overwrite);
        out << job;
    }
    return out;
}

// ------------------------------------------------------------------ the comparisons on show

namespace {

/// One comparison as the file lists see it (publish): its two folders and its rows, found by their path.
struct Shown {
    QString roots[2];                // left, right
    bool caseless = false;           // names found regardless of case (local folders on Windows)
    bool deep = false;               // subfolders were compared: a folder on both sides has a state
    QList<Row> rows;
    QHash<QString, int> byRel;       // folded rel -> index into rows
    QHash<QString, int> inside;      // folded rel of a folder -> rows below it that differ
    int show = ShowAll;              // which items the file lists show (Show)
    bool writable[2] = {true, true}; // files can be copied into the side (not into an archive)
};

/// What the Compare column says about an item, seen from the side it is on.
enum class Here { None, Newer, Only, Older, Differ, Content, Kinds, Inside, Same };

QHash<const QObject*, Shown>& shownMap()
{
    static QHash<const QObject*, Shown> m;
    return m;
}

/// `s` as it is looked up: lower case when names are found regardless of case.
QString folded(const QString& s, bool caseless)
{
    return caseless ? s.toLower() : s;
}

/// The part of `path` below `root` ("" for the root itself, a null string when it is not below it).
QString relBelow(const QString& path, const QString& root, bool caseless)
{
    const Qt::CaseSensitivity cs = caseless ? Qt::CaseInsensitive : Qt::CaseSensitive;
    if (path.compare(root, cs) == 0) return QStringLiteral("");
    const QString prefix = root.endsWith(u'/') ? root : root + u'/';
    if (!path.startsWith(prefix, cs)) return QString();
    return path.mid(prefix.size());
}

/// The item at `path` in the comparison `sh`: the index of its row (-1: none, a folder on both sides), the side
/// it is on (0 left, 1 right) and the differences below it. An item inside a folder that is on one side only
/// (or against a file) has that folder's row. False when `path` is not below one of the compared folders.
bool indexIn(const Shown& sh, const QString& path, int* index, int* side, int* inside)
{
    for (int s = 0; s < 2; ++s) {
        const QString rel = relBelow(path, sh.roots[s], sh.caseless);
        if (rel.isEmpty()) continue;   // not below, or the compared folder itself
        const QString key = folded(rel, sh.caseless);
        auto it = sh.byRel.constFind(key);
        for (int at = key.lastIndexOf(u'/'); it == sh.byRel.cend() && at > 0; at = key.lastIndexOf(u'/', at - 1))
            it = sh.byRel.constFind(key.left(at));
        *index = it == sh.byRel.cend() ? -1 : *it;
        *side = s;
        *inside = sh.inside.value(key);
        return true;
    }
    return false;
}

/// The item at `path` in a comparison on show: its row (or null for a folder on both sides), the side it is on
/// and the differences below it. False when no comparison holds it (or knows nothing about it: below a folder
/// on both sides when subfolders were not compared).
bool find(const QString& path, const Shown** shown, const Row** row, int* side, int* inside)
{
    for (const Shown& sh : std::as_const(shownMap())) {
        int index = -1;
        if (!indexIn(sh, path, &index, side, inside)) continue;
        if (index < 0 && *inside == 0 && !sh.deep) continue;
        *shown = &sh;
        *row = index < 0 ? nullptr : &sh.rows.at(index);
        return true;
    }
    return false;
}

/// What the Compare column says about the item at `path` (Here::None: not part of a comparison on show).
Here hereOf(const QString& path, const Row** rowOut = nullptr, int* sideOut = nullptr, int* insideOut = nullptr)
{
    const Shown* sh = nullptr;
    const Row* row = nullptr;
    int side = 0, inside = 0;
    if (!find(path, &sh, &row, &side, &inside)) return Here::None;
    if (rowOut) *rowOut = row;
    if (sideOut) *sideOut = side;
    if (insideOut) *insideOut = inside;
    if (!row) return inside > 0 ? Here::Inside : Here::Same;
    const bool left = side == 0;
    switch (row->state) {
    case State::Same:       return Here::Same;
    case State::LeftOnly:   return left ? Here::Only : Here::None;
    case State::RightOnly:  return left ? Here::None : Here::Only;
    case State::LeftNewer:  return left ? Here::Newer : Here::Older;
    case State::RightNewer: return left ? Here::Older : Here::Newer;
    case State::Differ:     return Here::Differ;
    case State::Content:    return Here::Content;
    case State::Kinds:      return Here::Kinds;
    }
    return Here::None;
}

/// The words of the Compare column.
QString hereText(Here h, int inside)
{
    switch (h) {
    case Here::Newer:  return QCoreApplication::translate("FolderCompare", "Newer here");
    case Here::Only:   return QCoreApplication::translate("FolderCompare", "Only here");
    case Here::Older:  return QCoreApplication::translate("FolderCompare", "Older here");
    case Here::Differ: return QCoreApplication::translate("FolderCompare", "Other size");
    case Here::Content: return QCoreApplication::translate("FolderCompare", "Other content");
    case Here::Kinds:  return QCoreApplication::translate("FolderCompare", "File and folder");
    case Here::Inside: return QCoreApplication::translate("FolderCompare", "Differences inside: %1").arg(inside);
    case Here::Same:   return QCoreApplication::translate("FolderCompare", "Same");
    case Here::None:   break;
    }
    return {};
}

} // namespace

/// Shows the comparison of `owner` (the panel) in the Compare column of every file list: `rows` of the folders
/// `left` and `right` (FolderCompare::compare; `deep`: with subfolders). Replaces what `owner` showed before.
/// `show` (Show flags): which of their items the lists show (passes).
/// Folders on both sides have no row: they show how many rows below them differ (or Same, after a deep one).
void publish(const QObject* owner, const QString& left, const QString& right, const QList<Row>& rows, bool deep, int show)
{
    Shown sh;
    sh.show = show;
    sh.roots[0] = left;
    sh.roots[1] = right;
#ifdef Q_OS_WIN
    sh.caseless = !Vfs::isVirtual(left) && !Vfs::isVirtual(right);   // as compare() matches them
#endif
    sh.deep = deep;
    sh.writable[0] = writable(left);
    sh.writable[1] = writable(right);
    sh.rows = rows;
    for (int i = 0; i < rows.size(); ++i) {
        const QString key = folded(rows.at(i).rel, sh.caseless);
        sh.byRel.insert(key, i);
        if (rows.at(i).state == State::Same) continue;
        for (int at = key.indexOf(u'/'); at > 0; at = key.indexOf(u'/', at + 1)) ++sh.inside[key.left(at)];
    }
    shownMap().insert(owner, sh);
    emit notifier()->changed();
}

/// No longer shows the comparison of `owner` (the panel was closed, or compares again).
void withdraw(const QObject* owner)
{
    if (shownMap().remove(owner)) emit notifier()->changed();
}

/// Whether any comparison is on show. The file lists' filter asks this first: without one it does nothing.
bool active()
{
    return !shownMap().isEmpty();
}

/// Whether the items of `folder` are part of a comparison on show: the compared folders and the ones below them.
/// FilePane shows its Compare column then. `deep` (optional) is set to whether that comparison took in the
/// subfolders (FilePane turns on its recursive view then).
bool covers(const QString& folder, bool* deep)
{
    for (const Shown& sh : std::as_const(shownMap()))
        for (const QString& root : sh.roots)
            if (const QString rel = relBelow(folder, root, sh.caseless); !rel.isNull() && (rel.isEmpty() || sh.deep)) {
                if (deep) *deep = sh.deep;
                return true;   // below a compared folder only when subfolders were compared
            }
    return false;
}

/// Whether the file lists show the item at `path`: items of a comparison on show only when one of its Show
/// flags takes them (Same; Different: the name on both sides but the files differ, or on one side and not
/// copied; Copy to the right or left: what Synchronize does), everything else always. Folders with
/// differences inside stay while any difference is shown: they lead to them. FileSortProxy's filter.
bool passes(const QString& path)
{
    if (shownMap().isEmpty()) return true;
    const Shown* sh = nullptr;
    const Row* row = nullptr;
    int side = 0, inside = 0;
    if (!find(path, &sh, &row, &side, &inside)) return true;
    if (!row) return inside > 0 ? (sh->show & ~ShowSame) != 0 : (sh->show & ShowSame) != 0;
    if ((row->state == State::LeftOnly && side == 1) || (row->state == State::RightOnly && side == 0)) return true;
    // one item can be in more than one group: a newer file of another size is Different and Copy
    int kinds = 0;
    if (row->state == State::Same) kinds |= ShowSame;
    else if ((row->left.exists && row->right.exists) || row->action == Action::None) kinds |= ShowDifferent;
    if (row->action == Action::ToRight) kinds |= ShowToRight;
    if (row->action == Action::ToLeft) kinds |= ShowToLeft;
    return (sh->show & kinds) != 0;
}

/// The index of the row of `owner`'s comparison that holds the item at `path` (an item inside a folder on one
/// side only: that folder's row), and in `side` the side it is on (0 left, 1 right); -1 for none. ComparePanel: its buttons act on the items selected in the list.
int rowIndex(const QObject* owner, const QString& path, int* side)
{
    const auto it = shownMap().constFind(owner);
    int index = -1, at = 0, inside = 0;
    if (it == shownMap().cend() || !indexIn(*it, path, &index, &at, &inside)) return -1;
    if (side) *side = at;
    return index;
}

/// The box of the Copy column: empty (not copied from this side), or with the arrow of the way it is copied
/// (Action::ToRight on the left side, Action::ToLeft on the right); grey for an item inside a folder on one
/// side only (that folder's row decides). Made once each.
QIcon actionIcon(Action action, bool own)
{
    static QHash<int, QIcon> cache;
    const int key = int(action) * 2 + (own ? 1 : 0);
    if (const auto it = cache.constFind(key); it != cache.cend()) return *it;
    QIcon icon;
    for (int size : {16, 24, 32}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor ink = own ? QColor(0x30, 0x30, 0x30) : QColor(0xa0, 0xa0, 0xa0);
        const QColor arrow = own ? QColor(0x1f, 0x7a, 0xd1) : QColor(0xa0, 0xa0, 0xa0);
        const double m = size / 8.0;
        p.setPen(QPen(ink, qMax(1.0, size / 16.0)));
        p.setBrush(own ? QColor(Qt::white) : QColor(0xf2, 0xf2, 0xf2));
        p.drawRoundedRect(QRectF(m, m, size - 2 * m, size - 2 * m), size / 10.0, size / 10.0);
        if (action != Action::None) {   // the arrow: a shaft and a head, pointing where it goes
            const double y = size / 2.0, l = size * 0.27, r = size * 0.73, head = size * 0.18;
            const bool right = action == Action::ToRight;
            p.setPen(QPen(arrow, size / 9.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(QPointF(l, y), QPointF(r, y));
            const double tip = right ? r : l, back = right ? r - head : l + head;
            p.drawLine(QPointF(tip, y), QPointF(back, y - head));
            p.drawLine(QPointF(tip, y), QPointF(back, y + head));
        }
        p.end();
        icon.addPixmap(pm);
    }
    cache.insert(key, icon);
    return icon;
}

/// The action that copies an item from `side` (0 left, 1 right) to the other side.
Action fromSide(int side)
{
    return side == 0 ? Action::ToRight : Action::ToLeft;
}

/// The Copy column of the item at `path` for `role`: its box (Qt::DecorationRole) and what it means
/// (Qt::ToolTipRole). The box says whether Synchronize copies the item from this side to the other one; the
/// same file on the other side then has an empty box. No box where nothing can be copied from here: a folder
/// on both sides (not copied as a whole), a file against a folder, or the other side is an archive.
QVariant actionData(const QString& path, int role)
{
    if (role != Qt::DecorationRole && role != Qt::ToolTipRole) return {};
    const Shown* sh = nullptr;
    const Row* row = nullptr;
    int side = 0, inside = 0;
    if (!find(path, &sh, &row, &side, &inside) || !row) return {};
    const Action from = fromSide(side);
    if (!allows(*row, from, sh->writable[0], sh->writable[1])) return {};
    const bool own = folded(relBelow(path, sh->roots[side], sh->caseless), sh->caseless) == folded(row->rel, sh->caseless);
    const bool copied = row->action == from;
    if (role == Qt::DecorationRole) return actionIcon(copied ? from : Action::None, own);
    if (!own) return QCoreApplication::translate("FolderCompare", "The folder it is in is copied as a whole");
    const QString what = copied ? (side == 0 ? QCoreApplication::translate("FolderCompare", "Synchronize copies it to the right")
                                             : QCoreApplication::translate("FolderCompare", "Synchronize copies it to the left"))
                       : row->action != Action::None ? QCoreApplication::translate("FolderCompare", "Synchronize copies the other side's item here")
                       : QCoreApplication::translate("FolderCompare", "Synchronize leaves it as it is");
    return what + u'\n' + QCoreApplication::translate("FolderCompare", "Click: copy it to the other side, or not (for all selected items)");
}

/// The Compare columns of the item at `path` (any kind of path, as the file lists have it) for `role`.
/// DisplayConfig::Compare: the words (Qt::DisplayRole) and both sides (Qt::ToolTipRole).
/// DisplayConfig::CompareAction: the box of what Synchronize does (actionData). Empty for items no comparison on show holds. FileModel and RemoteModel use it.
QVariant cellData(const QString& path, int column, int role)
{
    if (role != Qt::DisplayRole && role != Qt::DecorationRole && role != Qt::ToolTipRole) return {};
    if (shownMap().isEmpty()) return {};
    if (column == DisplayConfig::CompareAction) return actionData(path, role);
    if (role == Qt::DecorationRole) return {};
    const Row* row = nullptr;
    int side = 0, inside = 0;
    const Here h = hereOf(path, &row, &side, &inside);
    if (h == Here::None) return {};
    if (role == Qt::DisplayRole) return hereText(h, inside);
    if (!row) return hereText(h, inside);
    auto sideLine = [](const QString& title, const Side& s) {
        if (!s.exists) return title + u' ' + QCoreApplication::translate("FolderCompare", "(missing)");
        if (s.isDir) return title + u' ' + QCoreApplication::translate("FolderCompare", "(folder)");
        return title + u' ' + sizeText(s) + QStringLiteral(", ") + timeText(s);
    };
    return QStringList{stateText(row->state),
                       sideLine(QCoreApplication::translate("FolderCompare", "Left:"), row->left),
                       sideLine(QCoreApplication::translate("FolderCompare", "Right:"), row->right)}.join(u'\n');
}

/// A click on the box of `clicked` in the Copy column of a file list (FilePane): the panel of its comparison
/// gets it (Notifier::actionRequested) and changes what Synchronize does with `paths` (the selection, or just
/// `clicked`).
void requestAction(const QStringList& paths, const QString& clicked)
{
    for (auto it = shownMap().cbegin(); it != shownMap().cend(); ++it) {
        int index = -1, side = 0, inside = 0;
        if (indexIn(*it, clicked, &index, &side, &inside) && index >= 0) {
            emit notifier()->actionRequested(it.key(), paths, clicked);
            return;
        }
    }
}

/// The order of the Compare column when sorting by it: newer here first, then only here, older, other size,
/// other content, file and folder, differences inside, the same, and last the items outside a comparison.
int rankOf(const QString& path)
{
    if (shownMap().isEmpty()) return 0;
    const Here h = hereOf(path);
    return h == Here::None ? 99 : int(h);
}

/// The same item on the other side of a comparison on show: `path` below one compared folder, the same part
/// below the other one; empty when `path` is in none (or is a compared folder itself). Used to scroll the other
/// file list along (FilePane).
QString counterpart(const QString& path)
{
    for (const Shown& sh : std::as_const(shownMap()))
        for (int s = 0; s < 2; ++s)
            if (const QString rel = relBelow(path, sh.roots[s], sh.caseless); !rel.isEmpty())
                return pathIn(sh.roots[1 - s], rel);
    return QString();
}

/// A file list of a comparison scrolled (FilePane): the other one follows (Notifier::scrolled). `paths`: its rows
/// on show from the top, `tops`: their positions in pixels.
void reportScroll(const QObject* source, const QStringList& paths, const QList<int>& tops)
{
    emit notifier()->scrolled(source, paths, tops);
}

/// A file list of a comparison opened or closed `folder` in its tree (FilePane): the other one does the same
/// (Notifier::expanded).
void reportExpanded(const QObject* source, const QString& folder, bool open)
{
    emit notifier()->expanded(source, folder, open);
}

/// The one notifier: changed() when a comparison is shown, changes or is closed (the file lists repaint).
Notifier* notifier()
{
    static Notifier n;
    return &n;
}

} // namespace FolderCompare
