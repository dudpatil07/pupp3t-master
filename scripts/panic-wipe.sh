#!/bin/sh
# panic-wipe.sh - "little finger" action: wipe sensitive temp files.
#
# SAFE BY DEFAULT: as shipped this only empties the dedicated demo dir
# below. Replace that one variable with the real paths you want wiped,
# and double-check them before enabling this finger - there is no undo.

PANIC_DIR="$HOME/.cache/fprint-macropad-panic"

mkdir -p "$PANIC_DIR"
find "$PANIC_DIR" -type f -delete

# --- example real targets (edit, uncomment with care) ---------------------
# rm -f "$HOME"/.cache/*sensitive* 2>/dev/null
# shred -u "$HOME"/Downloads/*secret* 2>/dev/null

# Optional: also drop browsing/app caches, clear clipboard, etc.
# wl-copy --clear 2>/dev/null || xclip -selection clipboard -i /dev/null 2>/dev/null || true
