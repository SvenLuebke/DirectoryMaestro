// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <string>

// Windows: the icon Explorer shows for one file (an .exe's own icon, a shortcut's target icon, ...).
// Plain C++ without Qt so it can be called on worker threads; each thread initialises COM itself.
// Returns an HICON (free it with destroy()) or nullptr. Only built on Windows.
namespace ShellIcon {
void* load(const std::wstring& path, bool large);
void destroy(void* icon);
// The shell's thumbnail (photos, videos, PDFs, ...) at about `size` pixels, as an HBITMAP (free it
// with destroyBitmap()); nullptr when the file has none (then its icon is shown instead).
void* thumbnail(const std::wstring& path, int size);
void destroyBitmap(void* bitmap);
}
