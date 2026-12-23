# Cursor Plan Usage for Windows

A small native Windows tray app that shows the same Cursor Models (CM) and Other Models (OM) numbers as the [Cursor Plan Usage](https://github.com/CodyKoInABox/cursor-plan-usage) extension. One notification icon sits in the tray. It is that project's logo and does not draw a percent. Hover it for `CM 45% · OM 20%`, plus the last update and any error. Left-click it for the billing-cycle breakdown.

Cursor is also called **Grok Build**. This app keeps Cursor branding, identifiers, and data-path names, and mentions Grok Build where that helps readers recognize the renamed desktop app.

The extension is the source of truth for the unofficial `api2.cursor.sh` endpoints, the `state.vscdb` token lookup, DPAPI decryption, and the meter math. This app does not include the extension's git features (since last commit, this branch, usage history, or CSV export). Its website is [codykoinabox.github.io/cursor-plan-usage](https://codykoinabox.github.io/cursor-plan-usage/). This Windows app's website is [codykoinabox.github.io/cursor-plan-usage-windows](https://codykoinabox.github.io/cursor-plan-usage-windows/).

## Install

The Windows build is an x64 executable, `cursor-plan-usage-windows.exe`. Tagged releases attach that executable and a per-user Inno Setup installer (`CursorPlanUsageSetup.exe`). The installer does not need administrator rights. It copies the app to `%LOCALAPPDATA%\Programs\Cursor Plan Usage`.

You can also copy the executable anywhere and run it. One instance runs at a time.

## Run

Launch the executable. It adds one notification icon, the logo from Cursor Plan Usage, at 16, 24, 32, and 48 px. Hover it for the last successful update and any error. Left-click it for the detail popup. The title area of the popup can be dragged; buttons stay put. The edges and corners resize it. Text wraps and the bars and buttons stretch with the width. The window will not shrink shorter than its content, so a line is not cut off. Extra height leaves the buttons on the bottom edge. The position is saved in settings.ini when the popup is dropped, and restored the next time it opens. If that screen is gone, the popup opens above the tray. Dropping it within 16 device pixels of a work-area edge or corner snaps it there. Right-click the icon for Refresh, Settings, and Exit.

The icon is a real notification-area icon, registered under a fixed GUID, so Windows remembers it. Drag it out of the overflow (the ^ chevron) to keep it visible on the taskbar. There is no separate text label beside the tray, and the icon does not change to show usage or a warning. The GUID is part of the program: changing it would make Windows treat the icon as new. An older build registered a second icon; this build removes that one on startup.

The popup and the settings window follow the Windows app theme. Theme in settings.ini is `system` by default, which reads `AppsUseLightTheme`. `light` and `dark` override that. The choice is read again when the popup opens and when Windows broadcasts `WM_SETTINGCHANGE` with `ImmersiveColorSet`. The windows use Segoe UI Variable when it is installed, otherwise Segoe UI. Text sizes follow the monitor DPI. Corners are rounded. Neither window runs its own timer or animation; the numbers and the reset countdown update when the usage refreshes.

The popup shows:

- CM and OM as the large numbers, each with a progress bar
- a pace line once 1% of the cycle has elapsed, for example `At this pace: about 114% by cycle end`
- billing-cycle progress, the cycle end date, and the reset countdown
- on-demand spend against the cap (`$3.40 / $20.00`), or `Off` when on-demand is disabled
- when on-demand is on, the same pace applied to spend, for example `At this pace: about $13.60 / $20.00 by cycle end`
- the last updated time
- Refresh, Settings, and Exit
- a Lite button in the title row

Lite mode keeps only the Cursor Models and Other Models percentages, their progress bars, and each pace line, plus a Full button that returns to the full popup. Headers, billing cycle, on-demand, the update time, errors, and the other buttons are hidden. The choice is saved as `lite_mode` in settings.ini and restored the next time the popup opens.

A meter color that would disappear on the popup background is darkened or lightened so the number and the bar stay readable. The popup uses the built-in colors. The tray icon stays the logo.

The pace line uses the extension's linear projection (`used / cycle progress × 100`) and the sidebar's 1% floor. Budget alerts still wait until 5%. The wording here is `At this pace: about X% by cycle end`; the extension sidebar says `~X% by cycle end`. Rounding matches: one decimal, and a trailing `.0` is omitted. On-demand spend uses the same formula when on-demand is fixed or unlimited. The extension sidebar does not project on-demand. The last-hour burn rate (`+N%/h`) is not shown; this app does not keep that window.

Each meter in the popup is colored from its percent: the normal color below the warn threshold, yellow at 80%, red at 95%. The thresholds are configurable. On-demand spend uses the same thresholds for its popup bar and for the once-per-cycle balloon. The balloon is shown on the logo icon. A balloon is shown once per billing cycle when a threshold is crossed.

## Settings

Settings are stored in `%APPDATA%\cursor-plan-usage-windows\settings.ini`. The file never contains a token. Keys that look like credentials are ignored if someone pastes them in.

| Setting | Default |
| --- | --- |
| Refresh interval | 180 seconds (allowed range 30–86400) |
| Warn / critical thresholds | 80 and 95 |
| Start with Windows | off |
| Theme | `system`. Also `light` or `dark`. System follows `AppsUseLightTheme` and is checked again when the popup opens and on `ImmersiveColorSet`. |
| Lite mode | off. `lite_mode` is `1` after the Lite button is used. The popup then shows only the two meters, their bars, and their pace lines. |
| Popup position | unset, so the popup opens by the pointer. After a drag, `popup_x` and `popup_y` are screen pixels. A position that misses every monitor is ignored and the popup opens above the tray. |

Icon text size and icon colors are not settings. Older files may still contain `text_size`, `color_normal`, `color_warn`, and `color_critical`. Those keys are ignored. The popup keeps the built-in colors, adjusted so they stay readable on the theme.

Start with Windows writes a per-user `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` value named `CursorPlanUsageWindows`. Turning it off removes that value. No administrator rights are required.

The refresh timer never runs faster than the configured interval. A failed request is retried inside that refresh (up to three attempts, 400 ms then 800 ms apart) only for transport errors and HTTP 408, 429, and 5xx.

## How sign-in works

There is no separate login. On each refresh the app opens Cursor's (Grok Build's) `state.vscdb` read-only from `%APPDATA%\Cursor\User\globalStorage\`. Grok Build still uses that Cursor-named folder; this app does not look under a separate Grok Build AppData path. It reads `cursorAuth/accessToken` and `cursorAuth/stripeMembershipType`, then closes the database. It does not read the account email, and the email is not shown.

A plain token is used as-is. A `cursor-safe-storage:v1` value is decrypted in memory. On Windows that is the Chromium `v10` layout: AES-256-GCM, with the key unwrapped through DPAPI (`CryptUnprotectData`) from Cursor's `Local State`. App-bound `v20` tokens cannot be decrypted; the tooltip and popup say so and ask you to sign in to Cursor (Grok Build) again. An expired JWT is not sent to the API.

The token stays in memory for that request and is wiped before the function returns. It is not written to disk and not written to the log.

## Privacy

- The access token is read into memory only.
- The only network traffic is the usage request to `https://api2.cursor.sh` (`GetCurrentPeriodUsage`, and best-effort `GetPlanInfo`). A successful plan response is reused for 30 minutes, including when a later plan request fails. There is no telemetry.
- Logs in `%APPDATA%\cursor-plan-usage-windows\app.log` are redacted (tokens, sealed blobs, and email addresses).
- The account email is not shown.
- These endpoints are unofficial and can change. A bad response leaves the last numbers in the tooltip and the popup and puts a clear error in both.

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

The portable core (JSON shape, billing-cycle math, thresholds, on-demand money, token parsing, redaction, settings, AES-GCM / AES-CBC unseal with an injected DPAPI function, and read-only SQLite including WAL) is compiled with g++ and covered by 324 unit tests on Linux. The same tests pass in GitHub Actions on Ubuntu and, under Visual Studio 2026 (MSVC 19.52), on `windows-latest`.

On this Windows 10 machine the popup and the settings window were opened in the light app theme and the dark app theme. Changing `AppsUseLightTheme` and broadcasting `ImmersiveColorSet` while a window was open repainted it. The popup title was dragged to the middle of the work area, closed, and opened again at that spot. A drop 8 px inside the bottom-right corner snapped to the corner, and a saved position of -4000,-4000 opened just above the tray. The logo build showed one icon in the notification area, and dragging the popup wrote `popup_x` and `popup_y`. 125% and 150% DPI, and a second monitor, were not part of that check.

The Windows executable cross-compiles with MinGW GCC (`x86_64-w64-mingw32-g++`), including the resource script, and GitHub Actions links it with MSVC. The Inno Setup installer is built only on `v*` tags and has not been run. These still need a real Windows session:

- dragging the logo icon out of the overflow, and the same placement on Windows 11
- DPAPI `CryptUnprotectData` against a real Cursor (Grok Build) `Local State`
- the popup and settings at 125% and 150% DPI
- the Inno Setup installer and the "start with Windows" registry value

## Related

[Cursor Plan Usage](https://github.com/CodyKoInABox/cursor-plan-usage) is the editor extension this app follows (for Cursor, also called Grok Build). The tray icon is its logo. The extension's own site is [codykoinabox.github.io/cursor-plan-usage](https://codykoinabox.github.io/cursor-plan-usage/).

This Windows app's site is [codykoinabox.github.io/cursor-plan-usage-windows](https://codykoinabox.github.io/cursor-plan-usage-windows/).

## License

This project is licensed under the GNU General Public License v3.0. See LICENSE.

Copyright (c) 2026 Maruan Biasi El Achkar.

Vendored third-party code under `third_party/` keeps its own license and is not relicensed. SQLite is public domain, and nlohmann/json is MIT. Both are compatible with GPL-3.0. See `third_party/README.md`.
