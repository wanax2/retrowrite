#!/bin/sh
# Cross-compile RetroWrite.exe (x64) with mingw-w64.
# Source layout (see docs/ARCHITECTURE.md):
#   src/core         document model, layout, editing, file formats, merge/revision engines
#   src/shell        the Windows host, global overlays and services (macros, run, backups ...)
#   src/render/text  the DOS text-mode screen (VGA font)      src/render/pm  the OS/2 canvas
#   src/apps/<app>/  each application; its looks in dos/ and os2/
set -e
cd "$(dirname "$0")"
mkdir -p build
CXX=x86_64-w64-mingw32-g++
CC=x86_64-w64-mingw32-gcc
WINDRES=x86_64-w64-mingw32-windres
FLAGS="-O2 -municode -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN_NO -D_WIN32_WINNT=0x0A00"
INC=$(find src -type d -not -path '*/third_party*' | sed 's/^/-I/' | tr '\n' ' ')
INC="$INC -Isrc"
RCDEF=""; [ -f res/amberpro.zip ] && RCDEF="-DRW_AMBERPRO"   # tools/build-amber.sh, then zip build/AmberPro
$WINDRES $RCDEF -I res res/retrowrite.rc -O coff -o build/res.o
$CC -O2 -c src/third_party/miniz.c -o build/miniz.o
rm -f build/*.o.tmp
for f in $(find src -name '*.cpp' -not -path '*/third_party/*' | sort); do
  b=$(basename $f .cpp)
  $CXX -std=c++17 $FLAGS $INC -Wall -Wno-unused-function -c $f -o build/$b.o
done
OBJS="build/res.o build/miniz.o"
for f in $(find src -name '*.cpp' -not -path '*/third_party/*' | sort); do OBJS="$OBJS build/$(basename $f .cpp).o"; done
$CXX -static -static-libgcc -static-libstdc++ -mwindows -municode -o build/RetroWrite.exe $OBJS \
  -lole32 -luuid -ladvapi32 -lcomdlg32 -lshell32 -lwinspool -lgdi32 -luser32 -lmsimg32 -lws2_32 -lcrypt32 -lversion
x86_64-w64-mingw32-strip build/RetroWrite.exe
ls -la build/RetroWrite.exe
