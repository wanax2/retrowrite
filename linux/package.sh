#!/bin/sh
# linux/package.sh - a source archive with just what the Linux build needs (no Amber Pro, tools or tests)
set -e
cd "$(dirname "$0")/.."
OUT=${1:-retrowrite-linux-src.tar.gz}
tar czf "$OUT" --transform 's,^,retrowrite/,' src linux res/thesaurus.bin res/icon64.png docs README.txt
ls -la "$OUT"
