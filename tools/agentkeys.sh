#!/bin/bash
# tools/agentkeys.sh DISPLAYNUM key...   (T:text types text; other args are xdotool key names)
DN=$1; shift
export DISPLAY=:$DN
WID=$(xdotool search --name "RetroWrite" | head -1)
xdotool windowactivate --sync $WID 2>/dev/null; xdotool windowfocus $WID 2>/dev/null
for k in "$@"; do
  case "$k" in
    T:*) xdotool type --delay 30 "${k#T:}";;
    *) xdotool key --delay 60 "$k";;
  esac
  sleep 0.25
done
sleep 0.6
