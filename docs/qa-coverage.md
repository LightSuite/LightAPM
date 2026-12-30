# LightAPM - QA Coverage Inventory

Code-derived inventory (Task 4, 2026-12-27) of every window / surface /
control / hotkey / dialog, with the harness item that exercises it.
Sources: `src\ui\main_window.cpp`, `overlay.cpp`, `tray.cpp`,
`tray_panel.cpp`, `src\app.cpp`, `src\setup\setup.cpp`,
`src\tests\render_windows.cpp`, `src\tests\test_main.cpp`.

Harness legend (windowless, tests only, fake state, gitignored output):

- `flow:<flow>#NN` - `build\test_render.exe --flows build\qa\flows`
  (5 flows x 3 variants light-96 / dark-96 / light-144 = 15 runs,
  `UX_ALL_DONE ran=15 failures=0`; per-step PASS/FAIL + PNG; main is a
  hidden HWND driven directly, tray panel a hidden HWND via
  `SendMessageW`, overlay drawn into its own DIB).
  Steps per run: main 55, tray 37, jump 15, overlay 10, edge 28.
- `render:<case>` - `build\test_render.exe --render build\qa\renders`
  (13 cases x 4 variants = 52 PNG, `RENDER_DONE written=52 failures=0`):
  main empty/active/paused-extreme/admin/updates/updates-long, overlay bar/
  bar-paused-unavailable/box-all, tray normal/paused-sensor-missing/
  confirm-reset/idle-scrolled.
- `tests` - `build\LightAPM-tests.exe` (`TEST_OK 488 checks`: DEV
  identity/fail-closed walls + pure format/session/settings/release/ui-scale logic).

Status: **tested** | **fails** (known defect) | **NC** (not coverable
windowless, reason) | **pending** (harness item feasible, not written).

## 1. Main window (`main_window.cpp`: layout / paint / hit_test / activate)

| Control | Code | Status |
|---|---|---|
| Overview card: APM/Actions/Keys/Clicks/Session cells, amber paused | `paint`, `DrawState` | tested `flow:main#02` hit map, `flow:edge#02`, `flow:edge#11` (extremes); pixels `render:main/*`; paused colour `flow:jump#08` |
| APM graph (ticks, adaptive scale, 1 Hz samples) | paint graph | pixels `render:main/active|paused-extreme`; adaptive step formula pure `tests` |
| Hardware card (CPU/GPU temp, CPU/GPU/RAM/VRAM usage, `--` muted) | paint | pixels `render:main/*`; sensor math pure `tests`; real sensors = **NC** (ETW/PawnIO/PDH/WMI hardware) |
| `Box overlay` button | `ID_OVERLAY_BOX` | tested `flow:main#15..17` (on/off/on) |
| `Click-through` button | `ID_CLICK_THROUGH` | tested `flow:main#13..14` |
| `Anchor: <anchor>` cycle (TL/TR/BL/BR, skips Free) | `ID_ANCHOR` | tested `flow:main#18..21` |
| `Hide overlay` / `Show overlay` | `ID_OVERLAY` | tested `flow:main#22`, `#25`, `flow:jump#02..06`; FPS item toggled only while hidden `flow:main#23..24` |
| Overlay items Reset | `ID_OVERLAY_RESET` | tested `flow:main#48`, `flow:edge#10` |
| 10 overlay item toggle checkboxes (Fluent icon glyph check) | `ID_OVERLAY_TOGGLE_BASE + i` | tested `flow:main#05..11` (Keyboard/Mouse/Ignore-injected), `#30` (all items roundtrip), `flow:edge#09` (all disabled → Reset restores) |
| Item up/down arrow buttons (Fluent chevron glyphs; disabled at ends) | `ID_OVERLAY_UP_BASE/DOWN_BASE + i` | tested `flow:main#03` (end disabled), `#31..33`; drag target reads shared layout RECTs `flow:main#34..36` |
| Item drag-reorder (>4 px drop at target) + capture-loss cancel | `drag_overlay_*`, `move_overlay_item_to` | tested `flow:main#34..36`; pure `overlay_layout` `tests` |
| Tracking toggles: Keyboard, Mouse clicks, Ignore injected | `ID_CHECK_KEYBOARD/MOUSE/INJECTED` | tested `flow:main#04..11` (double-click net-zero, press-drag cancel) |
| Start with Windows toggle (HKCU Run) | `ID_CHECK_STARTUP` | tested inert under DEV `flow:main#12`; real Run write = **NC** (DEV wall, user registry) |
| Desktop / Start Menu shortcut toggles (40x20, right-aligned, live per-user/public shortcut state) | `ID_SHORTCUT_DESKTOP/STARTMENU`, `platform/shortcuts.*` | tested inert under DEV `flow:main#14`, hit/layout `flow:main#02/#04`; real shortcut create/remove = **NC** (DEV wall, user folders) |
| About & credits card (LightAPM version, Created by Daniel Khadour, description, MIT License, `LightAPM on GitHub` 32px neutral button; no PawnIO text) | `rc_about_`, `ID_ABOUT_LINK`, `App::open_repo_link` | tested hit/layout `flow:main#02/#04`, DEV-blocked link `flow:main#15`; pixels `render:main/*`; real browser launch = **NC** (DEV wall) |
| Two-column main window layout (1160x880 logical: left 552px column hero/hardware/activity/overlay 2x2 actions/overlay items/about, right 552px column options/records, 24px column gap, 16px margins, 12px card gaps) | `MainWindow::layout`, `kLogicalWidth/Height`, shared card height constants | measured layout checks `flow:main#02/#04/#50` (columns, gaps, 28/24 arrows, 32/36 rows, footer clearance), `tests` (`resolve_ui_dpi` 1160x880), pixels `render:main/*` light-96 |
| Options card layout (TRACKING 3x2 toggle grid incl. Desktop/Start Menu shortcuts, idle dropdown row, side-by-side OVERLAY sliders, UPDATES & DEVICES rows, 16px card padding, 12px section gap, 36px row rhythm, 32px buttons) | `MainWindow::layout`, `layout_system_actions`, Options paint/hit-test | measured layout checks `flow:main#02/#04/#50`, interaction `flow:main#06..#15`, pixels `render:main/*` at light-96/144 |
| Idle auto-end cycle (30/60/90/120/180/300/600 s) | idle control | tested full wrap `flow:main#44`; session semantics pure `tests` |
| Overlay opacity slider (35–100, snap, clamp, wheel/key inert, capture-loss) | `ID_SLIDER_OPACITY`, `DRAG_*` | tested `flow:main#37..43` |
| Overlay scale slider (75–150, snap-5, clamp, capture-loss) | `ID_SLIDER_SCALE` | tested `flow:main#39..43` |
| Admin action (`Run as administrator` 32px button when not elevated / elevated `Running as administrator` 16px icon + text state, not clickable) | `ID_ADMIN` | tested `flow:main#45..46` (hit, disabled when elevated, DEV no-op), layout metrics `flow:main#05`; `render:main/admin` (light/dark 96/144) |
| Updates & devices: two stacked rows (update, PawnIO), each status left + right-aligned measured adaptive button (`ID_UPDATE_ACTION` single button: Check for updates / Download & Install / Downloading... / Verifying... / Installing..., disabled while busy; PawnIO `ID_SENSOR_ACTION` Install/Repair), ellipsized status left, progress bar | `ID_UPDATE_ACTION`, `ID_SENSOR_ACTION`, `paint` Options | tested `flow:main#47..51` (stacked hit map/geometry, DEV walls for check/install/sensor, busy-disabled, available + downloading progress render), `flow:edge`; pixels `render:main/updates` (available + Not installed) and `render:main/updates-long` across light/dark 96/144; real GitHub network/update install = **NC** here (verified separately in local acceptance; DEV wall blocks in harness) |
| Release parser/version compare/asset pick/SHA-256 sidecar | `core/release.*` | pure `tests` (`test_release_update_logic`); live HTTP/SHA256/install in platform updater = **NC** in unit tests (DEV wall) |
| Right-click main background = no-op | `hit_test` | tested `flow:main#47` |
| Records card: Clear subtle button (hover/pressed/focus, disabled after clear) | clear rect | tested `flow:main#49`, `flow:edge#04` (inert empty), disabled while only live row pure `tests` |
| Records summaries: best peak (+app/date), CPU/GPU temp lines, Last 7 days bars | `records_summarize` | pure `tests`; pixels `render:main/*`, `render:main/paused-extreme` |
| Pause / Reset-session main buttons | dormant: no rect in layout (`ID_PAUSE`/`ID_RESET` only via `activate()`) | handlers tested `flow:main#26..29`, `flow:edge#05..07`; visible buttons absent by design (UI table: dormant) — **NC** (no rect to click) |
| Footer `+R end session` | paint | pixels `render:main/*`; hotkey handler tested in-process `flow:main#29` |
| Now / History tabs | dormant (`show_history_` forced false) | **NC** (dormant view: hit-test off, not painted; archive logic pure `tests`) |
| Dormant History view (summary, session list, Delete/Clear, wheel) | retained rects, disabled | **NC** (dormant by contract; data logic pure `tests` `remove_history_entry` etc.) |
| Resolution-adaptive layout (monitor DPI + work area -> effective UI DPI, resync on DPI/display/work-area/monitor change) | `core/ui_scale.*`, `MainWindow::sync_ui_scale` | pure `tests` (`test_ui_scale_resolution_adaptation`); live multi-monitor/DPI changes = **NC** (real WM/monitor); pixels `render:main/*` |
| Window placement persistence (`window_x/y/w/h/maximized`, clamped to work area) | `MainWindow::create/show`, `App::capture_window_placement` | pure settings roundtrip `tests`; live restore/multi-monitor = **NC** (real HWND/WM) |
| Window chrome, real hover/capture, DPI/theme live | `WM_PAINT`, `WM_NCHITTEST` | **NC** (real HWND/WM; render covers pixels light/dark 96/144) |

## 2. Overlay (`overlay.cpp`)

| Control | Code | Status |
|---|---|---|
| Bar mode (full work-area row, even columns / packed, single centered, outline uppercase, fixed value slots, `--` never shifts) | `render()` | tested `flow:overlay#01..02`, `#09..10` (single item, reordered two), `flow:jump#09..10` (paused cache); pixels `render:overlay/*` |
| Box mode (rounded translucent panel, one row per item, all 10 items, scale max/min, opacity min) | `render()` | tested `flow:overlay#03..06`, `flow:overlay#07` (paused + unavailable) |
| Segment values extreme (`8888`, `100%`, `100°C`, `FPS 888`) | format helpers | tested `flow:overlay#02`, `flow:edge#11`; format pure `tests` |
| Overlay visibility (`none enabled → hidden`) | `App` state | tested `flow:edge#09`, `flow:main#22..25` |
| Drag bar (vertical) / box (both axes) + persisted x/y clamp | overlay wndproc drag | **NC** (real layered-window capture / `UpdateLayeredWindow` hit path); clamp math pure `tests` `overlay_layout`/settings |
| Right-click overlay → main window | overlay wndproc | **NC** (real HWND message); model static |
| `UpdateLayeredWindow` premultiplied DIB compositing | `present()` | **NC** (OS layered window); DIB render covered by flow PNGs |
| Overlay redraw/caching (value changes, paused amber, display change) | `refresh()` cache | tested `flow:jump#09..10` (paused cache), `flow:overlay#08`; **NC** (real WM_DISPLAYCHANGE) |

## 3. Tray icon and tray panel (`tray.cpp`, `tray_panel.cpp`)

| Control | Code | Status |
|---|---|---|
| Tray icon + tooltip + single left click delay / double click → main | `tray.cpp` | **NC** (Shell_NotifyIcon, taskbar, real mouse timing) |
| Tray right-click native menu (`Open LightAPM`, `Show quick panel`, `Start with Windows`, `Quit`) | `app.cpp` | **NC** (native popup menu) |
| Panel open/close (hidden→open, Esc closes, outside release closes w/o activate, proper click activates) | `tray_panel.cpp`, `tray_panel_state()` | tested `flow:tray#01`, `#21`, `#35..37` |
| Overlay visibility row switch | `kHitOverlay` | tested `flow:tray#02..04`, `flow:jump#04..06` |
| `Reset session` row + inline confirm (`Yes`/`No`): needs confirm, Esc cancels confirm only, No cancels, press-No-release-Yes no reset, Yes resets once, disabled inert, wheel ignored in confirm | `kHitReset`, `kHitConfirmYes/No` | tested `flow:tray#05..13`, `flow:edge#14` |
| `Refresh` row | `kRowRefresh` | tested `flow:tray#14`, `flow:jump#12` |
| Scroll: wheel up/down clamp, Home/PgDn/End, scrollbar drag, short-height clamp | wheel/vk/`kHitScrollbar` | tested `flow:tray#15..20`, `flow:edge#25..26` |
| Elevated admin row (`✓ Running as administrator`, not clickable) | `kRowAdmin` | tested `flow:tray#22..25`, `flow:edge#22..24` |
| Admin row `Run as administrator` (callback + closes) | `kRowAdmin` | tested `flow:tray#26..27`; real UAC = **NC** |
| CPU sensor `Install` pill (only when installable; click → callback; inert when fixed) | `kHitSensorInstall` | tested `flow:tray#28..33`, `flow:edge#17..18`; real PawnIO install/UAC = **NC** (DEV wall) |
| `Open LightAPM` last row (activates + closes) | `kRowOpen` | tested `flow:tray#34..37` |
| Header status chip, APM, session time/counts, temps, sensor state, long sensor text, huge numbers | paint | pixels `render:tray/*`; snapshot model `flow:jump#02..11`, `flow:edge#13..21` |
| Topmost rounded popup placement/anchor/capture-loss/Escape/outside click/capture-loss close | `tray_panel.cpp` wndproc | Esc/outside covered `flow:tray#21`, `#35`; real popup placement/z-order/capture = **NC** |
| Live panel poll (200 ms snapshot refresh) + double-open guard | `App::show_quick_panel` | **NC** (message loop/timers); snapshot refresh `flow:jump#12` |

## 4. Hotkeys and shortcuts

| Key | Behaviour | Status |
|---|---|---|
| Ctrl+Shift+O | toggle overlay | `flow:main#25`-adjacent; in-process `WM_HOTKEY` handler tested `flow:main#26..29` family |
| Ctrl+Shift+R | reset session (end manual) | tested `flow:main#29` (activate + hotkey handler), `flow:jump#13` (real reset via tray confirm) |
| Ctrl+Shift+P | pause/resume | tested `flow:main#26..28`, `flow:jump#07..11` |
| Ctrl+Shift+C (config/history?) | handled in `App::on_hotkey` | **pending** (in-process hotkey handler exists; no dedicated flow step for C) |
| Escape in tray panel / confirm | close / cancel confirm only | tested `flow:tray#07`, `#21`, `flow:tray_discard`-equivalent `flow:tray#07..11` |
| Home / PgDn / End / wheel in tray | scroll | tested `flow:tray#15..20` |
| Real OS hotkey registration/delivery (`RegisterHotKey`/WM_HOTKEY) | `app.cpp` | **NC** (OS input; DEV wall removes hotkeys; in-process handler covered) |
| Input hook counting (WH_KEYBOARD_LL/WH_MOUSE_LL, `KeyEdgeFilter`, injected filter) | `platform/input_hook.*`, `input_filter.*` | pure `tests` (`KeyEdgeFilter`, APM decay); real hooks = **NC** (DEV wall, OS hooks) |

## 5. Settings, persistence, messages, app-level

| Surface | Code | Status |
|---|---|---|
| Settings INI (incl. window placement) + history CSV parse/clamp/legacy migration | `core/settings.*`, `storage.*` | pure `tests`; real `%APPDATA%\LightAPM` files = **NC** (user data; flows assert `storage_ok_=false` default-construct) |
| Single-instance mutex, `--minimized/--tray/--silent/--quit/--takeover` | `main.cpp`, `util.*` | **NC** (real process/OS); takeover/FPS handoff pure parts in `tests` |
| FPS ETW monitor / task `LightAPM FPS` / denied → relaunch prompt | `fps_monitor.*`, `fps_task.*` | **NC** (ETW/elevation/task/UAC; DEV wall) |
| CPU temp chain (PawnIO/HWiNFO/OHM/ACPI) | `pawnio_sensor.*`, `hardware_monitor.*`, `sensors.*` | sensor parsing/scoring pure `tests`; real drivers/WMI = **NC** |
| LightLink publish/commands | `platform/lightlink.*` | **NC** (IPC/other app) |
| DEV identity + fail-closed isolation + walls | `platform/util.*`, `app.cpp` | tested `tests` (`test_dev_identity`, 460 checks total); flows run in DEV (`apm_set_dev_mode(true)`) |
| Theme follows Windows (no theme switch/LIVE pill) | `theme.cpp` | NC live theme change; renders cover light/dark 96/144 |
| Blocking alerts/confirmations (native `TaskDialogIndirect`, ComCtl32 6.0 manifest) | `ui/dialog.h`, `app.cpp`, `main.cpp`, `setup.cpp` | **NC** (modal native dialog; harness has no modal pump; DEV blocks relaunch/PawnIO paths) |
| Start-with-Windows Run key | `storage.*` | **NC** (user registry; DEV wall); checkbox inert in DEV tested `flow:main#12` |

## 6. Setup / installer (`src\setup\setup.cpp`, separate `LightAPM-Setup.exe`)

| Surface | Code | Status |
|---|---|---|
| Installer wizard pages, SYSTEM CHECK, Done, uninstall confirm/done, Desktop/Start Menu/Launch/Start with Windows checkboxes (`--startup`/`--no-startup`, off fresh/preserve update), PerMonitorV2 `WM_DPICHANGED` rescale | `src\setup\setup.*` | **pending** (no windowless render/flow harness for the setup exe; `render_windows.cpp` covers main/overlay/tray only) |
| Real elevated install/uninstall (UAC, HKLM, task, shortcuts, payload, `--remove-data`, unattended self-elevation, COM task creation + fixed-path validation, PawnIO `--install-driver`, all-users shortcuts) | `setup.cpp`, `scripts\test_installer.ps1` | **NC** in automated harness; manual local acceptance verified clean old v1.10.4 install -> v1.11.0 update (hash matched, public shortcuts, task Highest, PawnIO 2.2.0.0) |
| Static runtime link guard (`-static`, no libwinpthread/libgcc/libstdc++ imports) | `scripts\build-incremental.ps1` | build-time gate `Assert-NoDynamicRuntimeDlls` on app/tests/render/setup |

## 7. Summary counts (surface rows above)

- rows: 73 (5 pixel-only rows)
- tested: 45
- fails: 0
- NC: 26
- pending: 2
(rows whose Status includes tested / NC / pending; a row can list both a tested part and an NC part)

Honest gaps: visible main Pause/Reset buttons are dormant by layout
(handlers covered via activate/WM_HOTKEY), History view dormant by
contract, overlay drag/right-click and real layered-window presentation,
native tray icon/menu, real hotkey/hook/ETW/PawnIO/LightLink/HKCU Run,
setup executable UI (no harness), and the Ctrl+Shift+C hotkey handler
step (not separately asserted).
