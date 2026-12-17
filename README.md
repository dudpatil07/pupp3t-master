# FprintMacroPad — Multi-Finger Macro Pad

![Fingerprint patterns](assets/fingerprint-patterns.jpg)

Turns a consumer fingerprint sensor into a secret macro pad. Each enrolled
finger is a different shortcut:

| Finger | Action (default, editable) |
|---|---|
| Right index | `code "$HOME"` — opens VS Code |
| Right middle | `firefox` — opens Firefox |
| Right ring | `konsole` — opens a terminal |
| Right thumb | `dolphin` — opens the file manager |
| Right little | `scripts/close-everything.sh` — closes your apps (SIGTERM) |

The original brief's other examples ship as scripts you can map to any
finger instead: `scripts/lock-and-mute.sh` (mute + lock) and
`scripts/panic-wipe.sh` (wipe sensitive temp files, safe demo dir by
default).

Builds on the earlier experiments in `~/QtProjects/FprintTap` (timing
feasibility) and `~/QtProjects/FprintClicker` (one finger → one click).
This project adds per-finger identification and a configurable action map.

## Customize what each finger does — it's fully yours

**Every finger can be mapped to whatever you want.** No code changes
needed: open the GUI, pick a finger, choose an action type, type its
value, hit **Test** (fires it immediately, no finger needed) and **Save**.
Or edit the config directly (`~/.config/FprintMacroPad/mappings.json`,
created on first run):

| Type | Value means | Example |
|---|---|---|
| `command` | any shell command / script path | `code "$HOME"`, `firefox`, `~/.local/share/fprint-macropad/scripts/lock-and-mute.sh` |
| `keys` | a key chord | `ctrl+alt+t`, `ctrl+shift+esc` |
| `text` | text to type | `hello world` |
| `click` | mouse button | `left`, `right`, `middle`, `double` |
| `none` | finger enrolled but does nothing | — |

```json
{
  "probeTimeoutMs": 4000,
  "fingers": {
    "right-index-finger":  { "type": "command", "value": "code \"$HOME\"", "enabled": true },
    "right-middle-finger": { "type": "command", "value": "firefox", "enabled": true },
    "right-ring-finger":   { "type": "command", "value": "konsole", "enabled": true },
    "right-thumb":         { "type": "command", "value": "dolphin", "enabled": true },
    "right-little-finger": { "type": "command", "value": "~/.local/share/fprint-macropad/scripts/close-everything.sh", "enabled": true }
  }
}
```

Finger keys are the fprintd names (`right-index-finger`,
`right-middle-finger`, `right-ring-finger`, `right-thumb`,
`right-little-finger`, and the `left-*` equivalents). For anything
multi-step (lock **and** mute, launch a whole dev environment, wipe temp
files…), point a `command` action at your own script in `scripts/` —
`dev-env.sh`, `lock-and-mute.sh`, `panic-wipe.sh` and
`close-everything.sh` are included as starting points.

## Fingerprint scanner (tested hardware)

| Spec | Value (as reported by the machine) |
|---|---|
| Device | Synaptics Sensors — **FS7604 / Prometheus** |
| USB ID | `06cb:00f0` (Synaptics, Inc.), bus-powered USB |
| Scan type | `press` — place-and-press; **no touch coordinates**, so no cursor movement, actions only |
| Enroll stages | 9 placements per finger |
| Interface / stack | D-Bus: fprintd 1.94.5 · libfprint 1.94.100 · injection via ydotool → `/dev/uinput` |
| Measured timings | verify match ≈ 260–390 ms; new session ≈ 350–400 ms after a tap (from the FprintTap tests) |
| Fingers per hand | all 10 names supported (`left-*` / `right-*` × thumb/index/middle/ring/little); this build was tested with the 5 right-hand fingers enrolled |

Resolution/DPI and false-accept/false-reject rates are **not reported**
by the fprintd/libfprint stack on this device, so they are deliberately
not listed here rather than guessed. Enrollment is per finger:

```sh
fprintd-enroll --finger=right-middle-finger "$USER"   # repeat per finger, tap ~9× each
fprintd-list "$USER"                                  # verify what is enrolled
```

## Three backends (same config, pick by what your system allows)

### 1. Qt GUI / headless app via fprintd (no root) — `fprint-macro-pad`

Talks to fprintd over D-Bus (Claim → Identify/Verify). At startup it
**probes the service with Introspect** and chooses:

- **Identify mode** — if fprintd exposes `IdentifyStart`/`IdentifyStatus`
  (fprintd ≥ 1.95): one session, fprintd reports *which* finger matched.
- **Verify-probe mode** — fallback when only `VerifyStart` exists
  (e.g. the fprintd 1.94.5 on the dev machine): it cycles `VerifyStart`
  across enrolled fingers; a match names the finger, a no-match (or a
  4 s probe timeout, `probeTimeoutMs`) advances to the next. Keep tapping
  the same finger until the probe reaches it. Slower, but works today.

Keystrokes/text/clicks are injected with `ydotool`, whose daemon writes
real events to `/dev/uinput` — that is what makes injection work on
Wayland without root in this app. `command` actions run detached via
`sh -c`. Actions are `keys` (`ctrl+alt+t`), `text`, `click`
(`left`/`right`/`middle`/`double`), `command`, or `none`, per finger.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j

./build/fprint-macro-pad                 # GUI
./build/fprint-macro-pad --headless      # no window, Ctrl-C stops
./build/fprint-macro-pad --list-fingers  # enrolled fingers + actions
./build/fprint-macro-pad --simulate right-index-finger   # fire action, no finger
./build/fprint-macro-pad --config ~/my-mappings.json     # custom config
```

Setup:

```sh
sudo pacman -S ydotool wtype   # Arch; or your distro equivalent
systemctl --user enable --now ydotool
fprintd-enroll                 # once PER finger (index, middle, little, ...)
```

Defaults are created at `~/.config/FprintMacroPad/mappings.json` on first
run (see `config/mappings.example.json`). Copy `scripts/` to
`~/.local/share/fprint-macropad/scripts/` and `chmod +x` them, or point
the `command` values at your own scripts. Edit mappings in the GUI
(per-finger Test/Save buttons) or by hand.

### 2. Direct libfprint daemon (root) — `fprint-macro-direct`

The low-level path from the brief: `fp_device_identify_sync()` against the
full enrolled gallery returns the matched `FpPrint`, so the daemon knows
the template/finger index directly; keystrokes are written to
`/dev/uinput` by the daemon itself (virtual keyboard + mouse, no ydotool).

```sh
sudo systemctl stop fprintd    # the reader is exclusive; fprintd must release it
sudo ./build/fprint-macro-direct --config ~/.config/FprintMacroPad/mappings.json
# Ctrl-C, then:  sudo systemctl start fprintd
```

Needs `/dev/uinput` access (root is enough) and root to open the USB
device. While this runs, fingerprint *login* does not work — that is the
trade-off vs. backend 1. `--list` prints enrolled prints; `--simulate
<finger>` fires one action without hardware.

### 3. Windows port (WBF) — `windows/`

`WinBioIdentify()` loop + `SendInput`, same action vocabulary keyed by
template id. See `windows/README.md`. Written on Linux; **not yet compiled
on Windows** (no MSVC/MinGW here) — first build is on you.

## Limitations (measured/inherited from FprintTap + FprintClicker)

- **This machine's fprintd (1.94.5) has no Identify call** — introspection
  shows only `VerifyStart`. So on this hardware the Qt app uses
  verify-probe (keep tapping the same finger) or you use the direct
  libfprint daemon as root. Identify mode is implemented and auto-selected
  on newer fprintd, but is **untested here** because this build lacks it.
- Enroll all five right-hand fingers before expecting their actions
  (`fprintd-enroll -f <finger-name>` per finger, then tap that finger
  ~9 times per enrollment). Verify-probe mode then cycles through all
  five: keep tapping the finger you want until its probe turn arrives —
  worst case a few taps. The direct daemon / newer-fprintd Identify modes
  match any finger in one tap.
- A tap takes ~300 ms to verify and a new session starts ~350–400 ms
  later, so this is a deliberate-action pad, not rapid-fire keys.
- Quick/off-center taps sometimes no-match or retry-scan. Place flat and
  centered, hold until the action fires.
- This press-only sensor (Synaptics FS7604) reports no touch coordinates,
  so there is no cursor movement — discrete per-finger actions only.
- Only one client can claim the reader at a time: stop listening (or the
  daemon/fprintd) before unlocking with your finger.
- `panic-wipe.sh` is safe-by-default (only empties its own demo dir).
  Point it at real paths only after double-checking.
