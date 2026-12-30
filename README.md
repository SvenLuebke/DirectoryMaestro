<p align="center">
  <img src="images/directorymaestro-conductor.svg" alt="Directory Maestro" width="560">
</p>

<h1 align="center">Directory Maestro</h1>

<p align="center">
  A multi-window, highly configurable file manager for <b>Linux</b> and <b>Windows</b>.
</p>

<p align="center">
  <img alt="Version" src="https://img.shields.io/github/v/tag/SvenLuebke/DirectoryMaestro?label=version&sort=semver&color=orange">
  <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B-17-blue">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6-41cd52">
  <img alt="Platforms" src="https://img.shields.io/badge/platform-Linux%20%7C%20Windows-lightgrey">
  <a href="LICENSE"><img alt="License: GPL-3.0-only" src="https://img.shields.io/badge/license-GPL--3.0--only-blue"></a>
</p>

<p align="center">
  <a href="images/screenshots/screenshot_maestro.png">
    <img src="images/screenshots/screenshot_maestro.png" alt="Directory Maestro on Windows: folder tree, thumbnails and a file list side by side, and the preview pane with syntax highlighting" width="100%">
  </a>
  <br>
  <sub>Folder tree, two panes (thumbnails and details), and the preview pane with syntax highlighting and find</sub>
</p>

---

# WARNING: Before using this program, please keep in mind, that
- everything can change
- everything can be deleted
- everything can explode
- everything can be broken
- everything is in alpha state
- issues will be fixed when time permits
- improvements will be made when time permits
- everything is at your own risk
<br><br>

## Contents

- [Features](#features)
- [Requirements](#requirements)
- [Build on Linux](#build-on-linux)
- [Debian package (.deb)](#debian-package-deb)
- [Build on Windows](#build-on-windows)
- [Build on macOS (Apple Silicon)](#build-on-macos-apple-silicon)
- [Platform notes](#platform-notes)
- [License](#license)

---

## Features

| Feature | Description |
|---|---|
| 🪟 **Multi-window** | Every window is independent. The window clicked last is **SOURCE**, the one clicked before it is **DEST**. |
| ↔️ **Dual pane** | Optional left and right sides per window, each with its own tabs and status bar |
| 🧰 **Configurable toolbars** | Every bar, the menu bar included, is a movable toolbar built from JSON and edited with *Customize Toolbars* |
| ⌨️ **Commands everywhere** | Named commands and one-line *Internal Commands* for buttons, keys, mouse buttons and file types |
| 📦 **Archives as folders** | zip, 7z, rar, tar.gz, iso, … open like read-only folders (7-Zip / UnRAR, loaded at run time) |
| 🌐 **Remote folders** | SFTP over SSH, with bookmarks and passwords kept in the system credential store |
| 🔍 **Find files** | Name and content search with wildcards or regular expressions; the results open in a tab |
| 🔀 **Compare folders** | What differs between two folders, and copying new and newer files across in either direction |
| 👁️ **Preview pane** | Pictures, text with syntax highlighting, hex dump, and in-place text editing |
| 📜 **Scripting** | JavaScript commands (QJSEngine) with a `window` API and console output ([overview](docs/Scripting.md)) |
| ↩️ **Undo** | Rename, new folder, copy, move and delete to trash can be undone |
| 🗂️ **Layouts & settings sets** | Save complete window layouts and switch between named settings sets |
| 🌍 **Translations** | Every text can be translated; German is included |

---

## Requirements

| | Linux | Windows |
|---|---|---|
| **Compiler** | GCC / Clang with C++17 | MSVC 2019/2022 or MinGW |
| **Qt** | Qt 6 (`qt6-base-dev`) | Qt 6.4+ |
| **CMake** | with Ninja | 3.21+ with Ninja |
| **Scripting** *(optional)* | `qt6-declarative-dev` | Qt Qml module |
| **Remote folders** *(optional)* | `libssh-dev` | `libssh` via vcpkg |
| **Archives** *(optional, run time)* | `7zip`, `7zip-rar`, `libunrar5t64` | 7-Zip (`7z.dll`), `UnRAR64.dll` |
| **Translations** *(optional)* | `qt6-tools-dev` | Qt LinguistTools |

---

## Build on Linux

Install the dependencies (Debian/Ubuntu):

```bash
sudo apt install cmake ninja-build qt6-base-dev     # required
sudo apt install qt6-declarative-dev libssh-dev     # optional: scripting, remote folders (SFTP)
sudo apt install 7zip 7zip-rar libunrar5t64         # optional at run time: archives as folders
sudo apt install qt6-tools-dev                      # optional: build translations from the .ts files
```

Build, test and run:

```bash
cmake -S . -B build -G Ninja && cmake --build build
ctest --test-dir build --output-on-failure
./build/DirectoryMaestro [start-folder]
```

---

## Debian package (.deb)

Works on **Debian 13 / Ubuntu 24.04** or newer, also in **WSL**.

```bash
packaging/build-deb.sh --deps --install     # install build packages (sudo), build, package, install
packaging/build-deb.sh                      # again later: build and package only
```

| | |
|---|---|
| **Output** | `packages/directorymaestro_<version>_amd64.deb` |
| **Build folder** | `~/.cache/directorymaestro-deb` |
| **Installs** | `/usr/bin/DirectoryMaestro` (and `directorymaestro`), a menu entry and the icon |
| **Depends** | Taken from the linked libraries (Qt 6, libssh) |
| **Recommends** | `7zip` (archives), `qt6-svg-plugins` (SVG button icons) |
| **RAR support** | Needs `libunrar5t64` from *non-free* |

To remove it:

```bash
sudo apt remove directorymaestro
```

---

## Build on Windows

> **Requires:** Qt 6.4+ with MSVC 2019/2022 or MinGW, CMake 3.21+.
> Use an **"x64 Native Tools"** prompt for MSVC, or open the folder in Qt Creator / Visual Studio.

```bat
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.x.y/msvc2019_64
cmake --build build
ctest --test-dir build --output-on-failure
C:/Qt/6.x.y/msvc2019_64/bin/windeployqt build/DirectoryMaestro.exe
```

`windeployqt` copies the Qt DLLs next to the executable.

### Icons

`windeployqt` leaves out the SVG support because the program does not link Qt Svg itself. Copy these
next to `DirectoryMaestro.exe` yourself:

| Icon format | Needs |
|---|---|
| `.svg` | `Qt6Svg.dll` and `iconengines/qsvgicon.dll` |
| `.jpg` / `.gif` / `.webp` | `imageformats/` |

### Remote folders (SFTP)

Remote folders need **libssh**:

```bat
vcpkg install libssh:x64-windows
```

Then add the toolchain file to the first `cmake` line:

```bat
-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
```

Copy `ssh.dll` and its crypto DLLs next to `DirectoryMaestro.exe`. Include `libcrypto-3-x64.dll` (OpenSSL 3.5 or newer):
without it Windows may load an older one from another program on PATH, which cannot do the ML-KEM key exchange.
CMake prints either `remote folders (SFTP) enabled` or `building without remote folders`. The build works in both cases.

### Archives as folders

On the first configure, CMake downloads the **7-Zip 26.06** source from the 7-Zip GitHub release.
Only its headers are used; nothing from it is built on Windows.

| CMake option | Effect |
|---|---|
| `-DDIRMAESTRO_7ZIP_SOURCE=<folder>` | For offline builds: use an unpacked `7z2606-src.tar.xz` (or any 7-Zip 23+ source) |
| `-DDIRMAESTRO_7ZIP_DOWNLOAD=OFF` | Skip the download; archives are then read only through UnRAR |

At run time Directory Maestro loads these libraries. You need no import libraries and no SDK.

| Library | Where it is found |
|---|---|
| `7z.dll` | The installed 7-Zip (registry / Program Files) |
| `UnRAR64.dll` ([rarlab.com](https://www.rarlab.com)) | Next to `DirectoryMaestro.exe`, or `Program Files/UnrarDLL/x64` |

---

## Build on macOS (Apple Silicon)

Install Xcode Command Line Tools and the arm64 dependencies:

```bash
brew install cmake ninja qt libssh
```

Configure and build an arm64 application bundle:

```bash
cmake -S . -B build-macos-arm64 -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt \
  -Dlibssh_DIR=/opt/homebrew/opt/libssh/lib/cmake/libssh \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DDIRMAESTRO_BUILD_TESTS=OFF
cmake --build build-macos-arm64 --parallel
```

The result is `build-macos-arm64/DirectoryMaestro.app`.

To create a DMG:

```bash
cd build-macos-arm64
cpack -G DragNDrop
```

SFTP passwords use the macOS Keychain. Qt, libssh and its runtime dependencies are deployed into
the application bundle.

---

## Platform notes

Platform differences are kept in `src/Platform.cpp`, `MountWatcher.cpp` and `ShellMenu_win.cpp`.
Everything else is portable Qt + `std::filesystem`, and no other file uses POSIX headers.

| Topic | Linux | Windows |
|---|---|---|
| **Attr column** | `rwx` permissions | `a` / `r` / `h` / `s` (archive, read-only, hidden, system) |
| **Drive list** | Mounted volumes, event driven | Background scan (see below) |
| **Network drives** | NFS, SMB/CIFS, SSHFS, rclone, WebDAV and similar mounts | Mapped network drives (`GetDriveType`, `WNetGetConnection`) |
| **Removable drives** | `/media` and `/run/media` mounts, kernel-removable disks | Reported by Windows |
| **Drive icons** | Icon theme | Explorer icons |
| **Symbolic links** | Supported | Need developer mode or admin rights to be created; otherwise copying a link reports an error. `.lnk` shortcuts are copied as ordinary files. |
| **Icon theme** | System icon theme | None: buttons use the style's built-in icons where one exists, otherwise text |

### Drives on Windows

The scan runs in a background thread and starts with the program:

1. **Local disks** show at once, because their letters and types need no disk access.
2. **Removable drives** that hold a medium and **reachable network drives** appear when they answer.
3. Windows reports drives that are plugged in or removed (`WM_DEVICECHANGE`). A check every **5 s** catches any it misses.

### Drive toolbars

Network drives are kept apart from local drives. Each kind has its own bar, button style and icon size,
and you can show or hide each bar separately. Either item can also go into any other bar.

| Bar | Toolbar item | Contents |
|---|---|---|
| **Drives** | `{"type": "drives"}` | Local and removable drives. Add `"removable": false` to leave out USB sticks, card readers and discs. |
| **Network Drives** | `{"type": "networkDrives"}` (*+ Network Drives* in *Customize Toolbars*) | Mapped network drives |

On Windows the tooltip shows the share, for example `Z:\  (network drive: \\nas\media)`.
A bar that holds only drive buttons hides while there are no drives to show.

### Platform-specific toolbar items

Toolbar items can be limited to one platform:

```json
{ "platform": "windows" }
```

Values: `"windows"`, `"linux"`, `"macos"` or `"unix"`.

---

## License

Copyright (C) 2026 Sven Lübke

Directory Maestro is free software, licensed under the **GNU General Public License, version 3 only**
(GPL-3.0-only); see [`LICENSE`](LICENSE). It comes with **no warranty**. As an additional permission, it may
be combined with the UnRAR library, which has a licence of its own.

The downloads contain libraries of other projects (Qt, libssh, OpenSSL, zlib, 7-Zip) under their own licences
(LGPL, Apache-2.0, zlib). [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md) lists them, with the additional
permission in full; the licence texts are in [`licenses/`](licenses/). In the program: *Help > About >
Licences*.
