#!/bin/bash
# tools/agentstop.sh DISPLAYNUM - stop that Xvfb (and the RetroWrite on it)
pkill -f "[X]vfb :$1 " 2>/dev/null
true
