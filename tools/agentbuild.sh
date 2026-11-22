#!/bin/bash
# tools/agentbuild.sh NAME [module ...] - private incremental build: build/agent-NAME/RetroWrite.exe
# Objects start as copies of build/common. With module names, only those are compiled (the rest
# come from build/common as they are); without, every module whose .cpp or any header is newer
# than its object is compiled. Nothing outside build/agent-NAME is written.
set -e
cd "$(dirname "$0")/.."
N=$1; shift
ONLY="$*"
D=build/agent-$N
mkdir -p $D
FLAGS="-O2 -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00"
INC="$(find src -type d -not -path '*/third_party*' | sed 's/^/-I/' | tr '\n' ' ') -Isrc"
SRCS=$(find src -name '*.cpp' -not -path '*/third_party/*' | sort)
NEWEST_H=$(find src -name '*.h' -printf '%T@ %p\n' | sort -n | tail -1 | cut -d' ' -f2)
TODO=""
for f in $SRCS; do
  m=$(basename $f .cpp); o=$D/$m.o
  if [ ! -f $o ] && [ -f build/common/$m.o ]; then cp -p build/common/$m.o $o; fi
  if [ -n "$ONLY" ]; then
    for x in $ONLY; do [ "$x" = "$m" ] && TODO="$TODO $f"; done
  elif [ ! -f $o ] || [ $f -nt $o ] || [ $NEWEST_H -nt $o ]; then TODO="$TODO $f"; fi
done
[ -f $D/miniz.o ] || cp build/miniz.o $D/miniz.o
[ -f $D/res.o ] || cp build/res.o $D/res.o
if [ -n "$TODO" ]; then
  echo "compiling:$TODO"
  printf '%s\n' $TODO | xargs -P 2 -I{} sh -c "x86_64-w64-mingw32-g++ -std=c++17 $FLAGS $INC -Wall -Wno-unused-function -c {} -o $D/\$(basename {} .cpp).o || exit 255"
fi
OBJS="$D/miniz.o $D/res.o"
for f in $SRCS; do OBJS="$OBJS $D/$(basename $f .cpp).o"; done
x86_64-w64-mingw32-g++ -static -static-libgcc -static-libstdc++ -mwindows -municode -o $D/RetroWrite.exe $OBJS \
  -lole32 -luuid -ladvapi32 -lcomdlg32 -lshell32 -lwinspool -lgdi32 -luser32 -lmsimg32
echo "built $D/RetroWrite.exe"
