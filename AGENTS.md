# LightAPM - Agent Guide

Portable Win32 C++17 (MinGW-w64, no service/driver/framework): APM counter + overlay + optional ETW FPS + PawnIO CPU temp. Admin only for FPS or optional all-users setup (`%ProgramFiles%\LightAPM`, UAC).
Pointers (canonical): rules/diagnosis -> `~/.config/opencode/AGENTS.md`; phases/Safe/QA -> `windows_tools\AGENTS.md`.

## Commands

| Command | Purpose |
|---|---|
| `scripts\build.bat` | Build app+tests+setup+render, run tests (`TEST_OK`, `BUILD_OK`); `skip-tests` = app only |
| `build\LightAPM-tests.exe` | Pure tests, no Win32 (DEV identity) |
| `build\LightAPM.exe [--minimized\|--tray\|--silent\|--quit]` | Run/tray/silent/quit; `--takeover` FPS handoff; hotkeys `Ctrl+Shift+O/R/P/C` |
| `build\LightAPM-DEV.exe [--dev --minimized]` | Agent sandbox (DEV section) |
| `build\test_render.exe --render build\qa\renders` | PNG renders light/dark x 96/144 |
| `build\test_render.exe --flows build\qa\flows [flow]` | Flows: PASS/FAIL + PNG/step (`tray`,`main`,`jump`,`overlay`,`edge`) |
| `scripts\test_installer.ps1` | Sandboxed unattended install/uninstall (`TEST_INSTALLER_OK`) |
| `scripts\release-local.ps1 [-BackupDir <dir>]` | Build+test+package zip/setup+`.sha256` into `dist\` |
| `build\LightAPM-Setup.exe [--uninstall\|--unattended [--dir <path>] [--no-system] [--no-shortcuts] [--no-launch] [--remove-data]]` | All-users installer/uninstaller GUI (UAC) |

Version: only `src\app_version.h` (+ `src\setup\setup.manifest` = `<version>.0`).

## Module map

- `src\main.cpp` — `wWinMain`: DPI, flags, DEV resolve + fail-closed, mutex, GDI+/DirectWrite, loop.
- `src\app.*` — controller: tick 100 ms, refresh 250 ms, tray/hotkeys/sessions, FPS handoff, DEV walls.
- `src\core\apm_engine.*` — smoothed APM, counts, peaks, average, 1 Hz samples.
- `src\core\input_filter.*` — `KeyEdgeFilter`: up->down only (auto-repeat once).
- `src\core\settings.*` — settings INI + history CSV clamp/parse; theme never stored.
- `src\core\session.*` — relevance, archive stats, app-name helpers, `records_summarize`.
- `src\core\overlay_layout.*` — item order/enabled layout, tolerant parse.
- `src\core\sensors.*`/`format.*`/`fps_ring.h` — sensor math, formatting, QPC ring.
- `src\platform\input_hook.*` — `WH_KEYBOARD_LL`/`WH_MOUSE_LL` thread -> SPSC queue.
- `src\platform\storage.*` — `%APPDATA%\<data folder>\config.ini`+`history.csv`, HKCU Run.
- `src\platform\fps_monitor.*`/`fps_task.*` — ETW present FPS / task `LightAPM FPS` (`--takeover`).
- `src\platform\pawnio_sensor.*`/`hardware_monitor.*` — PawnIO CPU temp / 250 ms worker.
- `src\platform\util.*`/`lightlink.*` — clock/app name, DEV identity / LightLink bus.
- `src\ui\main_window.*`/`overlay.*` — painted main (History dormant) / layered overlay (bar/box).
- `src\ui\tray.*`/`tray_panel.*` — notify icon / quick panel.
- `src\ui\theme.*`/`text.*`/`gfx.*` — theme, DirectWrite text, `Canvas` DIB.
- `src\setup\setup.*` — installer (RCDATA 501, SYSTEM CHECK, HKLM); keeps data unless `--remove-data`.
- `src\tests\test_main.cpp`/`render_windows.cpp` — pure tests / windowless renders + flows.
- `scripts\*`, `.github\workflows\*` — build, installer test, release.

## Invariants

- APM: key hold counts once until keyup; auto-repeat adds nothing. `current_apm` decays continuously (window 60 s, tau 6 s: each action `+60000/tau`, decay `exp(-dt/tau)`); never raw count stuck for a minute.
- Refresh capped at 250 ms shared by UI/overlay/FPS flush; immediate repaint only for direct user actions.
- Session starts on first counted action (clock 0 before); pause freezes time/decay/rolling and discards queued input. Auto-end `session_idle_seconds` (90, clamp 15-600); manual end only `Ctrl+Shift+R` or quick-panel `Reset session` (inline confirm).
- Archive: auto only if relevant (>=10 actions && >=10 s); manual any >=1. Live session = last `history_` row, checkpointed every 30 s when relevant+dirty (never duplicated).
- Overlay: fixed placeholder slots (`--` never shifts layout); main never topmost; theme follows Windows, no theme switch/LIVE pill.
- FPS only via ETW present events (no injection/hooks); elevation only for that. CPU temp chain PawnIO -> HWiNFO -> Libre/OHM WMI -> ACPI; never hardcode vendor/board.
- Portable deps only: Windows system DLLs. PawnIO unmodified (GPL-2.0/LGPL-2.1), notices current.
- No hardcoded user paths/drives: `%APPDATA%`, `%LOCALAPPDATA%`, `HKCU`/`HKLM`, current-exe paths.
- Never commit/push/tag/publish unless asked. Code/docs English; chat Spanish.

## DEV sandbox (agent build; never prod)

`build\LightAPM-DEV.exe` = same binary (`scripts\build.bat` copies; lock only warns). Detection: `--dev` or exe basename `-DEV.` (case-insensitive) in `wWinMain` before AUMID/mutex/data path; fails closed (`MessageBox` + exit 1) if isolated folders/mutex fail. Pure helpers `src\platform\util.*`; `test_dev_identity` checks prod unchanged off / all isolated on.

- Identity: `%APPDATA%\LightAPM-DEV`/`%LOCALAPPDATA%\LightAPM-DEV`; mutex `Local\LightAPM-DEV.SingleInstance`; classes `LightAPM-DEV.{MainWindow,Overlay,TrayPanel}`; AUMID `LightSuite.LightAPM-DEV`; messages `LightAPM-DEV.{ShowMain,Quit}`; title/caption/tray tip `LightAPM v<version> (DEV)` (overlay `LightAPM Overlay (DEV)`, tray panel `LightAPM (DEV)`).
- Walls: no ETW FPS session, no task `LightAPM FPS`, no HKCU Run startup reads/writes, no PawnIO driver install, no global hotkeys, no input hook, no LightLink, overlay `overlay_visible=false` forced at load/clamp, no run-as-admin relaunch/UAC; launches unelevated. Installed PawnIO/HWiNFO reads may stay.
- Ownership: installed prod copy/instance NEVER touched (no launch/close/kill/replace) until explicit release. One DEV instance; parent session (phase 2) only launches it minimized; subagents never launch DEV/GUI. Tests/harness set `apm_set_dev_mode(true)` first, fake state.
- Harnesses: `--render build\qa\renders` paints real main/overlay/tray (44 PNGs; fails blank/no-text). `--flows build\qa\flows [flow]` drives real hit-test/handlers/logic, PASS/FAIL + PNG per step; only hidden never-shown windows, no synthetic input; modal/HWND-bound and dormant main pause/reset controls are not covered (`skills\lightapm-ui\SKILL.md`), never faked PASS.

## Safety & delivery (see `windows_tools\AGENTS.md`)

- Phase 1 (default; investigation/tests/subagents/audits/docs): no launch/close/kill/elevate/install/schedule, no synthetic input/UAC/task changes on live session; pure tests, static review, temp-dir sandbox only (`--unattended --dir <temp> --no-system --no-shortcuts`); report not verified live.
- Tests never touch live state (`%APPDATA%\LightAPM`, `HKCU\...\Run`, task `LightAPM FPS`); back up/restore mutated data; never wipe `%APPDATA%\LightAPM` to pass.
- Do not kill a running exe to unblock phase-1 build (elevated lock -> `Permission denied`); report lock; only phase 2 may stop it.
- Phase 2 (parent only, code changes, user present/explicit; subagents/docs end at phase 1): delivery = latest build running per repo recipe — if via task `LightAPM FPS`: `schtasks /End /TN "LightAPM FPS"`, wait no `LightAPM.exe`, `scripts\build.bat` (`TEST_OK`+`BUILD_OK`), `schtasks /Run /TN "LightAPM FPS"` (or elevated direct launch if no task), verify process alive, visible `LightAPM.MainWindow` title `LightAPM v<version>`, task `Running`, SHA-256 == `build\LightAPM.exe`. Leave open; if blocked report output/build.
- Elevated instance: `--quit` from standard shell is UIPI-blocked; stop only via `schtasks /End`, never `--quit`/`Stop-Process`.
- Setup assert: SYSTEM CHECK (CPU/GPU/PawnIO) before install; failed is not pass.
- Iterating: `skip-tests` compile + pure tests when logic changed. Full gate (build, tests, installer sandbox, visual) only at phase-2/pre-release/release. Never weaken a test; report actual output.

## Skills & history

- `skills\lightapm-engineering\SKILL.md` — contracts, shared state, UI table, QA.
- `skills\lightapm-ui\SKILL.md` — visual gate, render+flows commands/coverage.
- `skills\lightapm-release\SKILL.md` — build/test/package/publish checklist.
- `docs\memory.md` index; log in `docs\history\handoff-log.md`; `docs\pending.md` open doubts.
