#!/bin/sh
# lock-and-mute.sh - "middle finger" action: mute audio, then lock the session.

# Mute every sink by the tools that are actually present.
if command -v wpctl >/dev/null 2>&1; then
    wpctl set-mute @DEFAULT_AUDIO_SINK@ 1 || true
elif command -v pactl >/dev/null 2>&1; then
    pactl set-sink-mute @DEFAULT_SINK@ 1 || true
fi

# Lock via logind (works on KDE/GNOME Wayland and X11).
loginctl lock-session || true
