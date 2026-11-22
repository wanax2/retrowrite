#!/bin/bash
# tools/build-amber.sh - cross-compile Amber Pro (amber/, Qt 6 Widgets) for Windows x64 on
# Ubuntu/Debian and assemble build/AmberPro/ (AmberPro.exe + the Qt DLLs it needs), which the
# package ships as RetroWrite\AmberPro\.  On Windows itself use amber\build.ps1 instead.
#
# Needs: mingw-w64 (posix threads), cmake, ninja, qt6-base-dev (host tools), and deb-src entries.
# First run builds Qt 6.4.2 for Windows from Ubuntu's qt6-base source into $QT_WIN (an hour or so):
# shared, Widgets + PrintSupport only, bundled third-party libraries, no OpenGL/network/SQL, and
# tablet support switched off (tools/qt-6.4.2-mingw.patch: mingw-w64 has no wintab.h).
set -e
cd "$(dirname "$0")/.."
RW=$PWD
QT_WIN=${QT_WIN:-$HOME/qt-win}
QT_SRC=${QT_SRC:-$HOME/qtsrc}
TC=$RW/tools/mingw-w64.cmake
GCCDIR=/usr/lib/gcc/x86_64-w64-mingw32/$(ls /usr/lib/gcc/x86_64-w64-mingw32 | grep posix | sort -V | tail -1)

if [ ! -x "$QT_WIN/bin/qt-cmake" ]; then
  mkdir -p "$QT_SRC"; cd "$QT_SRC"
  [ -d qtbase-everywhere-src-6.4.2 ] || apt-get source qt6-base
  cd qtbase-everywhere-src-6.4.2
  patch -p1 --forward < "$RW/tools/qt-6.4.2-mingw.patch" || true
  mkdir -p ../build-win; cd ../build-win
  cmake ../qtbase-everywhere-src-6.4.2 -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TC" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON -DCMAKE_INSTALL_PREFIX="$QT_WIN" \
    -DQT_HOST_PATH=/usr -DQT_HOST_PATH_CMAKE_DIR=/usr/lib/x86_64-linux-gnu/cmake \
    -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF \
    -DFEATURE_sql=OFF -DFEATURE_testlib=OFF -DFEATURE_dbus=OFF -DFEATURE_opengl=OFF \
    -DFEATURE_vulkan=OFF -DFEATURE_network=OFF -DFEATURE_concurrent=OFF -DFEATURE_icu=OFF \
    -DFEATURE_xml=OFF -DFEATURE_system_zlib=OFF -DFEATURE_system_png=OFF -DFEATURE_system_jpeg=OFF \
    -DFEATURE_system_freetype=OFF -DFEATURE_system_harfbuzz=OFF -DFEATURE_system_pcre2=OFF \
    -DFEATURE_system_doubleconversion=OFF -DFEATURE_system_textmarkdownreader=OFF
  cmake --build . --parallel
  cmake --install .
fi

B=$RW/build/amber-win
mkdir -p "$B"
"$QT_WIN/bin/qt-cmake" -S "$RW/amber" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$B" --parallel

D=$RW/build/AmberPro
rm -rf "$D"; mkdir -p "$D/platforms" "$D/styles" "$D/imageformats"
cp "$B/AmberPro.exe" "$D/"
x86_64-w64-mingw32-strip "$D/AmberPro.exe"
for m in Core Gui Widgets PrintSupport; do cp "$QT_WIN/bin/Qt6$m.dll" "$D/"; done
cp "$QT_WIN/plugins/platforms/qwindows.dll" "$D/platforms/"
cp "$QT_WIN"/plugins/styles/*.dll "$D/styles/"
for f in qgif qico qjpeg; do cp "$QT_WIN/plugins/imageformats/$f.dll" "$D/imageformats/"; done
cp "$GCCDIR/libstdc++-6.dll" "$GCCDIR/libgcc_s_seh-1.dll" "$D/"
cp /usr/x86_64-w64-mingw32/lib/libwinpthread-1.dll "$D/"
cp -r "$RW/amber/dict" "$D/"
rm -f "$D/dict/"*.py
cp "$RW/amber/README.md" "$D/"
cp "$QT_SRC/qtbase-everywhere-src-6.4.2/LICENSES/LGPL-3.0-only.txt" "$D/LICENSE-Qt-LGPL-3.0.txt" 2>/dev/null || true
cat > "$D/Qt-NOTICE.txt" <<'TXT'
Amber Pro uses the Qt 6.4.2 libraries (Qt6Core, Qt6Gui, Qt6Widgets, Qt6PrintSupport and the
plugins in platforms\, styles\ and imageformats\), licensed under the GNU Lesser General Public
License version 3 (LICENSE-Qt-LGPL-3.0.txt). They are linked dynamically: you may replace these
DLLs with your own build of the same Qt version.

Source: Ubuntu's qt6-base 6.4.2+dfsg package (apt-get source qt6-base), with the small patch in
the RetroWrite source package, tools/qt-6.4.2-mingw.patch (tablet support switched off so it
builds with mingw-w64). tools/build-amber.sh rebuilds Qt and Amber Pro exactly as shipped.
Qt is (C) The Qt Company Ltd. and other contributors.
TXT
du -sh "$D"
