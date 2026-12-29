# LightAPM — Repo Agent Rules

Extends global (`~/.config/opencode/AGENTS.md`) and workspace (`windows_tools/AGENTS.md`).
Read `docs/agents/memory.md` first and update it at task close.

## UI look (mandatory)

**UI look**: read `windows_tools/UI-STANDARD.md` before any UI edit; it overrides older style wording.
Known visual gaps (seen in screenshots; some captures were mid-edit: confirm in code, delete the line if already fixed, fix only when that view is in scope):
- Main window text looks below the 12px minimum (records, options, hotkey footer): measure and apply the type ramp.
- On/off options use checkboxes while the tray uses a toggle: use toggles for settings; keep checkboxes for the overlay item list.

## Purpose and architecture

- Native Win32 C++17 HUD for APM/FPS/sensors; no API hooks or injection; portable.
- `src/core/`: pure logic (`apm_engine`, `input_filter`, `session`, `settings`, `overlay_layout`,
  `sensors`, `format`, `fps_ring`). Keep core Win32-free and testable.
- `src/platform/`: `input_hook`, `storage`, `fps_monitor`/`fps_task` (ETW), `pawnio_sensor`/
  `hardware_monitor`, `util` (DEV identity), `lightlink`.
- `src/ui/`: `main_window`, `overlay`, `tray`, `tray_panel`, `theme`/`text`/`gfx`.
- `src/setup/`: all-users installer/uninstaller (`asInvoker`, elevates itself via UAC).
- `src/tests/`: pure tests (`test_main.cpp`) and windowless render/flow harness
  (`render_windows.cpp`).

## Build, tests, and harness

- Full build/tests: `scripts\build.bat`. Fast iteration without tests: `scripts\build.bat skip-tests`.
- Outputs: `build\LightAPM.exe`, `build\LightAPM-DEV.exe`, `build\LightAPM-tests.exe`,
  `build\test_render.exe`, `build\LightAPM-Setup.exe`. Tests print `TEST_OK <n> checks` or
  `TEST_FAILED`; build ends `BUILD_OK`.
- Harness (windowless, fake state):
  - `build\test_render.exe --render <out_dir> [screen|all]` (default lean light-96;
    `all` = light/dark × 96/144 full matrix, pre-release/visual only).
  - `build\test_render.exe --flows <out_dir> [flow]` (alias `--ux`; flows `tray`, `main`,
    `jump`, `overlay`, `edge`). Print `UX_STEP`, `UX_DONE`, `UX_ALL_DONE`.
- `scripts\test_installer.ps1` installs/uninstalls in temporary dirs; run only with explicit
  permission. `scripts\release-local.ps1` kills LightAPM processes and packages `dist\`;
  local release/install/relaunch is part of the global delivery rule; full GitHub release/
  tag/push requires explicit approval.
- Iteration budget: compile with `scripts\build.bat skip-tests`; after one coherent edit
  batch render ONE affected screen (`build\test_render.exe --render build\qa\renders <screen>`,
  never `all`) and inspect the PNG; run at most ONE targeted `--flows ... <flow>`. Read only
  summary/FAIL lines (`UX_DONE`/`UX_ALL_DONE`/FAIL); do not rerun full matrices or flows
  without a code change; final `release-local` once. Keep paint and hit-test on shared
  geometry constants, size buttons from measured text + padding, and follow `UI-STANDARD.md`; no extra icons or ad-hoc styles.

## DEV sandbox and safety

- DEV detected from `*-DEV.*` name or `--dev` before AUMID/mutex/data paths; identity is
  `LightAPM-DEV` via `src\platform\util.*` (folders, mutex, AUMID, classes, titles).
- Fail-closed in `wWinMain`: abort if isolated folders or DEV mutex cannot be resolved; never
  fall back to productive data.
- DEV walls: no ETW FPS, no `LightAPM FPS` task, no HKCU Run, no PawnIO install, no hotkeys,
  no input hooks, no LightLink, overlay forced hidden, no run-as-admin/UAC. Any new system
  capability must pass through `apm_dev_mode()`.
- Tests/harness never touch productive `%APPDATA%\LightAPM`, HKCU Run, or task `LightAPM FPS`.
  Harness uses a default-constructed `App` (`init()` never called, fake palettes, hidden
  windows, no synthetic input). Never delete productive `%APPDATA%\LightAPM` to make tests pass.
- If a running `LightAPM` locks the build, report the lock; do not kill the user's process.

## Invariants

- APM: one press per up→down transition (auto-repeat ignored); decay τ = 6 s, rolling window
  60 s, 1 Hz samples capped at 300; `current_apm` decays continuously.
- Sessions: relevance requires ≥10 actions and ≥10 s; auto-end idle default 90 s (clamp
  15–600); manual end only `Ctrl+Shift+R` or `Reset session` with inline confirmation;
  live row = last of `history_`, checkpoint every 30 s.
- Persistence: `%APPDATA%\LightAPM\{config.ini,history.csv}`, atomic `.tmp` +
  `MoveFileExW(REPLACE_EXISTING|WRITE_THROUGH)`, max 100 rows, `theme` never persisted,
  legacy 6-field CSV accepted, 0 means temperature unavailable.
- UI: placeholders fixed (`--` does not shift layout), main window never topmost, opacity
  35–100, scale 75–150; Pause/Reset and History are intentionally dormant unless explicitly
  requested. Keep styles centralized in theme/gfx/text helpers.
- FPS only via ETW (DXGI/D3D9/DxgKrnl events); CPU temp chain PawnIO → HWiNFO → OHM/Libre
  WMI → ACPI with `--` fallback. Treat PawnIO binaries and license notices as frozen assets.
- Version: single source `src\app_version.h`; bump also `src\setup\setup.manifest` to
  `<version>.0`; tag must equal `v<version>`.

## Verification and docs

- Update `docs\qa-coverage.md` when adding controls, harness cases, or pending items; never
  report uncovered steps as PASS.
- Keep `docs\agents\memory.md` current; `docs\pending.md` holds open doubts, not normative rules.
