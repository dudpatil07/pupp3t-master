#!/bin/sh
# dev-env.sh - "index finger" action: open a terminal (and editor if present).
# Edit freely; this is the script the right-index-finger mapping runs.

if command -v konsole >/dev/null 2>&1; then
    konsole &
elif command -v gnome-terminal >/dev/null 2>&1; then
    gnome-terminal &
elif command -v xterm >/dev/null 2>&1; then
    xterm &
fi

sleep 0.3
if command -v code >/dev/null 2>&1; then
    code "$HOME" >/dev/null 2>&1 &
fi
