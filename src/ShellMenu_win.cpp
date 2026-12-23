// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
// Windows Explorer context menu. Only compiled on Windows (see CMakeLists.txt).
#include "ShellMenu.h"

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>   // SEE_MASK_* behind CMIC_MASK_*, excluded by WIN32_LEAN_AND_MEAN
#include <shlobj.h>
#include <shobjidl.h>

#ifdef _MSC_VER
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "uuid.lib")
#endif

namespace {

constexpr UINT kFirstId = 1, kLastId = 0x7FFF;   // Explorer's entries
constexpr UINT kExtraBase = 0x8000;              // ours: kExtraBase + Extra::id (menu ids are 16 bit)
constexpr UINT_PTR kSubclassId = 0x514C5354;   // 'QLST'

// Directory Maestro's entries into `menu` at `pos` (-1 = the end); returns the position after them
int insertExtras(HMENU menu, int pos, const std::vector<ShellMenu::Extra>& items)
{
    for (const ShellMenu::Extra& e : items) {
        MENUITEMINFOW mi = {};
        mi.cbSize = sizeof(mi);
        const bool separator = e.text.empty() && e.id == 0 && e.sub.empty();
        if (separator) {
            mi.fMask = MIIM_FTYPE;
            mi.fType = MFT_SEPARATOR;
        } else {
            mi.fMask = MIIM_STRING | MIIM_STATE | MIIM_ID;
            mi.dwTypeData = const_cast<wchar_t*>(e.text.c_str());
            mi.fState = (e.enabled ? MFS_ENABLED : MFS_DISABLED) | (e.checked ? MFS_CHECKED : 0);
            mi.wID = e.id > 0 ? kExtraBase + static_cast<UINT>(e.id) : 0;
            if (e.bitmap) { mi.fMask |= MIIM_BITMAP; mi.hbmpItem = static_cast<HBITMAP>(e.bitmap); }
            if (!e.sub.empty()) {
                HMENU sub = CreatePopupMenu();   // destroyed with `menu`
                insertExtras(sub, -1, e.sub);
                mi.fMask |= MIIM_SUBMENU;
                mi.hSubMenu = sub;
            }
        }
        InsertMenuItemW(menu, pos < 0 ? GetMenuItemCount(menu) : pos, TRUE, &mi);
        if (pos >= 0) ++pos;
    }
    return pos;
}

void addExtras(HMENU menu, const ShellMenu::Extras* extras)
{
    if (!extras || extras->items.empty()) return;
    MENUITEMINFOW sep = {};
    sep.cbSize = sizeof(sep);
    sep.fMask = MIIM_FTYPE;
    sep.fType = MFT_SEPARATOR;
    if (extras->top) {
        const int after = insertExtras(menu, 0, extras->items);
        if (GetMenuItemCount(menu) > after) InsertMenuItemW(menu, after, TRUE, &sep);
    } else {
        if (GetMenuItemCount(menu) > 0) InsertMenuItemW(menu, GetMenuItemCount(menu), TRUE, &sep);
        insertExtras(menu, -1, extras->items);
    }
}

// "Send to", "Open with" and "New" fill their submenus only when the owner window forwards
// these messages to IContextMenu2/3 while the menu is open.
LRESULT CALLBACK forwardMenuMessages(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data)
{
    auto* cm = reinterpret_cast<IContextMenu*>(data);
    switch (msg) {
    case WM_INITMENUPOPUP: case WM_DRAWITEM: case WM_MEASUREITEM: case WM_MENUCHAR: {
        IContextMenu3* cm3 = nullptr;
        if (SUCCEEDED(cm->QueryInterface(IID_IContextMenu3, reinterpret_cast<void**>(&cm3)))) {
            LRESULT result = 0;
            const HRESULT hr = cm3->HandleMenuMsg2(msg, wp, lp, &result);
            cm3->Release();
            if (SUCCEEDED(hr)) return result;
        } else {
            IContextMenu2* cm2 = nullptr;
            if (SUCCEEDED(cm->QueryInterface(IID_IContextMenu2, reinterpret_cast<void**>(&cm2)))) {
                const HRESULT hr = cm2->HandleMenuMsg(msg, wp, lp);
                cm2->Release();
                if (SUCCEEDED(hr)) return msg == WM_MENUCHAR ? 0 : TRUE;
            }
        }
        break;
    }
    default:
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

/// Shows `cm` at the cursor and runs the chosen entry (or tells the caller which of Directory Maestro's own
/// `extras` was chosen). `folder` is given to the entry as its working directory: commands registered in the
/// registry with "%V" (for the background of a folder: "Open Git Bash here", "Open PowerShell window here",
/// "Open in Terminal") take the folder from there; without it they fail with "no application is associated".
/// Returns whether the menu was shown.
bool trackAndInvoke(HWND hwnd, IContextMenu* cm, bool extended, ShellMenu::Extras* extras, const std::wstring& folder)
{
    HMENU menu = CreatePopupMenu();
    if (!menu) return false;
    UINT flags = CMF_NORMAL | CMF_CANRENAME;
    if (extended) flags |= CMF_EXTENDEDVERBS;   // Shift+right-click: "Copy as path", "Open PowerShell here", ...
    bool shown = false;
    if (SUCCEEDED(cm->QueryContextMenu(menu, 0, kFirstId, kLastId, flags))) {
        addExtras(menu, extras);
        POINT pt;
        GetCursorPos(&pt);   // physical pixels, so high-DPI scaling needs no conversion
        SetWindowSubclass(hwnd, forwardMenuMessages, kSubclassId, reinterpret_cast<DWORD_PTR>(cm));
        const int cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, hwnd, nullptr);
        RemoveWindowSubclass(hwnd, forwardMenuMessages, kSubclassId);
        shown = true;
        if (extras) extras->chosen = 0;
        if (cmd > static_cast<int>(kExtraBase)) {
            if (extras) extras->chosen = cmd - static_cast<int>(kExtraBase);   // one of ours: the caller runs it
        } else if (cmd >= static_cast<int>(kFirstId) && cmd <= static_cast<int>(kLastId)) {
            CMINVOKECOMMANDINFOEX info = {};
            info.cbSize = sizeof(info);
            info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
            if (GetKeyState(VK_CONTROL) < 0) info.fMask |= CMIC_MASK_CONTROL_DOWN;
            if (GetKeyState(VK_SHIFT) < 0) info.fMask |= CMIC_MASK_SHIFT_DOWN;
            info.hwnd = hwnd;
            info.lpVerb = MAKEINTRESOURCEA(cmd - kFirstId);
            info.lpVerbW = MAKEINTRESOURCEW(cmd - kFirstId);
            info.lpDirectoryW = folder.empty() ? nullptr : folder.c_str();
            info.nShow = SW_SHOWNORMAL;
            info.ptInvoke = pt;
            cm->InvokeCommand(reinterpret_cast<LPCMINVOKECOMMANDINFO>(&info));
        }
    }
    DestroyMenu(menu);
    return shown;
}

// The extras' icon bitmaps are ours to free, whatever happens to the menu
struct FreeBitmaps
{
    ShellMenu::Extras* extras;
    static void freeAll(std::vector<ShellMenu::Extra>& items)
    {
        for (ShellMenu::Extra& e : items) {
            if (e.bitmap) { DeleteObject(static_cast<HBITMAP>(e.bitmap)); e.bitmap = nullptr; }
            freeAll(e.sub);
        }
    }
    ~FreeBitmaps() { if (extras) freeAll(extras->items); }
};

/// The folder `path` is in, as a working directory: `C:\a\b.txt` gives `C:\a`, `C:\a` gives `C:\`
/// (a drive's root keeps its backslash). Used by showForItems.
std::wstring parentFolder(const std::wstring& path)
{
    std::wstring p = path;
    while (p.size() > 3 && (p.back() == L'\\' || p.back() == L'/')) p.pop_back();
    const size_t cut = p.find_last_of(L"\\/");
    if (cut == std::wstring::npos) return {};
    std::wstring dir = p.substr(0, cut);
    if (dir.size() == 2 && dir[1] == L':') dir += L'\\';
    return dir;
}

struct ComInit {   // Qt has usually initialised COM/OLE on the GUI thread already; that is fine
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ~ComInit() { if (SUCCEEDED(hr)) CoUninitialize(); }
};

} // namespace

namespace ShellMenu {

bool showForItems(void* window, const std::vector<std::wstring>& paths, bool extended, Extras* extras)
{
    FreeBitmaps freeLater{extras};
    if (extras) extras->chosen = 0;
    if (paths.empty()) return false;
    ComInit com;
    HWND hwnd = static_cast<HWND>(window);

    std::vector<PIDLIST_ABSOLUTE> pidls;
    bool ok = true;
    for (const std::wstring& p : paths) {
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(SHParseDisplayName(p.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl) { ok = false; break; }
        pidls.push_back(pidl);
    }
    bool shown = false;
    IShellFolder* parent = nullptr;
    PCUITEMID_CHILD first = nullptr;
    if (ok && SUCCEEDED(SHBindToParent(pidls[0], IID_IShellFolder, reinterpret_cast<void**>(&parent), &first))) {
        std::vector<PCUITEMID_CHILD> children;
        for (PIDLIST_ABSOLUTE pidl : pidls) children.push_back(ILFindLastID(pidl));   // caller passes one folder only
        IContextMenu* cm = nullptr;
        if (SUCCEEDED(parent->GetUIObjectOf(hwnd, static_cast<UINT>(children.size()), children.data(),
                                            IID_IContextMenu, nullptr, reinterpret_cast<void**>(&cm)))) {
            shown = trackAndInvoke(hwnd, cm, extended, extras, parentFolder(paths.front()));
            cm->Release();
        }
        parent->Release();
    }
    for (PIDLIST_ABSOLUTE pidl : pidls) CoTaskMemFree(pidl);
    return shown;
}

bool showForFolder(void* window, const std::wstring& folder, bool extended, Extras* extras)
{
    FreeBitmaps freeLater{extras};
    if (extras) extras->chosen = 0;
    ComInit com;
    HWND hwnd = static_cast<HWND>(window);
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(folder.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl) return false;
    bool shown = false;
    IShellFolder* desktop = nullptr;
    if (SUCCEEDED(SHGetDesktopFolder(&desktop))) {
        IShellFolder* sf = nullptr;
        if (ILIsEmpty(pidl)) { sf = desktop; sf->AddRef(); }
        else desktop->BindToObject(pidl, nullptr, IID_IShellFolder, reinterpret_cast<void**>(&sf));
        if (sf) {
            IContextMenu* cm = nullptr;
            if (SUCCEEDED(sf->CreateViewObject(hwnd, IID_IContextMenu, reinterpret_cast<void**>(&cm)))) {
                shown = trackAndInvoke(hwnd, cm, extended, extras, folder);
                cm->Release();
            }
            sf->Release();
        }
        desktop->Release();
    }
    CoTaskMemFree(pidl);
    return shown;
}

} // namespace ShellMenu
