# Cursor Plan Usage for Windows

A small native Windows tray app that shows the same Cursor Models (CM) and Other Models (OM) numbers as the [Cursor Plan Usage](https://github.com/CodyKoInABox/cursor-plan-usage) extension. The tray icon and the label next to the notification area read like the extension status bar, for example `CM 45% · OM 20%`. Click either one for the billing-cycle breakdown.

The extension is the source of truth for the unofficial `api2.cursor.sh` endpoints, the `state.vscdb` token lookup, DPAPI decryption, and the meter math. This app does not include the extension's git features (since last commit, this branch, usage history, or CSV export).

## Install

The Windows build is an x64 executable, `cursor-plan-usage-windows.exe`. Tagged releases attach that executable and a per-user Inno Setup installer (`CursorPlanUsageSetup.exe`). The installer does not need administrator rights. It copies the app to `%LOCALAPPDATA%\Programs\Cursor Plan Usage`.

You can also copy the executable anywhere and run it. One instance runs at a time.

## Run

Launch the executable. It adds a notification icon and a text label just left of the tray. Hover for the last successful update and any error. Left-click the icon or the label for the detail popup. Right-click for Refresh, Settings, and Exit.

The popup shows:

- CM % and OM %
- billing-cycle progress, the cycle end date, and the reset countdown
- on-demand spend against the cap (`$3.40 / $20.00`), or `Off` when on-demand is disabled
- the last updated time
- Refresh, Settings, and Exit

Color follows the higher of the CM, OM, and fixed on-demand percentages: the normal color below the warn threshold, yellow at 80%, red at 95%. Those thresholds are configurable. A balloon is shown once per billing cycle when a threshold is crossed.

## Settings

Settings are stored in `%APPDATA%\cursor-plan-usage-windows\settings.ini`. The file never contains a token. Keys that look like credentials are ignored if someone pastes them in.

| Setting | Default |
| --- | --- |
| Refresh interval | 180 seconds (allowed range 30–86400) |
| Warn / critical thresholds | 80 and 95 |
| Start with Windows | off |
| Icon text size | medium (12 / 14 / 16 px) |
| Colors | `E8EEF7`, `E6B422`, `E85D4C` |

Start with Windows writes a per-user `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` value named `CursorPlanUsageWindows`. Turning it off removes that value. No administrator rights are required.

The refresh timer never runs faster than the configured interval. A failed request is retried inside that refresh (up to three attempts, 400 ms then 800 ms apart) only for transport errors and HTTP 408, 429, and 5xx.

## How sign-in works

There is no separate login. On each refresh the app opens Cursor's `state.vscdb` read-only from `%APPDATA%\Cursor\User\globalStorage\`. It reads `cursorAuth/accessToken` and `cursorAuth/stripeMembershipType`, then closes the database. It does not read the account email, and the email is not shown.

A plain token is used as-is. A `cursor-safe-storage:v1` value is decrypted in memory. On Windows that is the Chromium `v10` layout: AES-256-GCM, with the key unwrapped through DPAPI (`CryptUnprotectData`) from Cursor's `Local State`. App-bound `v20` tokens cannot be decrypted; the tooltip and popup say so and ask you to sign in to Cursor again. An expired JWT is not sent to the API.

The token stays in memory for that request and is wiped before the function returns. It is not written to disk and not written to the log.

## Privacy

- The access token is read into memory only.
- The only network traffic is the usage request to `https://api2.cursor.sh` (`GetCurrentPeriodUsage`, and best-effort `GetPlanInfo`). There is no telemetry.
- Logs in `%APPDATA%\cursor-plan-usage-windows\app.log` are redacted (tokens, sealed blobs, and email addresses).
- The account email is not shown.
- These endpoints are unofficial and can change. A bad response leaves the last numbers on the icon and puts a clear error in the tooltip and the popup.

## Build

Windows, with Visual Studio 2022 or Visual Studio 2026 (the primary toolchain):

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

On Visual Studio 2026, use `-G "Visual Studio 18 2026"` instead. The executable is `build\Release\cursor-plan-usage-windows.exe`. The installer script is `installer/cursor-plan-usage.iss` (Inno Setup 6):

```bat
ISCC.exe /DExePath=build\Release\cursor-plan-usage-windows.exe installer\cursor-plan-usage.iss
```

Linux builds the portable core and its tests. It does not build the tray app:

```bash
CC=gcc CXX=g++ cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Dependencies are vendored: the SQLite amalgamation and the nlohmann/json single header. HTTP uses WinHTTP. There is no Electron, .NET, or curl.

## What was verified where

The portable core (JSON shape, billing-cycle math, thresholds, on-demand money, token parsing, redaction, settings, AES-GCM / AES-CBC unseal with an injected DPAPI function, and read-only SQLite including WAL) is compiled with g++ and covered by 282 unit tests on Linux. The same tests pass in GitHub Actions on Ubuntu and, under Visual Studio 2026 (MSVC 19.52), on `windows-latest`.

The Windows executable cross-compiles with MinGW GCC (`x86_64-w64-mingw32-g++`), including the resource script, and GitHub Actions links it with MSVC. Neither binary was launched. The Inno Setup installer is built only on `v*` tags and has not been run. These still need a real Windows session:

- the notification icon, layered taskbar label, and click behavior
- DPAPI `CryptUnprotectData` against a real Cursor `Local State`
- popup and settings painting
- the Inno Setup installer and the "start with Windows" registry value

## License

This project is licensed under the GNU General Public License v3.0. See LICENSE.

Copyright (c) 2026 Maruan Biasi El Achkar.

Vendored third-party code under `third_party/` keeps its own license and is not relicensed. SQLite is public domain, and nlohmann/json is MIT. Both are compatible with GPL-3.0. See `third_party/README.md`.
