// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ShellIcon.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

namespace ShellIcon {

void* load(const std::wstring& path, bool large)
{
    // SHGetFileInfo needs COM on the calling thread (shell extensions, icon handlers).
    thread_local const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    (void)com;
    SHFILEINFOW sfi{};
    const UINT flags = SHGFI_ICON | (large ? SHGFI_LARGEICON : SHGFI_SMALLICON);
    if (!SHGetFileInfoW(path.c_str(), 0, &sfi, sizeof(sfi), flags)) return nullptr;
    return sfi.hIcon;
}

void* thumbnail(const std::wstring& path, int size)
{
    thread_local const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    (void)com;
    IShellItemImageFactory* factory = nullptr;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) || !factory) return nullptr;
    HBITMAP bmp = nullptr;
    // THUMBNAILONLY: files without a real preview fail here and keep their normal icon
    const HRESULT hr = factory->GetImage(SIZE{size, size}, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &bmp);
    factory->Release();
    return SUCCEEDED(hr) ? bmp : nullptr;
}

void destroyBitmap(void* bitmap)
{
    if (bitmap) DeleteObject(static_cast<HBITMAP>(bitmap));
}

void destroy(void* icon)
{
    if (icon) DestroyIcon(static_cast<HICON>(icon));
}

}
