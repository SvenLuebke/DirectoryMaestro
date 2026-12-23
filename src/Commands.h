// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#pragma once
#include <QVariantMap>

class Window;

// What CommandList.h makes: for every command its id as Cmd::Name and its action as CmdRun::Name.
// The registry reads the same list for names, icons and arguments (CommandRegistry::registerBuiltins).

#define NOARGS
#define ARGS(main, rest, switches, keys, example)

// The ids, for code that names a command: l->runCommand(Cmd::NavGoto, ...), a.command == Cmd::NavUp
namespace Cmd {
#define CMD(name, id, text, icon, flags, args) inline constexpr char name[] = id;
#include "CommandList.h"
#undef CMD
}

// The actions: each one is written in the file that suits it (CommandList.h names the file)
namespace CmdRun {
using Args = const QVariantMap&;
#define CMD(name, id, text, icon, flags, args) void name(Window* l, Args a);
#include "CommandList.h"
#undef CMD
}

#undef NOARGS
#undef ARGS

namespace CommandFlags {
enum : int { Plain = 0, Checkable = 1 };
}
