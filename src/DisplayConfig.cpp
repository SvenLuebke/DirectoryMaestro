// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "Messages.h"
#include "UtilsJson.h"
#include "Commands.h"
#include "AdminMode.h"
#include "DisplayConfig.h"
#include "ButtonStyle.h"
#include "ShellProps.h"
#include "Undo.h"
#include <QColor>
#include "FilePane.h"
#include "FileModel.h"
#include "FileView.h"
#include "InlineRename.h"
#include "Icons.h"
#include "FileLog.h"
#include "FindResults.h"
#include "PathEdit.h"
#include "JobQueue.h"
#include "Job.h"
#include "Archive.h"
#include "DragImage.h"
#include "StatusBar.h"
#include "ToolbarBuilder.h"
#include "Tray.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <algorithm>
#include <QRegularExpression>

QString DisplayConfig::defaultStatusBar() { return StatusCodes::defaultDefinition(); }

namespace {
struct Field { const char* id; const char* title; int category; int width; bool right; };
const char* const kCategories[] = {
    QT_TRANSLATE_NOOP("FileModel", "Name and Path"),
    QT_TRANSLATE_NOOP("FileModel", "Date and Time"),
    QT_TRANSLATE_NOOP("FileModel", "File Size"),
    QT_TRANSLATE_NOOP("FileModel", "General"),
    QT_TRANSLATE_NOOP("FileModel", "Version Control"),
};
// Indexed by DisplayConfig::Column.
const Field kFields[DisplayConfig::ColumnCount] = {
    {"name",        QT_TRANSLATE_NOOP("FileModel", "Name"),                     0, 220, false},
    {"size",        QT_TRANSLATE_NOOP("FileModel", "Size"),                     2,  80, true},
    {"type",        QT_TRANSLATE_NOOP("FileModel", "Type"),                     3, 140, false},
    {"modified",    QT_TRANSLATE_NOOP("FileModel", "Modified"),                 1, 130, false},
    {"attr",        QT_TRANSLATE_NOOP("FileModel", "Attr"),                     3,  90, false},
    {"ext",         QT_TRANSLATE_NOOP("FileModel", "Extension"),                0,  60, false},
    {"created",     QT_TRANSLATE_NOOP("FileModel", "Created"),                  1, 130, false},
    {"accessed",    QT_TRANSLATE_NOOP("FileModel", "Accessed"),                 1, 130, false},
    {"path",        QT_TRANSLATE_NOOP("FileModel", "Full Path"),                0, 300, false},
    {"location",    QT_TRANSLATE_NOOP("FileModel", "Location"),                 0, 240, false},
    {"parent",      QT_TRANSLATE_NOOP("FileModel", "Parent Folder"),            0, 120, false},
    {"pathLength",  QT_TRANSLATE_NOOP("FileModel", "Path Length"),              0,  70, true},
    {"modDate",     QT_TRANSLATE_NOOP("FileModel", "Date (modified)"),          1,  90, false},
    {"modTime",     QT_TRANSLATE_NOOP("FileModel", "Time (modified)"),          1,  70, false},
    {"modRelative", QT_TRANSLATE_NOOP("FileModel", "Modified (relative)"),      1, 110, false},
    {"sizeBytes",   QT_TRANSLATE_NOOP("FileModel", "Size (bytes)"),             2, 100, true},
    {"sizeKB",      QT_TRANSLATE_NOOP("FileModel", "Size (KB)"),                2,  80, true},
    {"owner",       QT_TRANSLATE_NOOP("FileModel", "Owner"),                    3,  80, false},
    {"group",       QT_TRANSLATE_NOOP("FileModel", "Group"),                    3,  80, false},
    {"perms",       QT_TRANSLATE_NOOP("FileModel", "Permissions (octal)"),      3,  70, false},
    {"svnStatus",   QT_TRANSLATE_NOOP("FileModel", "SVN Status"),               4,  90, false},
    {"svnRevision", QT_TRANSLATE_NOOP("FileModel", "SVN Revision"),             4,  70, true},
    {"svnLastRev",  QT_TRANSLATE_NOOP("FileModel", "SVN Last Change"),          4,  70, true},
    {"svnAuthor",   QT_TRANSLATE_NOOP("FileModel", "SVN Author"),               4,  90, false},
    {"svnDate",     QT_TRANSLATE_NOOP("FileModel", "SVN Date"),                 4, 130, false},
    {"compare",     QT_TRANSLATE_NOOP("FileModel", "Compare"),                  3, 150, false},
    {"compareAction", QT_TRANSLATE_NOOP("FileModel", "Copy"),                   3,  52, false},
};
}

// The Windows property columns (ShellProps) follow our own: logical ColumnCount + their catalogue index.
// The configuration stores ids ("prop:System.Music.Artist"), so their numbers may differ between runs.
int DisplayConfig::totalColumns() { return ColumnCount + int(ShellProps::catalogue().size()); }

static const ShellProps::Prop* propAt(int logical)
{
    const int i = logical - DisplayConfig::ColumnCount;
    const auto& cat = ShellProps::catalogue();
    return i >= 0 && i < cat.size() ? &cat.at(i) : nullptr;
}

QStringList DisplayConfig::allColumnIds()
{
    QStringList l;
    for (const Field& f : kFields) l << QString::fromLatin1(f.id);
    for (const ShellProps::Prop& p : ShellProps::catalogue()) l << p.id;
    return l;
}

int DisplayConfig::columnIndex(const QString& id)
{
    if (id.startsWith(QLatin1String("prop:"))) {
        const int i = ShellProps::indexOf(id);
        return i < 0 ? -1 : ColumnCount + i;
    }
    for (int i = 0; i < ColumnCount; ++i)
        if (id == QLatin1String(kFields[i].id)) return i;
    return -1;
}

QString DisplayConfig::columnId(int logical)
{
    if (const ShellProps::Prop* p = propAt(logical)) return p->id;
    return logical >= 0 && logical < ColumnCount ? QString::fromLatin1(kFields[logical].id) : QString();
}

QString DisplayConfig::columnTitle(int logical)
{
    if (const ShellProps::Prop* p = propAt(logical)) return p->title;
    return logical >= 0 && logical < ColumnCount ? QCoreApplication::translate("FileModel", kFields[logical].title) : QString();
}

QString DisplayConfig::propCategory(const QString& group)
{
    return QCoreApplication::translate("FileModel", "Windows: %1").arg(group);
}

bool DisplayConfig::isPropCategory(const QString& category)
{
    return category.startsWith(QCoreApplication::translate("FileModel", "Windows: %1").section(QLatin1String("%1"), 0, 0));
}

int DisplayConfig::defaultWidth(int logical)
{
    if (const ShellProps::Prop* p = propAt(logical)) return p->width;
    return logical >= 0 && logical < ColumnCount ? kFields[logical].width : 100;
}

bool DisplayConfig::rightAligned(int logical)
{
    if (const ShellProps::Prop* p = propAt(logical)) return p->right;
    return logical >= 0 && logical < ColumnCount && kFields[logical].right;
}

QString DisplayConfig::columnCategory(int logical)
{
    if (const ShellProps::Prop* p = propAt(logical)) return propCategory(p->group);
    return logical >= 0 && logical < ColumnCount
        ? QCoreApplication::translate("FileModel", kCategories[kFields[logical].category]) : QString();
}

QStringList DisplayConfig::categories()
{
    QStringList l;
    for (const char* c : kCategories) l << QCoreApplication::translate("FileModel", c);
    for (const ShellProps::Prop& p : ShellProps::catalogue())   // then the Windows property groups
        if (!l.contains(propCategory(p.group))) l << propCategory(p.group);
    return l;
}

QStringList DisplayConfig::mouseTargets() { return {"folder", "file", "empty", "tab"}; }
QStringList DisplayConfig::mouseButtons() { return {"double", "middle", "right", "back", "forward"}; }

// What the code knows without resources/setup.json: only used for keys that file does not have.
static DisplayConfig builtInDefaults()
{
    DisplayConfig c;
    c.setMouseAction("folder", "double", {Cmd::ItemOpen, {}});
    c.setMouseAction("file", "double", {Cmd::ItemOpen, {}});
    c.setMouseAction("empty", "double", {Cmd::NavUp, {}});          // parent folder
    c.setMouseAction("folder", "middle", {Cmd::ItemOpenInNewTab, {}});
    c.setMouseAction("tab", "middle", {Cmd::TabClose, {}});         // like a browser
    c.setMouseAction("tab", "right", {Cmd::TabContextMenu, {}});    // rename, duplicate, lock, close others
    c.setMouseAction("folder", "right", {Cmd::ItemContextMenu, {}}); // Explorer's menu on Windows, ours elsewhere
    c.setMouseAction("file", "right", {Cmd::ItemContextMenu, {}});
    c.setMouseAction("empty", "right", {Cmd::FolderContextMenu, {}}); // the folder's menu (New, Paste, ...)
    for (const QString& t : DisplayConfig::mouseTargets()) {                     // mouse back/forward = folder history
        c.setMouseAction(t, "back", {Cmd::NavBack, {}});
        c.setMouseAction(t, "forward", {Cmd::NavForward, {}});
    }
    // Same look as before this was configurable: Name | Size | Modified | Attr | Type
    c.columns = {{"name", 220}, {"size", 80}, {"modified", 130}, {"attr", 90}};   // Type: off by default (header menu)
    return c;
}

DisplayConfig DisplayConfig::defaults()
{
    // read once: the "display" section of the shipped setup.json, over the code's own values
    static const DisplayConfig d = [] {
        QJsonObject setup, display;
        if (UtilsJson::read(QStringLiteral(":/defaults/setup.json"), &setup)) display = setup.value("display").toObject();
        else Messages::add(QStringLiteral("setup.json is missing from the resources: built-in display defaults are used"), Messages::Level::Warning);
        return fromJsonOver(builtInDefaults(), display);
    }();
    return d;
}

/// A column list from its JSON form (`[{"id": "name", "width": 220}, "size", ...]`): unknown and repeated
/// ids are left out, Name is put first when it is missing. For "columns" and "resultsColumns".
static QList<DisplayConfig::ColumnSpec> columnsFromJson(const QJsonArray& a)
{
    QList<DisplayConfig::ColumnSpec> cols;
    QStringList seen;
    for (const QJsonValue& v : a) {
        DisplayConfig::ColumnSpec s;
        if (v.isString()) s.id = v.toString();
        else { s.id = v.toObject().value("id").toString(); s.width = v.toObject().value("width").toInt(0); }
        if (DisplayConfig::columnIndex(s.id) < 0 || seen.contains(s.id)) continue;   // unknown or duplicate: ignored
        seen << s.id;
        cols << s;
    }
    if (!seen.contains("name")) cols.prepend({"name", 0});   // a list without names is useless
    return cols;
}

/// The JSON form of a column list (columnsFromJson reads it): id, and the width when one is set.
static QJsonArray columnsToJson(const QList<DisplayConfig::ColumnSpec>& cols)
{
    QJsonArray a;
    for (const DisplayConfig::ColumnSpec& s : cols) {
        QJsonObject o{{"id", s.id}};
        if (s.width > 0) o["width"] = s.width;
        a << o;
    }
    return a;
}

/// The columns of find results: results as kept, or when it is empty (never arranged on their own) the
/// folder columns with Location second, as find results come from many folders. Used by FilePane.
/// Example: DisplayConfig::resultsColumnsOf(cfg.columns, cfg.resultsColumns)
QList<DisplayConfig::ColumnSpec> DisplayConfig::resultsColumnsOf(const QList<ColumnSpec>& folder, const QList<ColumnSpec>& results)
{
    if (!results.isEmpty()) return results;
    QList<ColumnSpec> cols = folder;
    if (std::none_of(cols.cbegin(), cols.cend(), [](const ColumnSpec& s) { return s.id == QLatin1String("location"); }))
        cols.insert(qMin(1, int(cols.size())), {QStringLiteral("location"), 320});
    return cols;
}

static DisplayConfig::Action actionFromJson(const QJsonValue& v, const DisplayConfig::Action& def)
{
    if (v.isUndefined()) return def;
    if (v.isNull()) return {};
    if (v.isString()) return {v.toString(), {}};   // shorthand: "doubleClick": {"empty": "nav.up"}
    const QJsonObject o = v.toObject();
    return {o.value("command").toString(), o.value("args").toObject().toVariantMap()};
}

static QJsonObject actionToJson(const DisplayConfig::Action& a)
{
    QJsonObject o{{"command", a.command}};
    if (!a.args.isEmpty()) o["args"] = QJsonObject::fromVariantMap(a.args);
    return o;
}

bool DisplayConfig::FileType::matches(const QString& fileName) const { return matchesPatterns(patterns, fileName); }

/// Wildcard patterns from what a person typed or a file holds: split at ";", "," and blanks ("*.log; *.out").
QStringList DisplayConfig::splitPatterns(const QString& text)
{
    return text.split(QRegularExpression(QStringLiteral("[;,\\s]+")), Qt::SkipEmptyParts);
}

/// Whether fileName matches one of the wildcard patterns ("*.log", "notes?.txt"; case ignored). Used by the file
/// types and the preview's "Start at the end" patterns.
bool DisplayConfig::matchesPatterns(const QStringList& patterns, const QString& fileName)
{
    for (const QString& p : patterns) {
        const QString t = p.trimmed();
        if (t.isEmpty()) continue;
        const QRegularExpression re(QRegularExpression::wildcardToRegularExpression(t),
                                    QRegularExpression::CaseInsensitiveOption);
        if (re.match(fileName).hasMatch()) return true;
    }
    return false;
}

DisplayConfig::Action DisplayConfig::fileAction(const QString& fileName, const QString& button) const
{
    for (const FileType& t : fileTypes)
        if (t.enabled && t.mouse.contains(button) && t.matches(fileName)) return t.mouse.value(button);
    return mouseAction(QStringLiteral("file"), button);
}

DisplayConfig DisplayConfig::fromJson(const QJsonObject& o) { return fromJsonOver(defaults(), o); }

DisplayConfig DisplayConfig::fromJsonOver(DisplayConfig c, const QJsonObject& o)
{
    for (const QJsonValue& v : o.value("fileTypes").toArray()) {
        const QJsonObject t = v.toObject();
        FileType ft;
        ft.name = t.value("name").toString();
        const QJsonValue pv = t.value("patterns");
        if (pv.isString()) ft.patterns = splitPatterns(pv.toString());
        else for (const QJsonValue& p : pv.toArray()) ft.patterns << p.toString();
        const QJsonObject m = t.value("mouse").toObject();
        for (auto it = m.begin(); it != m.end(); ++it) ft.mouse[it.key()] = actionFromJson(it.value(), {});
        ft.enabled = ToolbarBuilder::isEnabled(t);
        c.fileTypes << ft;
    }
    if (o.contains("columns")) c.columns = columnsFromJson(o.value("columns").toArray());
    if (const QJsonArray r = o.value("resultsColumns").toArray(); !r.isEmpty()) c.resultsColumns = columnsFromJson(r);
    const QJsonObject sort = o.value("sort").toObject();
    if (columnIndex(sort.value("column").toString()) >= 0) c.sortColumn = sort.value("column").toString();
    if (sort.contains("order")) c.sortDescending = sort.value("order").toString() == "descending";
    c.foldersFirst = o.value("foldersFirst").toBool(c.foldersFirst);
    const QJsonObject fb = o.value("filterBar").toObject();
    if (fb.contains("key")) c.filterKey = fb.value("key").toString().left(1);
    c.filterFolders = fb.value("filterFolders").toBool(c.filterFolders);
    c.filterCloseOnAction = fb.value("closeOnAction").toBool(c.filterCloseOnAction);
    if (o.value("windowTitle").isString()) c.windowTitle = o.value("windowTitle").toString();
    c.showHidden = o.value("showHidden").toBool(c.showHidden);
    if (sizeFormats().contains(o.value("sizeFormat").toString())) c.sizeFormat = o.value("sizeFormat").toString();
    c.openMenusOnHover = o.value("openMenusOnHover").toBool(c.openMenusOnHover);
    c.lockToolbars = o.value("lockToolbars").toBool(c.lockToolbars);
    c.driveLabelChars = qBound(0, o.value("driveLabelChars").toInt(c.driveLabelChars), 200);
    // statusBar: an array of lines (one per section) or a single string with \n
    if (o.value("statusBar").isArray()) {
        QStringList lines;
        for (const QJsonValue& v : o.value("statusBar").toArray()) lines << v.toString();
        c.statusBar = lines.join('\n');
    } else if (o.value("statusBar").isString()) {
        c.statusBar = o.value("statusBar").toString();
    }
    if (o.contains("selectBy")) c.selectByName = o.value("selectBy").toString() == "name";
    c.selectFolderLeft = o.value("selectFolderLeft").toBool(c.selectFolderLeft);

    // older configs: "doubleClick": {"file": ..., "folder": ..., "empty": ...}
    const QJsonObject dbl = o.value("doubleClick").toObject();
    for (const char* t : {"file", "folder", "empty"})
        c.setMouseAction(QLatin1String(t), "double", actionFromJson(dbl.value(QLatin1String(t)), c.mouseAction(QLatin1String(t), "double")));
    // "mouse": {"folder": {"double": ..., "middle": ...}, "tab": {...}}
    const QJsonObject mouse = o.value("mouse").toObject();
    for (const QString& t : mouseTargets()) {
        const QJsonObject per = mouse.value(t).toObject();
        for (const QString& b : mouseButtons())
            c.setMouseAction(t, b, actionFromJson(per.value(b), c.mouseAction(t, b)));
    }

    const QJsonObject view = o.value("view").toObject();
    if (viewModes().contains(view.value("mode").toString())) c.viewMode = view.value("mode").toString();
    c.thumbnailSize = qBound(48, view.value("thumbnailSize").toInt(c.thumbnailSize), 512);
    c.thumbnailWheelRows = qBound(0, view.value("wheelRows").toInt(c.thumbnailWheelRows), 20);
    if (thumbnailShapes().contains(view.value("thumbnailShape").toString())) c.thumbnailShape = view.value("thumbnailShape").toString();
    c.thumbnailGap = qBound(0, view.value("thumbnailGap").toInt(c.thumbnailGap), 48);
    if (thumbnailLayouts().contains(view.value("thumbnailLayout").toString())) c.thumbnailLayout = view.value("thumbnailLayout").toString();
    c.nameMargin = qBound(0, view.value("nameMargin").toInt(c.nameMargin), 12);
    c.rowSpacing = qBound(-1, view.value("rowSpacing").toInt(c.rowSpacing), 16);
    c.alternateRows = view.value("alternateRows").toBool(c.alternateRows);
    if (const QString ac = view.value("alternateColor").toString(); QColor::isValidColorName(ac)) c.alternateColor = ac;
    if (const int fs = view.value("fontSize").toInt(0); fs > 0) c.fontSize = qBound(6, fs, 48);
    const QJsonObject arc = o.value("archives").toObject();
    if (arc.value("handlers").isObject()) {   // the whole map: removed extensions stay removed
        c.archiveHandlers.clear();
        const QJsonObject h = arc.value("handlers").toObject();
        for (auto it = h.begin(); it != h.end(); ++it)
            if (it.value().isString()) c.archiveHandlers.insert(it.key().toLower(), it.value().toString());
    }
    const QJsonObject libs = arc.value("libraries").toObject();
    c.sevenZipLibrary = libs.value("7zip").toString();
    c.unrarLibrary = libs.value("unrar").toString();
    c.language = o.value("language").toString(c.language);
    const QJsonObject drag = o.value("drag").toObject();
    if (DragImage::modes().contains(drag.value("image").toString())) c.dragImage = drag.value("image").toString();
    c.dragOpacity = qBound(10, drag.value("opacity").toInt(c.dragOpacity), 100);
    c.dragLabel = drag.value("label").toBool(c.dragLabel);
    c.buttonRadius = qBound(0, o.value("appearance").toObject().value("buttonRadius").toInt(c.buttonRadius), 14);
    c.tooltipDelay = qBound(0, o.value("appearance").toObject().value("tooltipDelay").toInt(c.tooltipDelay), 5000);
    c.expertMode = o.value("appearance").toObject().value("expertMode").toBool(c.expertMode);
    if (const QString s = o.value("appearance").toObject().value("colorScheme").toString(); ButtonStyle::colorSchemes().contains(s))
        c.colorScheme = s;
    {
        const QJsonObject wp = o.value("windowsProperties").toObject();
        c.propsEnabled = wp.value("enabled").toBool(c.propsEnabled);
        c.propsNetwork = wp.value("network").toBool(c.propsNetwork);
        c.propsCloud = wp.value("cloud").toBool(c.propsCloud);
    }
    {
        const QJsonObject bd = o.value("backdrops").toObject();
        c.fileBackdrop = Backdrop::Spec::fromJson(bd.value("fileDisplay").toObject(), c.fileBackdrop);
        c.windowBackdrop = Backdrop::Spec::fromJson(bd.value("window").toObject(), c.windowBackdrop);
    }
    {
        const QJsonObject tray = o.value("tray").toObject();
        c.trayIcon = tray.value("icon").toBool(c.trayIcon);
        c.trayKeepRunning = tray.value("keepRunning").toBool(c.trayKeepRunning);
    }
    c.singleInstance = o.value("start").toObject().value("singleInstance").toBool(c.singleInstance);
    c.iconTheme = o.value("icons").toObject().value("theme").toString(c.iconTheme);   // "" stays: system icons
    const QJsonObject jobs = o.value("jobs").toObject();
    c.jobsShown = qBound(1, jobs.value("shown").toInt(c.jobsShown), 1000);
    c.logEntries = qBound(10, jobs.value("logEntries").toInt(c.logEntries), 100000);
    c.copyName = jobs.value("copyName").toString(c.copyName);
    {
        if (o.value("admin").toObject().contains("durations")) {
            QStringList parts;
            for (const QJsonValue& v : o.value("admin").toObject().value("durations").toArray()) parts << QString::number(v.toInt());
            const QList<int> d = AdminMode::parseDurations(parts.join(','));
            if (!d.isEmpty()) c.adminDurations = d;
        }
        const QJsonObject undo = o.value("undo").toObject();
        c.undoSteps = qBound(0, undo.value("steps").toInt(c.undoSteps), 1000);
        c.undoTrashOverwritten = undo.value("trashOverwritten").toBool(c.undoTrashOverwritten);
        c.findResultsKept = qBound(0, o.value("findResults").toObject().value("kept").toInt(c.findResultsKept), 100);
    }
    if (o.contains("aliases")) {   // missing: the default aliases; an empty list is kept empty
        c.pathAliases.clear();
        for (const QJsonValue& v : o.value("aliases").toArray()) {
            const QString name = v.toObject().value("name").toString().trimmed();
            if (!name.isEmpty())
                c.pathAliases << PathAlias{name, v.toObject().value("path").toString(), ToolbarBuilder::isEnabled(v.toObject())};
        }
    }
    const QJsonObject previewObj = o.value("preview").toObject();
    c.previewWrap = previewObj.value("wrap").toBool(c.previewWrap);
    c.previewLineNumbers = previewObj.value("lineNumbers").toBool(c.previewLineNumbers);
    c.previewTabWidth = qBound(1, previewObj.value("tabWidth").toInt(c.previewTabWidth), 16);
    c.previewServerMB = qBound(0, previewObj.value("serverMB").toInt(c.previewServerMB), 1024);
    c.previewTextKB = qBound(16, previewObj.value("textKB").toInt(c.previewTextKB), 64 * 1024);
    if (const QJsonValue ev = previewObj.value("endPatterns"); ev.isString())
        c.previewEndPatterns = splitPatterns(ev.toString());
    else if (ev.isArray()) {
        c.previewEndPatterns.clear();
        for (const QJsonValue& p : ev.toArray()) c.previewEndPatterns << p.toString();
    }
    c.serverRefreshSeconds = qBound(0, o.value("servers").toObject().value("refreshSeconds").toInt(c.serverRefreshSeconds), 3600);
    const QJsonObject tabsObj = o.value("tabs").toObject();
    c.tabsHideSingle = tabsObj.value("hideSingle").toBool(c.tabsHideSingle);
    c.tabsCloseButtons = tabsObj.value("closeButtons").toBool(c.tabsCloseButtons);
    c.tabsRows = tabsObj.value("rows").toBool(c.tabsRows);
    if (QStringList{"off", "custom", "all"}.contains(tabsObj.value("icons").toString())) c.tabIcons = tabsObj.value("icons").toString();
    {
        c.pathButtonsInner = o.value("pathButtonsInner").toBool(c.pathButtonsInner);
        const QJsonObject pc = o.value("pathColors").toObject();
        auto color = [&pc](const char* key) {
            const QString v = pc.value(QLatin1String(key)).toString();
            return QColor::isValidColorName(v) ? v : QString();
        };
        c.pathActiveBorder = color("activeBorder");
        c.pathActiveBack = color("activeBackground");
        c.pathInactiveBorder = color("inactiveBorder");
        c.pathInactiveBack = color("inactiveBackground");
    }
    const QJsonObject ren = o.value("rename").toObject();
    c.renameInPlace = ren.value("inPlace").toBool(c.renameInPlace);
    c.renameOnClick = ren.value("onClick").toBool(c.renameOnClick);
    if (InlineRename::modes().contains(ren.value("select").toString())) c.renameSelect = ren.value("select").toString();
    const QJsonObject rec = o.value("recursive").toObject();
    c.recursive = rec.value("enabled").toBool(c.recursive);
    c.recursiveDepth = qBound(1, rec.value("depth").toInt(c.recursiveDepth), kMaxDepth);
    return c;
}

QStringList DisplayConfig::viewModes() { return {"details", "list", "icons", "thumbnails"}; }
QStringList DisplayConfig::thumbnailShapes() { return {"square", "4:3", "3:2", "16:9"}; }
QStringList DisplayConfig::sizeFormats() { return {"auto", "bytes", "kb"}; }
QStringList DisplayConfig::thumbnailLayouts() { return {"grid", "rows"}; }

QJsonObject DisplayConfig::mouseJson() const
{
    QJsonObject m;
    for (const QString& t : mouseTargets()) {
        QJsonObject per;
        for (const QString& b : mouseButtons()) per[b] = actionToJson(mouseAction(t, b));
        m[t] = per;
    }
    return m;
}

QJsonObject DisplayConfig::toJson() const
{
    return QJsonObject{
        {"columns", columnsToJson(columns)},
        {"resultsColumns", columnsToJson(resultsColumns)},   // [] = the folder columns with Location
        {"sort", QJsonObject{{"column", sortColumn}, {"order", sortDescending ? "descending" : "ascending"}}},
        {"foldersFirst", foldersFirst},
        {"selectBy", selectByName ? "name" : "row"},
        {"selectFolderLeft", selectFolderLeft},
        {"windowTitle", windowTitle},
        {"showHidden", showHidden},
        {"sizeFormat", sizeFormat},
        {"openMenusOnHover", openMenusOnHover},
        {"lockToolbars", lockToolbars},
        {"driveLabelChars", driveLabelChars},
        {"statusBar", QJsonArray::fromStringList(statusBar.split('\n'))},
        {"filterBar", QJsonObject{{"key", filterKey}, {"filterFolders", filterFolders}, {"closeOnAction", filterCloseOnAction}}},
        {"mouse", mouseJson()},
        {"fileTypes", [this] {
            QJsonArray a;
            for (const FileType& t : fileTypes) {
                QJsonObject m;
                for (auto it = t.mouse.begin(); it != t.mouse.end(); ++it) m[it.key()] = actionToJson(it.value());
                QJsonObject e{{"name", t.name}, {"patterns", QJsonArray::fromStringList(t.patterns)}, {"mouse", m}};
                ToolbarBuilder::setEnabled(e, t.enabled);
                a << e;
            }
            return a;
        }()},
        {"recursive", QJsonObject{{"enabled", recursive}, {"depth", recursiveDepth}}},
        {"view", QJsonObject{{"mode", viewMode}, {"thumbnailSize", thumbnailSize}, {"thumbnailShape", thumbnailShape}, {"thumbnailGap", thumbnailGap}, {"thumbnailLayout", thumbnailLayout}, {"wheelRows", thumbnailWheelRows}, {"nameMargin", nameMargin}, {"rowSpacing", rowSpacing}, {"fontSize", fontSize},
                             {"alternateRows", alternateRows}, {"alternateColor", alternateColor}}},
        {"language", language},
        {"drag", QJsonObject{{"image", dragImage}, {"opacity", dragOpacity}, {"label", dragLabel}}},
        {"appearance", QJsonObject{{"buttonRadius", buttonRadius}, {"tooltipDelay", tooltipDelay}, {"expertMode", expertMode}, {"colorScheme", colorScheme}}},
        {"windowsProperties", QJsonObject{{"enabled", propsEnabled}, {"network", propsNetwork}, {"cloud", propsCloud}}},
        {"backdrops", QJsonObject{{"fileDisplay", fileBackdrop.toJson()}, {"window", windowBackdrop.toJson()}}},
        {"tray", QJsonObject{{"icon", trayIcon}, {"keepRunning", trayKeepRunning}}},
        {"start", QJsonObject{{"singleInstance", singleInstance}}},
        {"servers", QJsonObject{{"refreshSeconds", serverRefreshSeconds}}},
        {"preview", QJsonObject{{"wrap", previewWrap}, {"lineNumbers", previewLineNumbers}, {"tabWidth", previewTabWidth}, {"serverMB", previewServerMB},
                                {"textKB", previewTextKB}, {"endPatterns", QJsonArray::fromStringList(previewEndPatterns)}}},
        {"rename", QJsonObject{{"inPlace", renameInPlace}, {"onClick", renameOnClick}, {"select", renameSelect}}},
        {"jobs", QJsonObject{{"shown", jobsShown}, {"logEntries", logEntries}, {"copyName", copyName}}},
        {"undo", QJsonObject{{"steps", undoSteps}, {"trashOverwritten", undoTrashOverwritten}}},
        {"findResults", QJsonObject{{"kept", findResultsKept}}},
        {"admin", QJsonObject{{"durations", [this] { QJsonArray a; for (int m : adminDurations) a << m; return a; }()}}},
        {"icons", QJsonObject{{"theme", iconTheme}}},
        {"tabs", QJsonObject{{"hideSingle", tabsHideSingle}, {"closeButtons", tabsCloseButtons}, {"rows", tabsRows}, {"icons", tabIcons}}},
        {"pathColors", QJsonObject{{"activeBorder", pathActiveBorder}, {"activeBackground", pathActiveBack},
                                   {"inactiveBorder", pathInactiveBorder}, {"inactiveBackground", pathInactiveBack}}},
        {"pathButtonsInner", pathButtonsInner},
        {"aliases", [this] {
            QJsonArray a;
            for (const PathAlias& p : pathAliases) {
                QJsonObject e{{"name", p.name}, {"path", p.path}};
                ToolbarBuilder::setEnabled(e, p.enabled);   // "disabled": true, only when off
                a.append(e);
            }
            return a;
        }()},
        {"archives", [this] {
            QJsonObject h;
            for (auto it = archiveHandlers.begin(); it != archiveHandlers.end(); ++it) h[it.key()] = it.value();
            return QJsonObject{{"handlers", h}, {"libraries", QJsonObject{{"7zip", sevenZipLibrary}, {"unrar", unrarLibrary}}}};
        }()},
    };
}

DisplayConfig DisplayConfig::load()
{
    return fromJson(ToolbarBuilder::loadConfig().value("display").toObject());
}

bool DisplayConfig::save(const DisplayConfig& cfg)
{
    QJsonObject all = ToolbarBuilder::loadConfig();   // keep the toolbars exactly as they are
    all["display"] = cfg.toJson();
    return ToolbarBuilder::saveUserConfig(all);
}

bool DisplayConfig::operator==(const DisplayConfig& o) const
{
    return columns == o.columns && resultsColumns == o.resultsColumns && sortColumn == o.sortColumn && sortDescending == o.sortDescending
        && foldersFirst == o.foldersFirst && selectByName == o.selectByName && selectFolderLeft == o.selectFolderLeft && windowTitle == o.windowTitle && statusBar == o.statusBar && showHidden == o.showHidden && sizeFormat == o.sizeFormat && openMenusOnHover == o.openMenusOnHover && lockToolbars == o.lockToolbars && driveLabelChars == o.driveLabelChars && filterKey == o.filterKey && filterFolders == o.filterFolders && filterCloseOnAction == o.filterCloseOnAction && mouseJson() == o.mouseJson() && fileTypes == o.fileTypes && recursive == o.recursive && recursiveDepth == o.recursiveDepth && viewMode == o.viewMode && thumbnailSize == o.thumbnailSize && thumbnailShape == o.thumbnailShape && thumbnailGap == o.thumbnailGap && thumbnailLayout == o.thumbnailLayout && thumbnailWheelRows == o.thumbnailWheelRows && nameMargin == o.nameMargin && fontSize == o.fontSize
        && rowSpacing == o.rowSpacing && alternateRows == o.alternateRows && alternateColor == o.alternateColor
        && language == o.language && dragImage == o.dragImage && dragOpacity == o.dragOpacity && dragLabel == o.dragLabel && buttonRadius == o.buttonRadius && tooltipDelay == o.tooltipDelay && expertMode == o.expertMode && colorScheme == o.colorScheme && propsEnabled == o.propsEnabled && propsNetwork == o.propsNetwork && propsCloud == o.propsCloud && fileBackdrop == o.fileBackdrop && windowBackdrop == o.windowBackdrop
        && trayIcon == o.trayIcon && trayKeepRunning == o.trayKeepRunning
        && renameInPlace == o.renameInPlace && renameOnClick == o.renameOnClick && renameSelect == o.renameSelect
        && jobsShown == o.jobsShown && logEntries == o.logEntries && copyName == o.copyName
        && undoSteps == o.undoSteps && adminDurations == o.adminDurations && undoTrashOverwritten == o.undoTrashOverwritten && iconTheme == o.iconTheme
        && findResultsKept == o.findResultsKept
        && previewWrap == o.previewWrap && previewLineNumbers == o.previewLineNumbers
        && previewTabWidth == o.previewTabWidth && previewServerMB == o.previewServerMB
        && pathAliases == o.pathAliases && tabsHideSingle == o.tabsHideSingle && tabsCloseButtons == o.tabsCloseButtons && tabsRows == o.tabsRows && serverRefreshSeconds == o.serverRefreshSeconds
        && previewTextKB == o.previewTextKB && singleInstance == o.singleInstance && previewEndPatterns == o.previewEndPatterns && tabIcons == o.tabIcons
        && pathActiveBorder == o.pathActiveBorder && pathActiveBack == o.pathActiveBack && pathButtonsInner == o.pathButtonsInner
        && pathInactiveBorder == o.pathInactiveBorder && pathInactiveBack == o.pathInactiveBack
        && archiveHandlers == o.archiveHandlers && sevenZipLibrary == o.sevenZipLibrary && unrarLibrary == o.unrarLibrary;
}

QList<DisplayConfig::PathAlias> DisplayConfig::defaultPathAliases()
{
    QList<PathAlias> out;
    for (const PathAliases::Alias& a : PathAliases::defaults()) out << PathAlias{a.name, a.path};
    return out;
}

QMap<QString, QString> DisplayConfig::defaultArchiveHandlers() { return Archive::defaultHandlers(); }

static bool g_expert = false;
bool DisplayConfig::expert() { return g_expert; }
void DisplayConfig::setExpert(bool on) { g_expert = on; }

void DisplayConfig::applyGlobal() const
{
    DragImage::setStyle(dragImage, dragOpacity);
    DragImage::setDropLabelEnabled(dragLabel);
    ButtonStyle::setColorScheme(colorScheme);   // first: it may change the style the others go over
    ButtonStyle::setRadius(buttonRadius);
    ButtonStyle::setToolTipDelay(tooltipDelay);
    setExpert(expertMode);
    ShellProps::setOptions({propsEnabled, propsNetwork, propsCloud});
    setSizeColumnFormat(sizeFormat);
    Backdrop::set(Backdrop::FileDisplay, fileBackdrop);
    Backdrop::set(Backdrop::WindowFrame, windowBackdrop);
    Tray::apply(trayIcon, trayKeepRunning);
    InlineRename::setSelectMode(renameSelect);
    Icons::setTheme(iconTheme);
    ButtonStyle::setToolbarGrip(Icons::themed(QStringLiteral("builtin:toolbar-grip")));
    QList<PathAliases::Alias> aliases;
    for (const PathAlias& p : pathAliases)
        if (p.enabled) aliases << PathAliases::Alias{p.name, p.path};   // the ones switched off are not known
    PathAliases::set(aliases);
    JobQueue::instance().setMaxShown(jobsShown);
    FileLog::setMaxEntries(logEntries);
    Job::setCopyPattern(copyName);
    Undo::setMaxSteps(undoSteps);
    ToolbarBuilder::setDriveLabelChars(driveLabelChars);
    Undo::setTrashOverwritten(undoTrashOverwritten);
    FindResults::setKept(findResultsKept);
    Archive::setLibraryPath(QStringLiteral("7zip"), sevenZipLibrary);
    Archive::setLibraryPath(QStringLiteral("unrar"), unrarLibrary);
    Archive::setHandlers(archiveHandlers);
    FilePane::setPathColors({pathActiveBorder, pathActiveBack, pathInactiveBorder, pathInactiveBack});
    FileView::setRowColors(alternateRows, alternateColor);
}
