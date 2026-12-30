// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QVariantMap>
#include "Backdrop.h"

// How file displays look and behave: columns, sorting, double-click actions and the
// recursive view. Stored in the "display" section of the same JSON file as the toolbars,
// so there is still one configuration file. Missing keys fall back to the defaults.
// THE DEFAULTS are in resources/setup.json, "display" (built into the program): change a default there
// and rebuild. The values written below are only a stand-in for a key that file lacks.
struct DisplayConfig
{
    // Logical columns ("fields") of FileModel. The first four are QFileSystemModel's own.
    enum Column {
        Name = 0, Size, Type, Modified,                 // QFileSystemModel
        Attr, Ext, Created,                             // ours (ids are stored in the config, so never renumber)
        Accessed, Path, Location, Parent, PathLength,
        ModDate, ModTime, ModRelative, SizeBytes, SizeKB,
        Owner, Group, Perms,
        SvnStatus, SvnRevision, SvnLastRev, SvnAuthor, SvnDate,   // Subversion (SvnStatus.h)
        Compare, CompareAction,                         // Compare Folders: state, what Synchronize does (FolderCompare::cellData)
        ColumnCount
    };

    struct ColumnSpec {
        QString id;          // "name", "size", ...
        int width = 0;       // 0 = default width
        bool operator==(const ColumnSpec& o) const { return id == o.id && width == o.width; }
    };
    struct Action {          // what a double-click runs: a command id plus arguments ("" = nothing)
        QString command;
        QVariantMap args;
        bool operator==(const Action& o) const { return command == o.command && args == o.args; }
    };

    QList<ColumnSpec> columns;          // visible columns, in display order (Name is always included)
    QList<ColumnSpec> resultsColumns;   // the same for find results; empty: columns with Location second
    static QList<ColumnSpec> resultsColumnsOf(const QList<ColumnSpec>& folder, const QList<ColumnSpec>& results);
    QString sortColumn = "name";
    bool sortDescending = false;
    bool foldersFirst = true;
    // Mouse actions per target and button. Targets: folder, file, empty (space in a file display),
    // tab. Buttons: double (left double-click / Enter), middle, right, back, forward.
    // Missing entries do nothing; right-click falls back to the normal behaviour then.
    QMap<QString, Action> mouse;        // key "target.button", e.g. "folder.middle"
    Action mouseAction(const QString& target, const QString& button) const { return mouse.value(target + '.' + button); }
    void setMouseAction(const QString& target, const QString& button, const Action& a) { mouse[target + '.' + button] = a; }
    static QStringList mouseTargets();  // folder, file, empty, tab
    static QStringList mouseButtons();  // double, middle, right, back, forward
    // File types: names matching one of the patterns (*.txt, *.jp*g, readme*) get their own action for
    // a mouse button; buttons a type leaves unset use the general "file" action. A set button with an
    // empty command does nothing for that type.
    struct FileType {
        QString name;
        QStringList patterns;
        QMap<QString, Action> mouse;   // button -> action
        bool enabled = true;           // off ("disabled": true): kept, but no file counts as this type
        bool matches(const QString& fileName) const;
        bool operator==(const FileType& o) const { return name == o.name && patterns == o.patterns && mouse == o.mouse && enabled == o.enabled; }
    };
    // wildcard patterns ("*.log; notes?.txt"): split from what a person typed, and matched against a file name
    static QStringList splitPatterns(const QString& text);
    static bool matchesPatterns(const QStringList& patterns, const QString& fileName);
    QList<FileType> fileTypes;
    // What a button does on a file: the first matching type that sets it, else mouse["file.<button>"].
    Action fileAction(const QString& fileName, const QString& button) const;
    bool selectByName = true;           // true: only a click on the name selects, the rest of the row is empty space
    bool selectFolderLeft = true;       // a folder above the one shown opens (Up, Back, path bar): the subfolder left is selected
    QString filterKey = "*";          // typed in a file display: opens the filter bar ("" = off)
    bool filterFolders = true;          // the filter bar hides non-matching folders too
    bool filterCloseOnAction = true;    // a file's or folder's action (double-click, Enter, ...) clears the filter
    // Window title of a window. Codes: {dir} folder path, {name} folder name, {tab} number of the
    // current tab, {tabs} number of tabs, {files} / {folders} entries shown, {dest} destination folder.
    QString windowTitle = QStringLiteral("{dir} \u2013 Directory Maestro");
    // Status bar definition: one section per line, codes in braces (see StatusBar.h).
    static QString defaultStatusBar();
    QString statusBar = defaultStatusBar();
    bool lockToolbars = true;           // toolbars cannot be dragged, moved or undocked
    bool openMenusOnHover = true;       // menu bar: once a menu is open, pointing at another title opens it
    int driveLabelChars = 16;           // drive buttons: a longer label is cut, ending in "…" (0: never)
    bool showHidden = false;            // new windows show hidden files (View > Show Hidden Files toggles per window)
    // the "Size" column: "auto" (1.2 MB), "bytes" (1,234,567) or "kb" (1,206 KB); "Size (bytes)" and
    // "Size (KB)" always show theirs (sizeColumnText() in FileModel.h)
    QString sizeFormat = QStringLiteral("auto");
    static QStringList sizeFormats();
    // How a file display shows its items: "details" (columns), "list" (small icons in columns, top to
    // bottom), "icons" (small icons in rows) or "thumbnails" (previews of images and media).
    QString viewMode = QStringLiteral("details");
    static QStringList viewModes();
    int nameMargin = 0;                 // Details / List: pixels of air around file names (left of the icon, above, below)
    int rowSpacing = -1;                // Details / List: -1 = rows as tall as the style makes them; 0..16 = text (or icon) height + this above and below
    bool alternateRows = true;          // Details: every second row a little darker (lighter on dark themes)
    QString alternateColor;             // its colour ("#rrggbb"); "" = automatic (5 % of the text colour into the background)
    int thumbnailWheelRows = 1;         // rows per mouse-wheel notch in the thumbnails view (0 = by pixels)
    int thumbnailSize = 128;            // pixels, 48..512 (Ctrl+wheel in the thumbnails view)
    QString thumbnailShape = QStringLiteral("square");   // the picture area: "square", "4:3", "3:2" or "16:9"
    static QStringList thumbnailShapes();
    int thumbnailGap = 16;              // pixels between the thumbnails, 0..48
    // "grid" (cells of one size and shape) or "rows" (every picture as wide as its own shape, one height)
    QString thumbnailLayout = QStringLiteral("grid");
    static QStringList thumbnailLayouts();
    int fontSize = 0;                   // file display text in points, 6..48 (Ctrl+wheel); 0 = the normal font
    // Archives as folders: extension -> library ("7zip" or "unrar"), and where the libraries are
    // ("" = found automatically). See Archive.h.
    QMap<QString, QString> archiveHandlers = defaultArchiveHandlers();
    static QMap<QString, QString> defaultArchiveHandlers();
    QString sevenZipLibrary;
    QString unrarLibrary;
    // The picture shown while dragging files: "rows", "names", "icon" or "none" (DragImage.h), and its
    // opacity in percent (10..100).
    QString dragImage = QStringLiteral("rows");
    int dragOpacity = 100;
    bool dragLabel = true;              // "Move to <folder>" / "Copy to <folder>" next to the pointer
    // Push buttons' corner radius in pixels (ButtonStyle; 0 = as the style draws them)
    int buttonRadius = 6;
    int tooltipDelay = 700;   // ms until a tooltip shows (Preferences > General > Appearance)
    // Expert mode: the check boxes that switch entries off without deleting them (toolbar, menu and context
    // menu entries, keys, file types, path aliases). Off: no check boxes; entries switched off stay grey.
    bool expertMode = false;
    QString colorScheme = QStringLiteral("system");   // "system", "light" or "dark" (ButtonStyle::setColorScheme)
    // Windows property columns (ShellProps): read at all, on network drives, for online-only cloud files
    bool propsEnabled = true;
    bool propsNetwork = false;
    bool propsCloud = false;
    // Backdrops: a picture behind the file displays and behind the window window (Backdrop.h)
    Backdrop::Spec fileBackdrop{QString(), QStringLiteral("fill"), 25};
    Backdrop::Spec windowBackdrop;
    // Tray icon (Tray.h): shown (on by default on Windows) and Directory Maestro kept running there after the last window closes
#ifdef Q_OS_WIN
    bool trayIcon = true;
#else
    bool trayIcon = false;
#endif
    bool trayKeepRunning = false;
    // A start while Directory Maestro runs opens a new window in the running one (Instance.h); off: a program of its own
    bool singleInstance = true;
    // Rename (F2): in the file display itself or in a dialog, and what is selected at first:
    // "name" = without the extension, "all" = the whole name (InlineRename.h).
    QString iconTheme = QStringLiteral("Maestro");   // "" = system icons; else a theme of Icons::themes() (Icons.h)
    bool renameInPlace = true;
    bool renameOnClick = true;          // a click on the selected item's name (after a pause) renames it
    // Jobs window: how many jobs it lists at most; file action log: how many entries are kept (FileLog.h)
    int jobsShown = 20;
    int logEntries = 1000;
    // the name of a copy that cannot keep its name, "" = the built-in pattern (Job::copyName)
    QString copyName;
    QList<int> adminDurations{5, 15, 30, 60};   // Administrator Mode: minutes offered
    int undoSteps = 30;                 // Edit > Undo: file actions kept (0 = no undo)
    bool undoTrashOverwritten = false;  // overwritten files go to the trash first, so Undo brings them back
    int findResultsKept = 10;           // find results kept in files for after a restart (0 = none)
    QString renameSelect = QStringLiteral("name");
    // Path aliases (name -> folder) for the path field: Preferences > General > Path Aliases (PathEdit.h)
    // An alias switched off ("disabled": true) stays in the list, but the path field does not know it.
    struct PathAlias {
        QString name, path;
        bool enabled = true;
        bool operator==(const PathAlias& o) const { return name == o.name && path == o.path && enabled == o.enabled; }
    };
    static QList<PathAlias> defaultPathAliases();
    QList<PathAlias> pathAliases = defaultPathAliases();
    // Preferences > File Displays > Tabs: no tab row with one tab; folder icons "off" | "custom" | "all"
    bool tabsHideSingle = false;
    bool tabsCloseButtons = true;       // the x on each tab
    bool tabsRows = true;               // tabs that don't fit go on to further rows (else scroll buttons)
    QString tabIcons = QStringLiteral("custom");
    // Preferences > Windows > Preview: text files in the preview
    bool previewWrap = false;           // long lines wrap at the pane's width
    bool previewLineNumbers = false;    // the line numbers at the left
    int previewTabWidth = 4;            // a tab is as wide as this many characters (1 to 16)
    int serverRefreshSeconds = 0;       // a server folder shown is read again this often (0: only F5)
    int previewTextKB = 512;            // the most of a text file the preview reads, KB
    QStringList previewEndPatterns{QStringLiteral("*.log")};   // long text files the preview shows from their end
    int previewServerMB = 10;           // files on SFTP servers: the most downloaded for the preview, MB (0: none)
    // Preferences > File Displays > Dual Pane: the path field of the active (SOURCE) side and of the
    // others; "" = from the system colours (highlight / a tint of it, a gray border)
    QString pathActiveBorder, pathActiveBack, pathInactiveBorder, pathInactiveBack;
    bool pathButtonsInner = false;      // the right side's buttons beside the path: left of it (towards the left pane)
    void applyGlobal() const;           // hands archives, the drag picture and rename to their (application-wide) owners
    static bool expert();               // the expert mode in use (set by applyGlobal)
    static void setExpert(bool on);     // applyGlobal; tests
    QString language;                   // "" = the system's language, else "en", "de", ... (Language.h); at start
    bool recursive = false;             // new panes start in recursive view
    int recursiveDepth = 3;             // folder levels expanded below the current folder

    // The defaults are the "display" section of the built-in resources/setup.json (change them there); the
    // values written in this struct only stand in for a key missing from that file. Path aliases are not in
    // the file: they depend on the folders the system has (PathAliases::defaults).
    static DisplayConfig defaults();
    static DisplayConfig fromJson(const QJsonObject& o);   // missing keys keep their defaults
    static DisplayConfig fromJsonOver(DisplayConfig base, const QJsonObject& o);   // missing keys keep base's
    QJsonObject toJson() const;
    QJsonObject mouseJson() const;

    static DisplayConfig load();                      // from the user config (or the built-in default)
    static bool save(const DisplayConfig& cfg);       // replaces only the "display" section

    // Column catalogue
    static int totalColumns();                       // ColumnCount + the Windows property columns (ShellProps)
    static QStringList allColumnIds();                // in logical order
    static int columnIndex(const QString& id);        // -1 if unknown
    static QString columnId(int logical);
    static QString columnTitle(int logical);
    static int defaultWidth(int logical);
    static QString columnCategory(int logical);       // "Name and Path", "Date and Time", ...
    static QStringList categories();                  // in display order
    static QString propCategory(const QString& group);   // "Windows: Music"
    static bool isPropCategory(const QString& category);
    static bool rightAligned(int logical);            // numbers

    static constexpr int kMaxDepth = 64;

    bool operator==(const DisplayConfig& o) const;
};
