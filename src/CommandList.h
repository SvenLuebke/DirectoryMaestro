// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Every command of Directory Maestro, once: its id (what toolbars, menus, keys and scripts name), its name
// in the menus, its icon, whether it is on/off (Checkable), and what may be written after its name.
// The id is used in code as Cmd::Name; the action is the function CmdRun::Name, written in the file that
// suits it (see the section headings). To add a command: one CMD line here plus its CmdRun function.
//
// CMD(Name, "id", QT_TRANSLATE_NOOP("Commands", "Menu text"), "icon", Plain | Checkable, arguments)
//   arguments: NOARGS, or ARGS("main", "rest", "switches", "keys", "example")
//     main      the value written right after the name, without NAME= ("nav.goto D:\Projects" -> path)
//     rest      item.run only: the words after the main value, as a list
//     switches  on/off words, blank-separated ("Go D:\x NEWTAB")
//     keys      other NAME=value arguments, blank-separated, in their spelling ("view.sortBy size order=...")
//     example   what may follow the name, shown under the command in the editors ("" = none)
//
// No include guard: Commands.h includes this file once for each thing it makes from the list.

// ---- handlers in CommandRegistry.cpp
CMD(AppQuit, "app.quit", QT_TRANSLATE_NOOP("Commands", "Quit"), "application-exit", Plain,
    NOARGS)
CMD(WindowNew, "window.new", QT_TRANSLATE_NOOP("Commands", "New Window"), "window-new", Plain,
    NOARGS)
CMD(WindowClose, "window.close", QT_TRANSLATE_NOOP("Commands", "Close Window"), "window-close", Plain,
    NOARGS)
CMD(TabNew, "tab.new", QT_TRANSLATE_NOOP("Commands", "New Tab"), "tab-new", Plain,
    NOARGS)
CMD(TabClose, "tab.close", QT_TRANSLATE_NOOP("Commands", "Close Tab"), "tab-close", Plain,
    NOARGS)
CMD(TabRename, "tab.rename", QT_TRANSLATE_NOOP("Commands", "Rename Tab..."), "edit-rename", Plain,
    ARGS("name", "", "", "", "Work"))
CMD(TabResetName, "tab.resetName", QT_TRANSLATE_NOOP("Commands", "Reset Tab Name"), "edit-undo", Plain,
    NOARGS)
CMD(TabDuplicate, "tab.duplicate", QT_TRANSLATE_NOOP("Commands", "Duplicate Tab"), "tab-duplicate", Plain,
    NOARGS)
CMD(TabLock, "tab.lock", QT_TRANSLATE_NOOP("Commands", "Lock Tab"), "builtin:lock", Plain,
    ARGS("", "", "", "on", "on=true"))
CMD(TabCloseOthers, "tab.closeOthers", QT_TRANSLATE_NOOP("Commands", "Close Other Tabs"), "tab-close-other", Plain,
    NOARGS)
CMD(TabCloseRight, "tab.closeRight", QT_TRANSLATE_NOOP("Commands", "Close Tabs to the Right"), "tab-close", Plain,
    NOARGS)
CMD(TabContextMenu, "tab.contextMenu", QT_TRANSLATE_NOOP("Commands", "Tab Menu"), "", Plain,
    NOARGS)
CMD(LayoutSingle, "layout.single", QT_TRANSLATE_NOOP("Commands", "Single Pane"), "builtin:layout-single", Plain,
    NOARGS)
CMD(LayoutDual, "layout.dual", QT_TRANSLATE_NOOP("Commands", "Dual Pane"), "builtin:layout-dual", Plain,
    NOARGS)
CMD(LayoutToggleDual, "layout.toggleDual", QT_TRANSLATE_NOOP("Commands", "Toggle Dual Pane"), "view-split-left-right", Plain,
    NOARGS)
CMD(LayoutFolderToOther, "layout.folderToOther", QT_TRANSLATE_NOOP("Commands", "Same Folder in the Other Pane"), "builtin:pane-to-other", Plain,
    NOARGS)
CMD(LayoutSwapPanes, "layout.swapPanes", QT_TRANSLATE_NOOP("Commands", "Swap Panes"), "builtin:pane-swap", Plain,
    NOARGS)
CMD(LayoutSyncNavigation, "layout.syncNavigation", QT_TRANSLATE_NOOP("Commands", "Synchronized Navigation"), "builtin:pane-sync", Checkable,
    NOARGS)
CMD(NavUp, "nav.up", QT_TRANSLATE_NOOP("Commands", "Parent Folder"), "go-up", Plain,
    NOARGS)
CMD(NavBack, "nav.back", QT_TRANSLATE_NOOP("Commands", "Back"), "go-previous", Plain,
    NOARGS)
CMD(NavForward, "nav.forward", QT_TRANSLATE_NOOP("Commands", "Forward"), "go-next", Plain,
    NOARGS)
CMD(NavHome, "nav.home", QT_TRANSLATE_NOOP("Commands", "Home"), "go-home", Plain,
    NOARGS)
CMD(NavRefresh, "nav.refresh", QT_TRANSLATE_NOOP("Commands", "Refresh"), "view-refresh", Plain,
    NOARGS)
CMD(NavRoot, "nav.root", QT_TRANSLATE_NOOP("Commands", "Root"), "drive-harddisk", Plain,
    NOARGS)
CMD(NavGoto, "nav.goto", QT_TRANSLATE_NOOP("Commands", "Go To..."), "folder-open", Plain,
    ARGS("path", "", "", "select", "D:\\Projects SELECT=D:\\Projects\\readme.txt"))
CMD(ItemOpen, "item.open", QT_TRANSLATE_NOOP("Commands", "Open"), "document-open", Plain,
    NOARGS)
CMD(ItemContextMenu, "item.contextMenu", QT_TRANSLATE_NOOP("Commands", "Context Menu"), "", Plain,
    ARGS("", "", "", "native", ""))
CMD(FolderContextMenu, "folder.contextMenu", QT_TRANSLATE_NOOP("Commands", "Folder Context Menu"), "", Plain,
    ARGS("", "", "", "native", ""))
CMD(ItemRun, "item.run", QT_TRANSLATE_NOOP("Commands", "Run Program..."), "system-run", Plain,
    ARGS("program", "arguments", "", "workdir", "notepad.exe {path}"))
CMD(ItemExec, "item.exec", QT_TRANSLATE_NOOP("Commands", "Run Command Line"), "system-run", Plain,
    NOARGS)
CMD(ItemToggleExpand, "item.toggleExpand", QT_TRANSLATE_NOOP("Commands", "Expand / Collapse Folder"), "", Plain,
    NOARGS)
CMD(EditSelectAll, "edit.selectAll", QT_TRANSLATE_NOOP("Commands", "Select All"), "edit-select-all", Plain,
    NOARGS)
CMD(EditInvertSelection, "edit.invertSelection", QT_TRANSLATE_NOOP("Commands", "Invert Selection"), "", Plain,
    NOARGS)
CMD(ViewShowHidden, "view.showHidden", QT_TRANSLATE_NOOP("Commands", "Show Hidden Files"), "view-visible", Checkable,
    NOARGS)
CMD(ViewPreview, "view.preview", QT_TRANSLATE_NOOP("Commands", "Preview Pane"), "view-preview", Checkable,
    NOARGS)
CMD(ViewFolderTree, "view.folderTree", QT_TRANSLATE_NOOP("Commands", "Folder Tree"), "view-list-tree", Plain,
    NOARGS)
CMD(ViewLockToolbars, "view.lockToolbars", QT_TRANSLATE_NOOP("Commands", "Lock Toolbars"), "object-locked", Checkable,
    NOARGS)
CMD(FileNewFolder, "file.newFolder", QT_TRANSLATE_NOOP("Commands", "New Folder..."), "folder-new", Plain,
    ARGS("name", "", "go", "", "Photos\\2026 go"))
CMD(SettingsEditToolbars, "settings.editToolbars", QT_TRANSLATE_NOOP("Commands", "Open Configuration Folder..."), "folder-open", Plain,
    NOARGS)
CMD(SettingsReloadToolbars, "settings.reloadToolbars", QT_TRANSLATE_NOOP("Commands", "Reload Toolbars"), "view-refresh", Plain,
    NOARGS)
CMD(SettingsCustomizeToolbars, "settings.customizeToolbars", QT_TRANSLATE_NOOP("Commands", "Customize Toolbars..."), "configure-toolbars", Plain,
    NOARGS)
CMD(ViewRecursive, "view.recursive", QT_TRANSLATE_NOOP("Commands", "Recursive View"), "builtin:recursive", Checkable,
    NOARGS)
CMD(ViewFilter, "view.filter", QT_TRANSLATE_NOOP("Commands", "Filter..."), "builtin:filter", Plain,
    ARGS("text", "", "pin", "", "*.txt PIN"))
CMD(ViewFoldersFirst, "view.foldersFirst", QT_TRANSLATE_NOOP("Commands", "Folders First"), "folder", Checkable,
    NOARGS)
CMD(ViewMode, "view.mode", QT_TRANSLATE_NOOP("Commands", "View Mode..."), "view-list-icons", Plain,
    ARGS("mode", "", "", "size", "thumbnails size=128"))
CMD(ViewSortBy, "view.sortBy", QT_TRANSLATE_NOOP("Commands", "Sort By..."), "view-sort", Plain,
    ARGS("column", "", "", "order", "size order=descending"))
CMD(SettingsPreferences, "settings.preferences", QT_TRANSLATE_NOOP("Commands", "Preferences..."), "preferences-system", Plain,
    ARGS("page", "", "", "", "filters"))
CMD(SettingsSaveDisplay, "settings.saveDisplay", QT_TRANSLATE_NOOP("Commands", "Save Display Settings"), "document-save", Plain,
    NOARGS)
CMD(ViewJobs, "view.jobs", QT_TRANSLATE_NOOP("Commands", "Show Job Queue"), "view-task", Plain,
    NOARGS)
CMD(FileFind, "file.find", QT_TRANSLATE_NOOP("Commands", "Find Files..."), "edit-find", Plain,
    ARGS("name", "", "", "text path", "*.log text=error path=D:\\Logs"))
CMD(ViewFileLog, "view.fileLog", QT_TRANSLATE_NOOP("Commands", "Log"), "view-history", Plain,
    NOARGS)
CMD(ViewOutput, "view.output", QT_TRANSLATE_NOOP("Commands", "Output Messages"), "utilities-terminal", Plain,
    NOARGS)

// ---- handlers in FileCommands.cpp
CMD(FileCopy, "file.copy", QT_TRANSLATE_NOOP("Commands", "Copy to Destination"), "edit-copy", Plain,
    NOARGS)
CMD(FileMove, "file.move", QT_TRANSLATE_NOOP("Commands", "Move to Destination"), "builtin:move", Plain,
    NOARGS)
CMD(FileDelete, "file.delete", QT_TRANSLATE_NOOP("Commands", "Move to Trash"), "edit-delete", Plain,
    ARGS("", "", "", "confirm", "confirm=false"))
CMD(FileDeletePermanent, "file.deletePermanent", QT_TRANSLATE_NOOP("Commands", "Delete Permanently"), "edit-delete-shred", Plain,
    ARGS("", "", "", "confirm", "confirm=false"))
CMD(FileBatchRename, "file.batchRename", QT_TRANSLATE_NOOP("Commands", "Batch Rename..."), "edit-rename", Plain,
    NOARGS)
CMD(EditCopyPath, "edit.copyPath", QT_TRANSLATE_NOOP("Commands", "Copy Path"), "edit-copy-path", Plain,
    NOARGS)
CMD(EditCopyFiles, "edit.copyFiles", QT_TRANSLATE_NOOP("Commands", "Copy Files"), "edit-copy", Plain,
    NOARGS)
CMD(EditCutFiles, "edit.cutFiles", QT_TRANSLATE_NOOP("Commands", "Cut Files"), "edit-cut", Plain,
    NOARGS)
CMD(EditPaste, "edit.paste", QT_TRANSLATE_NOOP("Commands", "Paste Files"), "edit-paste", Plain,
    ARGS("dir", "", "", "", "D:\\Inbox"))
CMD(EditPasteAsFile, "edit.pasteAsFile", QT_TRANSLATE_NOOP("Commands", "Paste Clipboard as File"), "edit-paste-as-file", Plain,
    ARGS("dir", "", "", "format name", "FORMAT=jpg NAME=Screenshot"))
CMD(FileGetFolderSize, "file.getFolderSize", QT_TRANSLATE_NOOP("Commands", "Get Folder Size"), "drive-harddisk", Plain,
    ARGS("path", "", "", "", "D:\\Projects"))
CMD(FileRename, "file.rename", QT_TRANSLATE_NOOP("Commands", "Rename..."), "edit-rename", Plain,
    NOARGS)

// ---- handlers in InternalCommands.cpp
CMD(BeyondCompare, "$BC", QT_TRANSLATE_NOOP("Commands", "Compare with Beyond Compare"), "document-compare", Plain,
    NOARGS)
CMD(FileCompareFolders, "file.compareFolders", QT_TRANSLATE_NOOP("Commands", "Compare Folders..."), "document-compare", Plain,
    ARGS("", "", "", "left right", "LEFT=D:\\Photos RIGHT=E:\\Backup\\Photos"))
CMD(CLI, "CLI", QT_TRANSLATE_NOOP("Commands", "Command Line..."), "utilities-terminal", Plain,
    NOARGS)
CMD(Clipboard, "Clipboard", QT_TRANSLATE_NOOP("Commands", "Clipboard"), "edit-paste", Plain,
    ARGS("", "", "copy cut paste copynames", "copynames set to format name", "COPYNAMES=nopaths"))
CMD(Close, "Close", QT_TRANSLATE_NOOP("Commands", "Close"), "window-close", Plain,
    NOARGS)
CMD(ContextMenu, "ContextMenu", QT_TRANSLATE_NOOP("Commands", "Context Menu"), "", Plain,
    NOARGS)
CMD(Copy, "Copy", QT_TRANSLATE_NOOP("Commands", "Copy"), "edit-copy", Plain,
    ARGS("to", "", "here move", "file", "D:\\Backup MOVE"))
CMD(CreateFolder, "CreateFolder", QT_TRANSLATE_NOOP("Commands", "Create Folder"), "folder-new", Plain,
    ARGS("name", "", "readauto go", "", "Photos\\2026"))
CMD(Delete, "Delete", QT_TRANSLATE_NOOP("Commands", "Delete"), "edit-delete", Plain,
    NOARGS)
CMD(Favorites, "Favorites", QT_TRANSLATE_NOOP("Commands", "Favorites"), "bookmarks", Plain,
    ARGS("name", "", "add", "", ""))
CMD(FileType, "FileType", QT_TRANSLATE_NOOP("Commands", "File Types..."), "preferences-desktop", Plain,
    NOARGS)
CMD(Find, "Find", QT_TRANSLATE_NOOP("Commands", "Find Files..."), "edit-find", Plain,
    NOARGS)
CMD(GetSizes, "GetSizes", QT_TRANSLATE_NOOP("Commands", "Get Sizes"), "drive-harddisk", Plain,
    ARGS("path", "", "", "", "D:\\Projects"))
CMD(Go, "Go", QT_TRANSLATE_NOOP("Commands", "Go"), "go-jump", Plain,
    ARGS("path", "", "up back forward root home newtab newwindow openindest", "to", "D:\\Projects NEWTAB"))
CMD(Help, "Help", QT_TRANSLATE_NOOP("Commands", "Help"), "help-contents", Plain,
    NOARGS)
CMD(Image, "Image", QT_TRANSLATE_NOOP("Commands", "Image"), "image-x-generic", Plain,
    NOARGS)
CMD(Join, "Join", QT_TRANSLATE_NOOP("Commands", "Join Files"), "", Plain,
    NOARGS)
CMD(Split, "Split", QT_TRANSLATE_NOOP("Commands", "Split File"), "", Plain,
    NOARGS)
CMD(Play, "Play", QT_TRANSLATE_NOOP("Commands", "Play"), "media-playback-start", Plain,
    NOARGS)
CMD(Prefs, "Prefs", QT_TRANSLATE_NOOP("Commands", "Preferences"), "preferences-system", Plain,
    ARGS("page", "", "", "pagename", "filters"))
CMD(Print, "Print", QT_TRANSLATE_NOOP("Commands", "Print"), "document-print", Plain,
    NOARGS)
CMD(Properties, "Properties", QT_TRANSLATE_NOOP("Commands", "Properties"), "document-properties", Plain,
    NOARGS)
CMD(Recent, "Recent", QT_TRANSLATE_NOOP("Commands", "Recent Folders"), "document-open-recent", Plain,
    NOARGS)
CMD(Rename, "Rename", QT_TRANSLATE_NOOP("Commands", "Rename"), "edit-rename", Plain,
    NOARGS)
CMD(Select, "Select", QT_TRANSLATE_NOOP("Commands", "Select"), "edit-select-all", Plain,
    ARGS("pattern", "", "none invert filesonly dirsonly all deselect", "", "*.jpg"))
CMD(Set, "Set", QT_TRANSLATE_NOOP("Commands", "Set"), "configure", Plain,
    NOARGS)
CMD(SetAttr, "SetAttr", QT_TRANSLATE_NOOP("Commands", "Set Attributes..."), "document-properties", Plain,
    NOARGS)
CMD(Show, "Show", QT_TRANSLATE_NOOP("Commands", "Show Pictures"), "image-x-generic", Plain,
    NOARGS)
CMD(Toolbar, "Toolbar", QT_TRANSLATE_NOOP("Commands", "Toolbar"), "configure-toolbars", Plain,
    ARGS("name", "", "open close", "", ""))
CMD(Undo, "Undo", QT_TRANSLATE_NOOP("Commands", "Undo"), "edit-undo", Plain,
    NOARGS)
CMD(SettingsSwitchSet, "settings.switchSet", QT_TRANSLATE_NOOP("Commands", "Switch Settings Set"), "document-swap", Plain,
    NOARGS)
CMD(AppAdminMode, "app.adminMode", QT_TRANSLATE_NOOP("Commands", "Administrator Mode"), "security-high", Plain,
    ARGS("minutes", "", "", "", "15"))
CMD(HelpAbout, "help.about", QT_TRANSLATE_NOOP("Commands", "About Directory Maestro..."), "help-about", Plain,
    NOARGS)
CMD(SettingsSets, "settings.sets", QT_TRANSLATE_NOOP("Commands", "Settings Sets..."), "document-swap", Plain,
    NOARGS)
CMD(SettingsResetAll, "settings.resetAll", QT_TRANSLATE_NOOP("Commands", "Reset Configuration..."), "edit-clear", Plain,
    ARGS("", "", "", "parts", "PARTS=layout"))
CMD(SettingsRestoreBackup, "settings.restoreBackup", QT_TRANSLATE_NOOP("Commands", "Restore Configuration..."), "document-open", Plain,
    ARGS("file", "", "", "", "C:\\Users\\me\\Documents\\DirectoryMaestro-settings-2026-12-29.zip"))
CMD(EditUndo, "edit.undo", QT_TRANSLATE_NOOP("Commands", "Undo File Action"), "edit-undo", Plain,
    NOARGS)
CMD(EditUndoHistory, "edit.undoHistory", QT_TRANSLATE_NOOP("Commands", "Undo History..."), "view-history", Plain,
    NOARGS)

// ---- handlers in CommandRegistry.cpp
CMD(ItemOpenInNewTab, "item.openInNewTab", QT_TRANSLATE_NOOP("Commands", "Open in New Tab"), "tab-new", Plain,
    NOARGS)
CMD(ItemOpenInNewWindow, "item.openInNewWindow", QT_TRANSLATE_NOOP("Commands", "Open in New Window"), "window-new", Plain,
    NOARGS)
CMD(ItemOpenInDest, "item.openInDest", QT_TRANSLATE_NOOP("Commands", "Open in Destination"), "go-jump", Plain,
    NOARGS)
CMD(ViewDetails, "view.details", QT_TRANSLATE_NOOP("Commands", "Details"), "view-list-details", Checkable,
    NOARGS)
CMD(ViewList, "view.list", QT_TRANSLATE_NOOP("Commands", "List"), "view-list-text", Checkable,
    NOARGS)
CMD(ViewSmallIcons, "view.smallIcons", QT_TRANSLATE_NOOP("Commands", "Small Icons"), "view-list-icons", Checkable,
    NOARGS)
CMD(ViewThumbnails, "view.thumbnails", QT_TRANSLATE_NOOP("Commands", "Thumbnails"), "view-preview", Checkable,
    NOARGS)

// ---- handlers in Layouts.cpp
CMD(WindowSaveLayout, "window.saveLayout", QT_TRANSLATE_NOOP("Commands", "Save Layout..."), "document-save-as", Plain,
    NOARGS)
CMD(WindowLoadLayout, "window.loadLayout", QT_TRANSLATE_NOOP("Commands", "Load Layout"), "document-open", Plain,
    NOARGS)
CMD(WindowLayouts, "window.layouts", QT_TRANSLATE_NOOP("Commands", "Layouts..."), "view-list-details", Plain,
    NOARGS)

// ---- handlers in Scripting.cpp
CMD(ScriptRun, "script.run", QT_TRANSLATE_NOOP("Commands", "Run Script..."), "system-run", Plain,
    NOARGS)
CMD(ScriptStop, "script.stop", QT_TRANSLATE_NOOP("Commands", "Stop Scripts"), "process-stop", Plain,
    NOARGS)
CMD(SettingsReloadScripts, "settings.reloadScripts", QT_TRANSLATE_NOOP("Commands", "Reload Scripts"), "view-refresh", Plain,
    NOARGS)
CMD(SettingsOpenScripts, "settings.openScripts", QT_TRANSLATE_NOOP("Commands", "Open Scripts Folder..."), "folder-open", Plain,
    NOARGS)

// ---- handlers in SftpUi.cpp
CMD(NavConnect, "nav.connect", QT_TRANSLATE_NOOP("Commands", "Connect to Server..."), "network-server", Plain,
    NOARGS)
CMD(NavServerBookmarks, "nav.serverBookmarks", QT_TRANSLATE_NOOP("Commands", "SFTP Bookmarks"), "folder-remote", Plain,
    NOARGS)
CMD(NavDisconnect, "nav.disconnect", QT_TRANSLATE_NOOP("Commands", "Disconnect"), "network-disconnect", Plain,
    ARGS("path", "", "", "", "sftp://user@server"))
