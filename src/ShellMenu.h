// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <string>
#include <vector>

// Native Windows Explorer context menu (IContextMenu). Plain C++ with no Qt, so the Windows part
// stays in one small file. Both functions show the menu at the mouse cursor, run the chosen
// entry and return true if a menu was shown. On other systems they do nothing and return false.
namespace ShellMenu {

// Directory Maestro's own entries in the Explorer menu (Customize Toolbars > Context Menus)
struct Extra
{
    std::wstring text;              // empty with id 0 and no sub-entries: a separator
    int id = 0;                     // > 0: reported back in Extras::chosen when picked
    bool enabled = true;
    bool checked = false;
    void* bitmap = nullptr;         // HBITMAP (32-bit with alpha) or null; ShellMenu frees it
    std::vector<Extra> sub;         // a submenu
};
struct Extras
{
    std::vector<Extra> items;
    bool top = true;                // above Explorer's entries (else below)
    int chosen = 0;                 // out: the id of the picked entry, 0 = none of ours
};

// Menu for files/folders that are all in the same folder. `window` is the HWND of the window.
bool showForItems(void* window, const std::vector<std::wstring>& paths, bool extended, Extras* extras = nullptr);

// Menu of a folder's background (New, Paste, Properties, ...), like right-clicking empty space in Explorer.
bool showForFolder(void* window, const std::wstring& folder, bool extended, Extras* extras = nullptr);

}
