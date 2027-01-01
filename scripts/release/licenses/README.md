# Licences

cerdr itself is under the MIT licence (`cerdr.txt`). This package also contains:

| What | Licence | Source |
|---|---|---|
| Qt (`runtime/`: everything named Qt6, the plugins and the QML modules) | LGPL-3.0 (`LGPL-3.txt`, `GPL-3.txt`) | https://download.qt.io/official_releases/qt/ — unmodified official binaries; the version is in the name of the files in `runtime/lib` or shown by `strings runtime/lib/libQt6Core.so.6 \| grep "^Qt 6"` |
| Qt WebEngine, which contains Chromium | LGPL-3.0, LGPL-2.1 (`LGPL-2.1.txt`) and the other licences of Chromium's parts, listed at https://doc.qt.io/qt-6/qtwebengine-licensing.html | as above |
| Qt PDF, which contains PDFium | LGPL-3.0, BSD-3-Clause, Apache-2.0 | as above |
| libwebp (in the Qt plugin `libqwebp.so`) | BSD-3-Clause | https://chromium.googlesource.com/webm/libwebp |
| ICU (`libicu*`) | Unicode-3.0 | https://github.com/unicode-org/icu |
| libghostty-vt (in `cerdr-server`) | MIT (`libghostty-vt.txt`) | https://github.com/ghostty-org/ghostty |
| nlohmann/json | MIT (`nlohmann-json.txt`) | https://github.com/nlohmann/json |
| markdown-it, DOMPurify, highlight.js, Mermaid (in `cerdr-window`) | see `markdown-it.txt`, `dompurify.txt`, `highlight.txt`, `mermaid.txt` | https://www.npmjs.com |
| Brotli, Zstandard | MIT, BSD-3-Clause | https://github.com/google/brotli, https://github.com/facebook/zstd |
| libuv | MIT | https://github.com/libuv/libuv |
| libxcb, libxkbcommon and the X11 libraries in `runtime/lib` | MIT/X11 | https://gitlab.freedesktop.org/xorg, https://github.com/xkbcommon/libxkbcommon |

You may replace the Qt libraries in `runtime/` with your own build of a compatible version; cerdr links to them dynamically.
