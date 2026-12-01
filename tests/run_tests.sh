#!/bin/bash
# tests/run_tests.sh - build and run every test against the objects of the last ./build.sh
# (native fuzz/perf/run-parser tests with g++, the rest with mingw under wine)
cd "$(dirname "$0")/.."
set -e
T=build/test; mkdir -p $T
INC="$(find src -type d -not -path '*/third_party*' | sed 's/^/-I/' | tr '\n' ' ') -Isrc"
W="x86_64-w64-mingw32-g++ -std=c++17 -O1 -municode -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 $INC"
L="-static -lole32 -luuid -ladvapi32 -lshell32 -lgdi32 -luser32"
C="build/doc.o build/layout.o build/editor.o build/util.o build/fileio.o build/worddoc.o build/syntax.o build/miniz.o"
$W tests/selftest.cpp $C build/revise.o -o $T/selftest.exe $L
$W tests/test_revise.cpp $C build/revise.o -o $T/test_revise.exe $L
$W tests/test_merge.cpp $C build/merge.o -o $T/test_merge.exe $L
$W tests/test_extras.cpp $C build/extras.o -o $T/test_extras.exe $L
g++ -std=c++17 -O1 $INC tests/test_run.cpp -o $T/test_run
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_sheet.cpp src/apps/sheet/core/*.cpp -o $T/test_sheet
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_db.cpp src/apps/db/core/*.cpp -o $T/test_db
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_agenda.cpp src/apps/agenda/core/*.cpp -o $T/test_agenda
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_frames.cpp src/apps/frame/core/*.cpp src/apps/sheet/core/*.cpp -o $T/test_frames
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_fc.cpp src/apps/fc/core/*.cpp -o $T/test_fc
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_pdx.cpp src/apps/pdx/core/*.cpp src/apps/db/core/*.cpp -o $T/test_pdx
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_pas.cpp src/apps/pascal/core/*.cpp -o $T/test_pas
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_qk.cpp src/apps/quicken/core/*.cpp -o $T/test_qk
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_qa.cpp src/apps/qa/core/*.cpp src/apps/fc/core/*.cpp -o $T/test_qa
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -pthread $INC tests/test_salt.cpp src/apps/term/core/salt.cpp src/apps/term/core/xfer.cpp -o $T/test_salt
gcc -O1 -c src/third_party/miniz.c -o $T/miniz_native.o
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -pthread $INC tests/test_wwiv.cpp src/apps/bbs/core/*.cpp src/apps/term/core/xfer.cpp $T/miniz_native.o -o $T/test_wwiv
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc/core tests/test_mailedit.cpp src/core/mailedit.cpp -o $T/test_mailedit
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc/apps/gem/core -Isrc/render/text tests/test_gpaint.cpp src/apps/gem/core/gpaint.cpp -o $T/test_gpaint
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc/apps/gem/core -Isrc/render/text tests/test_gdraw.cpp src/apps/gem/core/gdraw.cpp src/apps/gem/core/gpaint.cpp -o $T/test_gdraw
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -Isrc/core tests/test_worddoc.cpp src/core/worddoc.cpp -o $T/test_worddoc
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -pthread -Isrc/apps/qbasic/core -Isrc/render/text tests/test_qb.cpp src/apps/qbasic/core/qbparse.cpp src/apps/qbasic/core/qbrun.cpp -o $T/test_qb
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_prod.cpp src/apps/prod/core/*.cpp -o $T/test_prod
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_cmd.cpp src/apps/cmd/core/*.cpp -o $T/test_cmd
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_pct.cpp src/apps/pctools/core/*.cpp -o $T/test_pct
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/test_vp.cpp src/apps/ventura/core/*.cpp src/core/util.cpp -o $T/test_vp
g++ -std=c++17 -O1 -g -fsanitize=address,undefined $INC tests/fuzz.cpp src/core/{doc,layout,editor,util,syntax,revise}.cpp -o $T/fuzz
cp tests/data/* $T/
set +e
export WINEDEBUG=-all
for t in selftest test_revise test_merge test_extras; do
  echo "== $t"; (cd $T && timeout 900 wine $t.exe "Z:$(pwd | sed 's#/#\\#g')" 2>/dev/null | tail -3)
done
echo "== test_run"; $T/test_run | tail -2
echo "== test_sheet"; $T/test_sheet $T | tail -2
echo "== test_db"; mkdir -p /tmp/db; $T/test_db | tail -2
echo "== test_agenda"; $T/test_agenda /tmp | tail -2
echo "== test_frames"; $T/test_frames /tmp | tail -2
echo "== test_fc"; $T/test_fc /tmp | tail -2
echo "== test_pdx"; $T/test_pdx /tmp | tail -2
echo "== test_qk"; $T/test_qk /tmp | tail -2
echo "== test_pas"; (ulimit -s unlimited; $T/test_pas | tail -2)
echo "== test_qa"; $T/test_qa | tail -2
echo "== test_prod"; $T/test_prod /tmp | tail -2
echo "== test_cmd"; $T/test_cmd | tail -2
echo "== test_pct"; $T/test_pct | tail -2
echo "== test_salt"; $T/test_salt | tail -2
echo "== test_vp"; $T/test_vp | tail -2
echo "== test_qb"; $T/test_qb /tmp | tail -1
echo "== test_mailedit"; $T/test_mailedit | tail -1
echo "== test_gpaint"; $T/test_gpaint tests/data | tail -1
echo "== test_gdraw"; $T/test_gdraw | tail -1
echo "== test_worddoc"; $T/test_worddoc tests/data | tail -1
echo "== test_wwiv"; $T/test_wwiv /tmp | tail -1
echo "== fuzz"; for s in $(seq 1 ${FUZZ_SEEDS:-12}); do $T/fuzz $s 2>&1 | tail -1; done
