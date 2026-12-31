<div align="center">
  <img src="docs/screenshots/icon.png" alt="LightAPM icon" width="96">
  <h1>LightAPM</h1>
  <p><strong>Know your real APM, FPS and temps at a glance.</strong></p>
  <p>LightAPM is a small native Windows HUD that shows live Actions Per Minute, FPS, temperatures and hardware usage in a customizable overlay. One press counts once — auto-repeat never inflates your APM — and the overlay stays out of your way over any game. No injection, no API hooks, no heavy background suite.</p>
  <p>
    <a href="https://github.com/LightSuite/LightAPM/releases/latest"><img src="https://img.shields.io/github/v/release/LightSuite/LightAPM?style=flat&label=release&color=08C" alt="Latest release"></a>
    <a href="#notes"><img src="https://img.shields.io/badge/Windows%2010%2022H2%20%7C%2011%20x64-4493F8?style=flat-square&logo=windows&logoColor=white" alt="Windows 10 22H2 and Windows 11 x64"></a>
    <a href="LICENSE"><img src="https://img.shields.io/github/license/LightSuite/LightAPM?style=flat&color=08C" alt="MIT License"></a>
  </p>
  <p>
    <a href="https://github.com/LightSuite/LightAPM/releases/latest">Download</a> ·
    <a href="#features">Features</a> ·
    <a href="#screenshots">Screenshots</a> ·
    <a href="#installation">Installation</a> ·
    <a href="#usage">Usage</a> ·
    <a href="#building-from-source">Build from source</a> ·
    <a href="#notes">Notes</a>
  </p>
</div>

<p align="center">
  <img src="docs/screenshots/demo.gif" alt="LightAPM overlay over a game" width="100%">
</p>

## Why LightAPM

Tracking APM usually means installing a heavy overlay suite that injects into your games or relies on API hooks, or keeping a counting website open in a browser. LightAPM is a single native executable: it reads FPS from ETW present events and hardware stats from the system, then shows only what you enabled in a movable overlay.

| | LightAPM | Typical overlay suite |
|---|---|---|
| Injects into games / hooks APIs | No | Often yes |
| FPS source | ETW present events | Hooks / OSD injection |
| Runs a web browser inside | No | No |
| Admin rights to run | Only for FPS and CPU temperature | Often yes |
| APM counting | One press per key-down; auto-repeat ignored | Varies |
| Settings and history | Plain files in `%APPDATA%\LightAPM` | Often opaque |

## Table of contents

- [Why LightAPM](#why-lightapm)
- [Features](#features)
- [Screenshots](#screenshots)
- [Installation](#installation)
- [Usage](#usage)
- [Building from source](#building-from-source)
- [Notes](#notes)
- [Contributing](#contributing)
- [License](#license)
- [Acknowledgements](#acknowledgements)

## Features

**APM**

- **Real key presses:** every key press counts once; auto-repeat never inflates your APM. Smooth decay, peak and sustained averages show how you actually play.
- **Automatic sessions:** sessions start and end on their own (idle timeout default 90 seconds, configurable 15–600 seconds), save averages and peaks per process, and graph your last 7 days. A session counts once it has at least 10 actions and 10 seconds of activity.

**Overlay**

- **Shape it your way:** pick a full-width bar or a compact box, then show only the items you want: APM, CPU/GPU/RAM/VRAM usage, temperatures, FPS, keys and clicks.
- **Stays out of the way:** drag it, anchor it, change opacity (35–100), scale (75–150) or make it click-through. Drag items in **Overlay items** (or use the ▲▼ buttons) to reorder them; every item toggles on or off.

**Sensors**

- **FPS without injection:** FPS is read from ETW present events (DXGI/D3D9/DxgKrnl). Nothing is injected into your games or hooked.
- **Temps and usage:** hardware stats come from PDH and D3DKMT, with an embedded signed PawnIO driver for CPU temperature and HWiNFO, OHM/LibreHardwareMonitor WMI and ACPI as fallbacks. Unavailable sources show `--` instead of a fake number.

**Desktop**

- **Tray quick panel:** APM, session time, temperatures, the overlay switch and Reset session are one click away.
- **Hotkeys:** `Ctrl+Shift+O` overlay, `Ctrl+Shift+R` end session, `Ctrl+Shift+P` pause, `Ctrl+Shift+C` click-through.
- **Tracking options:** keyboard, mouse clicks, ignore injected input, and optional start with Windows, each with a toggle.
- **Updates and PawnIO:** check, download and install updates in-app, and install or repair the CPU sensor driver from the same window.

## Screenshots

<p align="center">
  <img src="docs/screenshots/feature-apm.png" alt="LightAPM main window with APM overview, activity graph, hardware sensors and overlay items" width="55%">
</p>
<p align="center">
  <img src="docs/screenshots/feature-overlay.png" alt="LightAPM overlay as a full-width bar and as a compact box" width="80%">
</p>

## Installation

Download from [GitHub Releases](https://github.com/LightSuite/LightAPM/releases/latest):

<details>
<summary><strong>Setup</strong> — <code>LightAPM-v&lt;version&gt;-Setup-win64.exe</code></summary>

All-users install; Windows asks for elevation once.

</details>

<details>
<summary><strong>Portable</strong> — <code>LightAPM-v&lt;version&gt;-win64.zip</code></summary>

Unzip and run `LightAPM.exe`. No install needed.

</details>

Settings and history live in `%APPDATA%\LightAPM` and survive updates. The app does not require admin rights to run; Windows prompts once when you enable FPS, and later runs reuse the on-demand task the app registers.

## Usage

| To… | Do this |
|---|---|
| Show or hide the overlay | Press `Ctrl+Shift+O`, or use the overlay switch in the tray quick panel. |
| Start in the tray | Run `LightAPM.exe --minimized`, or simply close the main window — it hides to the tray. |
| Enable FPS | Turn on the **FPS** overlay item once and accept the admin prompt. |
| Reorder overlay items | Drag them in **Overlay items**, or use the ▲▼ buttons. |
| End the current session | Press `Ctrl+Shift+R`, or use **Reset session** with inline confirmation. |
| Pause hotkeys / make the overlay click-through | Press `Ctrl+Shift+P` / `Ctrl+Shift+C`. |
| Open the quick panel | Single-click the tray icon. |

## Building from source

Requires MinGW-w64 `g++` and `windres` on `PATH`.

```powershell
.\scripts\build.bat                # full: app + tests + setup (gate)
.\scripts\build.bat skip-tests     # iteration: app only, fast
.\scripts\release-local.ps1        # package zip + setup into dist\
```

To build, install, verify and launch the current production version locally:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\release-local-run.ps1
```

This closes the running app, runs the local release build and tests, packages the artifacts, installs the production build (showing UAC when needed), verifies the installed executable's SHA-256, and leaves the installed app running.


## Notes

- **Compatibility:** Windows 10 22H2 and Windows 11, x64.
- **Permissions:** FPS needs admin or Performance Log Users membership (ETW). CPU temperature needs PawnIO or a fallback source. Exclusive fullscreen and some anti-cheat setups may block the overlay or ETW.
- **History:** stored in `history.csv` (up to 100 rows) next to `config.ini`; settings and history are written atomically.
- **PawnIO:** LightAPM bundles the signed PawnIO driver for CPU temperature readings under its own license notices; install or repair it from the app.
- **DEV sandbox:** `LightAPM-DEV.exe` or `--dev` runs isolated with ETW FPS, tasks, autostart, PawnIO, hooks, hotkeys, LightLink and UAC disabled, and the overlay forced hidden.

## Contributing

Found a bug or have a suggestion? Open an issue on [GitHub Issues](https://github.com/LightSuite/LightAPM/issues).

## License

MIT License — see [LICENSE](LICENSE). Made by Daniel Khadour.

## Acknowledgements

Designed and built by Daniel Khadour. LightAPM bundles the signed PawnIO driver for CPU temperature readings under its own license notices. Part of the [LightSuite](https://github.com/LightSuite) family.
