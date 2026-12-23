// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
// Windows only, no Qt: a file drag with a data object of our own (WinDragNative.cpp).
//
// Qt's own Windows drag empties its data object as soon as DoDragDrop returns. Targets that read the
// dropped files afterwards - some file managers do their drops asynchronously - then get nothing and nothing
// happens. This data object keeps its CF_HDROP until the last target lets go of it, supports
// IDataObjectAsyncCapability, stores what targets and the shell put into it (drop descriptions,
// "Performed DropEffect", the drag image) and shows the picture through the shell's drag image helper.
#include <string>
#include <vector>

struct WinDragImage {
    int width = 0, height = 0;
    const unsigned char* bgraPremultiplied = nullptr;   // width * height * 4 bytes, top row first
    int hotX = 0, hotY = 0;
};

struct WinDragResult {
    bool dropped = false;        // false: cancelled, or nobody took it
    unsigned effect = 0;         // DROPEFFECT_COPY / MOVE / LINK the target reported
    bool onOwnWindow = false;    // dropped on a window of this process
};

// paths: absolute local paths (either slash); allowedEffects: DROPEFFECT_* mask; image may be null.
// rightButton: dragged with the right button (it drops when that one is let go; the target may ask).
WinDragResult winDragFiles(const std::vector<std::wstring>& paths, unsigned allowedEffects, const WinDragImage* image,
                           bool rightButton = false);
