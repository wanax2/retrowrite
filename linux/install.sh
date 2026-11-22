#!/bin/sh
# linux/install.sh - puts the built program where a desktop finds it (run after linux/build.sh).
#   sh linux/install.sh              -> /usr/local   (needs root)
#   PREFIX=$HOME/.local sh linux/install.sh
set -e
cd "$(dirname "$0")/.."
PREFIX=${PREFIX:-/usr/local}
BIN=${OUT:-build/linux}/retrowrite
[ -x "$BIN" ] || { echo "build it first: sh linux/build.sh"; exit 1; }
install -D -m 755 "$BIN" "$DESTDIR$PREFIX/bin/retrowrite"
install -D -m 644 res/icon64.png "$DESTDIR$PREFIX/share/pixmaps/retrowrite.png"
mkdir -p "$DESTDIR$PREFIX/share/applications"
entry() { # file, name, comment, arguments
  cat > "$DESTDIR$PREFIX/share/applications/$1.desktop" <<E
[Desktop Entry]
Type=Application
Name=$2
Comment=$3
Exec=$PREFIX/bin/retrowrite $4
Icon=$PREFIX/share/pixmaps/retrowrite.png
Terminal=false
Categories=Office;WordProcessor;
E
}
entry retrowrite "RetroWrite" "The programs of the DOS and OS/2 PC, working on today's files" "%f"
sed -i 's|^Categories=.*|&\nMimeType=text/plain;application/rtf;application/vnd.openxmlformats-officedocument.wordprocessingml.document;|' "$DESTDIR$PREFIX/share/applications/retrowrite.desktop"
entry retrowrite-os2 "OS/2 Desktop (RetroWrite)" "RetroWrite's OS/2 2.1 desktop: folders, command prompts, the productivity applets" "--os2desk"
echo "installed $PREFIX/bin/retrowrite"
