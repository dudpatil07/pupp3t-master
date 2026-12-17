#!/bin/sh
# close-everything.sh - "little finger" action: close all your apps.
#
# Sends SIGTERM (polite shutdown: apps can save state / close tabs) to the
# user applications below. Edit the list to match your apps. Nothing here
# touches system services, and nothing is force-killed.

LOG="$HOME/.local/share/fprint-macropad/close-everything.log"
mkdir -p "$(dirname "$LOG")"
echo "$(date '+%F %T') close-everything fired" >>"$LOG"

APPS="code firefox konsole dolphin kate gwenview okular obsidian chromium google-chrome steam discord telegram-desktop spotify"

for app in $APPS; do
    if pgrep -x "$app" >/dev/null 2>&1; then
        echo "closing $app" >>"$LOG"
        pkill -TERM -x "$app" || true
    fi
done
