#!/bin/sh
# linux/build.sh - builds RetroWrite as a native Linux program: build/linux/retrowrite
#
#   sh linux/build.sh            optimised build
#   sh linux/build.sh -m32       a 32-bit build on a 64-bit machine (needs the i386 libraries)
#   CXX=clang++ JOBS=4 sh linux/build.sh
#
# Needs g++ (C++17) and the development packages of SDL2, FreeType and Fontconfig; Hunspell is
# used for spelling when it is there. On Debian/Ubuntu:
#   apt install g++ pkg-config libsdl2-dev libfreetype-dev libfontconfig-dev libhunspell-dev
#
# Every source file under src/ is compiled as it is for Windows, with linux/winlin_app.h put in
# front of it (see linux/winlin.h for how the Windows calls are carried out). Three files are
# left out because linux/ has their counterpart: shell/canvas_gdi.cpp (canvas_ft.cpp),
# shell/spell.cpp (spell_linux.cpp) and shell/install.cpp (install_linux.cpp).
set -e
cd "$(dirname "$0")/.."
ARCH="$*"
CXX=${CXX:-g++}
CC=${CC:-gcc}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
OUT=${OUT:-build/linux}
mkdir -p "$OUT/obj"
PKGS="sdl2 freetype2 fontconfig"
HUN=""
if pkg-config --exists hunspell 2>/dev/null; then PKGS="$PKGS hunspell"; HUN="-DRW_HUNSPELL"; fi
pkg-config --exists $PKGS || { echo "missing development packages (need: $PKGS)"; exit 1; }
LIBCFLAGS=$(pkg-config --cflags $PKGS)
LIBS=$(pkg-config --libs $PKGS)
INC=$(find src -type d -not -path '*/third_party*' | sed 's/^/-I/' | tr '\n' ' ')
COMMON="$ARCH -O2 -g0 -pipe -fno-strict-aliasing -fwrapv -D_FILE_OFFSET_BITS=64 -DUNICODE -D_UNICODE"
APPFLAGS="-std=c++17 $COMMON -w -include linux/winlin_app.h -Ilinux/include $INC -Isrc"
SHIMFLAGS="-std=c++17 $COMMON -Wall -Ilinux -Ilinux/include $INC -Isrc $LIBCFLAGS $HUN"

# one line per object: "object<TAB>command"; only what is older than its source (or than any header) is rebuilt
NEWEST_H=$(find src linux -name '*.h' -newer "$OUT/.stamp" 2>/dev/null | head -1)
[ -f "$OUT/.stamp" ] || NEWEST_H=all
: > "$OUT/jobs.txt"
: > "$OUT/objs.txt"
add() { # source, flags, compiler
  o="$OUT/obj/$(echo "$1" | tr '/' '_' | sed 's/\.[a-zA-Z]*$//').o"
  echo "$o" >> "$OUT/objs.txt"
  if [ -n "$NEWEST_H" ] || [ ! -f "$o" ] || [ "$1" -nt "$o" ]; then printf '%s\t%s\n' "$1" "$3 $2 -c $1 -o $o" >> "$OUT/jobs.txt"; fi
}
for f in $(find src -name '*.cpp' -not -path '*/third_party/*' | sort); do
  case "$f" in src/shell/canvas_gdi.cpp|src/shell/spell.cpp|src/shell/install.cpp) continue ;; esac
  add "$f" "$APPFLAGS" "$CXX"
done
add src/third_party/miniz.c "$ARCH -O2 -w -D_FILE_OFFSET_BITS=64" "$CC"
for f in linux/winlin.cpp linux/winlin_ui.cpp linux/canvas_ft.cpp linux/spell_linux.cpp linux/install_linux.cpp linux/picture_linux.cpp; do
  add "$f" "$SHIMFLAGS" "$CXX"
done
# no C library headers and no 64-bit-offset renaming in this one: it defines those functions (see the file)
add linux/winlin_path.cpp "-std=c++17 $ARCH -O2 -Wall" "$CXX"
add linux/res.S "$ARCH" "$CC"

n=$(wc -l < "$OUT/jobs.txt")
echo "compiling $n file(s) with $JOBS job(s)"
if [ "$n" -gt 0 ]; then
  cut -f2 "$OUT/jobs.txt" | tr '\n' '\0' | xargs -0 -P "$JOBS" -n 1 sh -c || { echo "build failed"; exit 1; }
fi
touch "$OUT/.stamp"
# -rdynamic: the C library replacements in winlin_path.cpp must be the ones libstdc++ finds
$CXX $ARCH -rdynamic -o "$OUT/retrowrite" $(cat "$OUT/objs.txt") $LIBS -ldl -lpthread
strip "$OUT/retrowrite" 2>/dev/null || true
ls -la "$OUT/retrowrite"
