# Licences

## Directory Maestro

Copyright (C) 2026 Sven Lübke

Directory Maestro is free software: you can redistribute it and/or modify it under the terms of the
GNU General Public License, version 3 only (GPL-3.0-only), as published by the Free Software Foundation.
The full text is in the file `LICENSE`.

Directory Maestro is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even
the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public
License for more details.

**Additional permission (GPL-3.0 section 7):** As a special exception, the copyright holder gives permission
to combine Directory Maestro with the UnRAR library (`unrar.dll`, `UnRAR64.dll`, `libunrar.so`) by
Alexander Roshal, which is distributed under its own licence, and to convey the resulting work. You must
obey the GPL-3.0 in all respects for all of the code used other than the UnRAR library. If you modify
Directory Maestro, you may extend this exception to your version, but you are not obliged to do so.

## Software that comes with Directory Maestro

The downloads (Windows zip, macOS app) contain the following libraries, each under its own licence. They
are separate libraries, loaded at run time; you may replace them with other builds of the same version.
The licence texts are in the folder `licenses` (the GPL-3.0 in `LICENSE`). The Linux package uses the
libraries of the system instead.

| Software | Licence | Licence text | Source code |
|---|---|---|---|
| Qt 6 (Core, Gui, Widgets, Network, Qml, Svg, image format plugins), The Qt Company Ltd. and other contributors | LGPL-3.0-only | `licenses/LGPL-3.0-only.txt` | <https://download.qt.io/archive/qt/> (the version is shown in Help > About) |
| libssh, the libssh team | LGPL-2.1-or-later | `licenses/LGPL-2.1-or-later.txt` | <https://www.libssh.org/files/> |
| OpenSSL 3 (libcrypto), The OpenSSL Project Authors | Apache-2.0 | `licenses/Apache-2.0.txt` | <https://github.com/openssl/openssl> |
| zlib, Jean-loup Gailly and Mark Adler | Zlib | `licenses/Zlib.txt` | <https://zlib.net/> |
| 7-Zip (`7z.dll`; Directory Maestro is also compiled against its headers), Igor Pavlov | LGPL-2.1-or-later, parts BSD-3-Clause / BSD-2-Clause / public domain, with the unRAR licence restriction | `licenses/7-Zip.txt` | <https://github.com/ip7z/7zip>, <https://www.7-zip.org/> |

Qt contains code of other projects under permissive licences, among them zlib, libpng, libjpeg, libtiff,
libwebp, FreeType, HarfBuzz, PCRE2, double-conversion, md4c and the Unicode character data. Their copyright
notices and licences are listed at <https://doc.qt.io/qt-6/licenses-used-in-qt.html>.

## Not included

- **UnRAR** (RAR archives): not part of the downloads. Directory Maestro uses it when it is installed on
  the computer; it is freeware under its own licence by Alexander Roshal (see the additional permission
  above).
- **Test data:** `tests/data/rar` contains files of the rarfile project (ISC licence, see
  `tests/data/rar/LICENSE-rarfile.txt`); they are used only by the tests.
