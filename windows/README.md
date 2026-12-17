# FprintMacroPad — Windows port (WBF)

Console app: loops on `WinBioIdentify()` (Windows Biometric Framework),
looks up the matched template id in `macropad.json`, and fires the action
with `SendInput` (keys/text/click) or a detached shell command.

> **Status: written on Linux, not yet compiled.** There is no MSVC or
> MinGW toolchain on the Linux machine this was authored on. Expect to fix
> small compile errors on the first Windows build; the logic follows the
> documented WBF/`SendInput` APIs.

## Build (Visual Studio 2022, x64 Developer Command Prompt)

```bat
cmake -S windows -B build-win -DCMAKE_BUILD_TYPE=Release
cmake --build build-win --config Release
build-win\Release\FprintMacroPadWin.exe --config macropad.json
```

## Enroll fingers (per finger, in order)

Settings → Accounts → Sign-in options → Fingerprint recognition. Enroll
index first, then middle, then little, etc. The ids the pad sees are the
provider-assigned `TemplateId`s — usually `0, 1, 2, …` in enrollment
order. On the first real tap the console prints `matched template id N`;
copy that number into `macropad.json` if it differs from the example.

## Config

Same vocabulary as the Linux builds; see `macropad.example.json`
(template id → `type`/`value`/`enabled`). Commands run via
`cmd.exe /c start`, so point them at your `.bat`/`.ps1` helpers, e.g. a
lock-and-mute script using `rundll32 user32,LockWorkStation`.

## Test without a finger

```bat
FprintMacroPadWin.exe --simulate 0
```

## Limitations

- Only works when the WBF sensor is available to a system-pool session;
  while the lock screen owns the sensor, identifies can fail (the loop
  logs the HRESULT and retries).
- `SendInput` is blocked by UIPI for higher-integrity windows; run the pad
  at the same integrity level as the apps it types into.
