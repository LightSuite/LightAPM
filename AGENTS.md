# LightAPM - Agent Guide

Portable Win32 C++17 app (MinGW-w64, no service/driver/framework): APM counter + overlay + optional ETW FPS + PawnIO CPU temp. Admin only for FPS or the optional all-users setup (`%ProgramFiles%\LightAPM`, UAC).
Standalone for repo rules except canonical pointers: precedence/communication/code/shell/diagnosis → `~/.config/opencode/AGENTS.md`; phases/Safe testing/elevated QA → `windows_tools\AGENTS.md` (workspace root).

## Commands

| Command | Purpose |
|---|---|
| `scripts\build.bat` | Build app+tests+setup, run tests (`TEST_OK`, `BUILD_OK`); `skip-tests` = app only (iteration) |
| `build\LightAPM-tests.exe` | Pure logic tests, no Win32 |
| `build\LightAPM.exe [--minimized\|--tray\|--silent\|--quit]` | Run / hidden-to-tray / invisible (LightLink) / quit; `--takeover` = FPS handoff. Hotkeys `Ctrl+Shift+O/R/P/C` = overlay/end-session/pause/click-through |
| `scripts\test_installer.ps1` | Sandboxed unattended install/uninstall (`TEST_INSTALLER_OK`, no system changes) |
| `scripts\release-local.ps1 [-BackupDir <dir>]` | Build+test+package zip/setup exe + `.sha256` into `dist\` (optional backup sync) |
| `build\LightAPM-Setup.exe [--uninstall\|--unattended [--dir <path>] [--no-system] [--no-shortcuts] [--no-launch] [--remove-data]]` | All-users installer/uninstaller GUI (self-elevates via UAC, auto-continues) |

Version: only `src\app_version.h` (+ `src\setup\setup.manifest` = `<version>.0`; see release skill).

## Module map (one line each)

- `src\main.cpp` — `wWinMain`: DPI, `--minimized/--silent/--quit/--takeover`, single-instance mutex, GDI+/DirectWrite init, loop.
- `src\app.*` — controller: 100 ms tick, 250 ms refresh, tray/hotkeys/sessions, FPS handoff resolved in `App::init` before windows.
- `src\core\apm_engine.*` — `ApmEngine`: smoothed APM, 60 s counts, peaks (10 s/60 s sustained), average, 1 Hz samples (cap 300).
- `src\core\input_filter.*` — `KeyEdgeFilter`: count only up→down (auto-repeat counts once).
- `src\core\settings.*` — `AppSettings` (INI) + `SessionRecord` (CSV), clamping/parsing; theme never stored (follows Windows).
- `src\core\session.*` — relevance, archived duration/average, app-name helpers, `records_summarize`.
- `src\core\overlay_layout.*` — `OverlayItem` + order/enabled layout, tolerant `overlay_items` parsing.
- `src\core\sensors.*` — CPU-usage deltas, temp clamp, CPU-temp scoring.
- `src\core\format.*` — numbers/durations/datetimes/`°C`/`%`; `fps_ring.h` — QPC ring for target PID.
- `src\platform\input_hook.*` — `WH_KEYBOARD_LL`/`WH_MOUSE_LL` thread, timestamp-only callbacks into lock-free SPSC `InputQueue`.
- `src\platform\storage.*` — `%APPDATA%\LightAPM\config.ini`+`history.csv` (atomic temp+replace), `HKCU\...\Run\LightAPM = "<exe>" --minimized`.
- `src\platform\fps_monitor.*` — ETW present-event FPS (DXGI/D3D9/DxgKrnl), QPC, 250 ms flush, no injection/hooks.
- `src\platform\fps_task.*` — Task Scheduler COM for per-user task `LightAPM FPS` (`<exe> --takeover`, highest, no triggers).
- `src\platform\pawnio_sensor.*` — CPU temp via signed PawnIO + embedded modules (201–203); see `resources\PAWNIO-NOTICE.txt`.
- `src\platform\hardware_monitor.*` — 250 ms worker, mutex-guarded `HardwareReading`; pauses when unused.
- `src\platform\util.*` — QPC ms, unix time, foreground exe basename.
- `src\platform\lightlink.*` — vendored LightLink bus (`%LOCALAPPDATA%\LightSuite\link`, protocol in `LightSuite\AGENTS.md` sibling root); failures silent.
- `src\ui\main_window.*` — owner-painted main window; History view compiled but tabs forced hidden.
- `src\ui\overlay.*` — topmost layered window; bar (full-width) or box panel from `overlay_layout/box`.
- `src\ui\tray.*`/`tray_panel.*` — notify icon (re-added on `TaskbarCreated`) / single-click quick panel.
- `src\ui\theme.*`+`text.*`+`gfx.*` — Windows theme/accent; DirectWrite text (cached formats); `Canvas` DIB.
- `src\setup\setup.*` — installer (RCDATA 501, SYSTEM CHECK, HKLM entry); preserves data unless `--remove-data`.
- `src\tests\test_main.cpp` — pure tests (engine, filter, settings, layout, session, CSV, sensors, format).
- `scripts\*`, `.github\workflows\*` — MinGW build, sandboxed installer test, release packaging.

## Invariants

- APM: key hold counts once until keyup; auto-repeat never adds actions. `current_apm` decays continuously (window 60 s, tau 6 s: each action adds `60000/tau`, decay `exp(-dt/tau)`); never a raw count stuck for a minute.
- Refresh capped at 250 ms shared by UI/overlay/FPS flush; immediate repaint only for direct user actions.
- Session starts on first counted action (clock 0 before); pause freezes time/decay/rolling and discards queued input. Auto-end after `session_idle_seconds` (default 90, clamp 15–600); manual end only `Ctrl+Shift+R` or quick-panel `Reset session` (inline confirm).
- Archive: auto endings only if relevant (≥10 actions && ≥10 s); manual any ≥1. Live session = last `history_` row, checkpointed every 30 s when relevant+dirty (never duplicated).
- Overlay: fixed placeholder slots (digits/`--` never shift layout); main window never topmost; theme follows Windows — no theme switch, no LIVE pill.
- FPS only via ETW present events (no injection/hooks); elevation only for that. CPU temp: PawnIO → HWiNFO → Libre/OpenHardwareMonitor WMI → ACPI; never hardcode vendor/board.
- Portable deps only: Windows system DLLs. PawnIO binaries unmodified (GPL-2.0/LGPL-2.1); keep notices current.
- No hardcoded user paths/drives: `%APPDATA%`, `%LOCALAPPDATA%`, `HKCU`/`HKLM`, current-exe paths.
- Never commit/push/tag/publish unless explicitly asked. Artifacts/docs/code in English; chat in Spanish.

## Safety & delivery (condensed; canonical: `windows_tools\AGENTS.md`)

- Phase 1 (default; investigation/tests/subagents/audits/docs): no launch/close/kill/elevate/install/schedule, no synthetic input/UAC/task changes on the live session; pure tests, static review, temp-dir sandbox only (`--unattended --dir <temp> --no-system --no-shortcuts`); report what was not verified live.
- Tests must never touch live user state (`%APPDATA%\LightAPM`, `HKCU\...\Run`, task `LightAPM FPS`); back up and restore any mutated data; never wipe `%APPDATA%\LightAPM` to pass a check.
- Do not kill a running exe to unblock a build in phase 1 — an elevated instance can make linking fail `Permission denied`; report the lock. Only phase 2 may stop it.
- Phase 2 (parent session only, code changes, user present/explicit request; subagents/docs end at phase 1): delivery = latest build running, **per this repo's delivery recipe** — if elevated via task `LightAPM FPS`: `schtasks /End /TN "LightAPM FPS"`, wait until no `LightAPM.exe` remains, `scripts\build.bat` (`TEST_OK`+`BUILD_OK`), relaunch `schtasks /Run /TN "LightAPM FPS"` (or elevated direct launch where no task exists), then verify: process alive, window class `LightAPM.MainWindow` visible with title `LightAPM v<version>`, task `Running`, running-image SHA-256 == `build\LightAPM.exe`. Leave it open; if task/elevation is blocked, report actual output and which build/version remains running.
- Elevated instance: `--quit` from a standard shell is blocked by UIPI — stop it only via `schtasks /End` (above), never `--quit`/`Stop-Process`.
- Setup assert: installer shows SYSTEM CHECK (CPU/GPU/PawnIO) before installing; a missing/failed check is not a pass.
- Iterating: compile-only (`skip-tests`) + pure test exe when pure logic changed. Full gate (build, all tests, installer sandbox, visual) only at phase-2/pre-release/release. Never weaken a test to pass; report actual output.

## Skills & history

- `skills\lightapm-engineering\SKILL.md` — contracts, shared state, UI table, QA profile.
- `skills\lightapm-release\SKILL.md` — bump→build/test/package→tag/publish checklist.
- `docs\memory.md` — index only; log in `docs\history\handoff-log.md` (non-normative).
- `docs\pending.md` — open doubts (only if any).
