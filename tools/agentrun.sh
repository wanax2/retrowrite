#!/bin/bash
# tools/agentrun.sh NAME DISPLAYNUM [args...]  - start a private Xvfb :DISPLAYNUM and run
# build/agent-NAME/RetroWrite.exe /new [args] in it (cwd = uitest/agent-NAME).  Uses the
# private Wine prefix /root/.wine-NAME when it exists (own wineserver, own settings).
N=$1; DN=$2; shift 2
PFX=/root/.wine-$N
[ -d $PFX ] || PFX=/root/.wine64
export DISPLAY=:$DN WINEDEBUG=-all WINEPREFIX=$PFX
pkill -f "[X]vfb :$DN " 2>/dev/null; sleep 0.5
Xvfb :$DN -screen 0 1600x1000x24 >/dev/null 2>&1 &
sleep 1.5
mkdir -p /home/claude/rw/uitest/agent-$N
cd /home/claude/rw/uitest/agent-$N
wine /home/claude/rw/build/agent-$N/RetroWrite.exe /new "$@" >/dev/null 2>&1 &
sleep 7
