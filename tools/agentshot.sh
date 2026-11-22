#!/bin/bash
# tools/agentshot.sh DISPLAYNUM out.png  - screenshot (full 1600x1000 screen, plus a half-size copy out-s.png)
DN=$1; OUT=$2
DISPLAY=:$DN import -window root "$OUT" 2>/dev/null
convert "$OUT" -resize 50% "${OUT%.png}-s.png"
