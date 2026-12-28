---
name: lightapm-ui
description: Mandatory LightAPM UI/visual-verification rules. Read before any change to windows, layout, fonts, colors, overlay or tray panel painting.
---

# LightAPM UI Rules

Canonical for LightAPM UI/visual verification. UI measures and contracts live in `skills\lightapm-engineering\SKILL.md` (UI table) — not restated here. QA method (phases, Safe testing, elevated `PrintWindow` capture): workspace `windows_tools\AGENTS.md` — not restated here.

## Visual verification (mandatory)

- Windowless renders (phase 1, no live instance): `build\test_render.exe --render build\qa\renders` (tests only, gitignored) paints the real main-window, overlay and tray-panel code with fake in-memory state and writes 44 PNGs at light/dark × 96/144 DPI; it fails if text does not rasterize or an image is blank. Lean/optional: use DEV or at most 1-2 changed-surface captures/PNGs when useful; renders are self-check/debug/pre-release tools, never per-iteration/pixel-sweep requirements (full matrix pre-release only); report "not visually verified" without a reviewed capture.
- Covered render screens/cases are listed in `kCases` in `src\tests\render_windows.cpp` (`main` empty/active/paused-extreme/admin, `overlay` bar/bar-paused-unavailable/box-all, `tray` normal/paused-sensor-missing/confirm-reset/idle-scrolled).
- PNG renders are lossless-compressed; pixel assertions are against decoded pixels.
- Windowless flows (phase 1): `build\test_render.exe --flows build\qa\flows [flow]` (alias `--ux`) drives the real MainWindow/Overlay/tray-panel hit-test, handlers and logic with fake in-memory state. Every check prints `UX_STEP flow=<f> n=<NN> PASS|FAIL <label>` and writes one PNG `<flow>-s<NN>-<label>-<light|dark>-<96|144>.png`; summary lines `UX_DONE ... steps=<n> pngs=<n> failures=0` and `UX_ALL_DONE ran=<n> failures=0`. It fails on any assertion or missing/blank PNG. No visible window is shown and no synthetic OS input is sent: main handlers are called directly on a hidden window, the tray panel is a hidden HWND driven by `SendMessageW`, the overlay renders into its own DIB; dev mode is set first and App is default-constructed (`storage_ok_ = false`), so everything is in-memory.
- Covered flows (run at light-96, dark-96 and light-144; 5 flows × 3 variants):
  - `main`: hit map; Keyboard/Mouse/Ignore-injected toggles (and press-drag cancel); Start-with-Windows inert under DEV; Click-through/Box/Anchor cycle skipping Free/Hide-Show overlay; FPS item on/off only while hidden; pause/resume via in-process `WM_HOTKEY` and `activate(ID_PAUSE)`; reset via `activate(ID_RESET)` and hotkey; all non-FPS item toggles roundtrip; arrow up/down + disabled end arrow; drag reorder 0→2 and capture-loss cancel; opacity/size sliders drag, clamps (35–100, 75–150), snap-5, capture-loss and wheel/keyboard inert; idle cycle full wrap 90→…→600→30→90; admin pill hit/cancel/disabled-elevated and DEV no-op click; right-click no-op; Overlay Reset; Clear disabled after clear.
  - `tray`: open hidden; overlay toggle click; Reset confirm (Esc cancels confirm only, wheel ignored, No cancels, press-No-release-Yes does not reset, Yes resets once, disabled inert); Refresh; wheel/Home/PgDn/End scroll; Esc closes; elevated Admin row not clickable; Admin row calls callback and closes; sensor Install pill only when installable; Open release-outside closes without activating and proper click activates.
  - `jump`: cross-surface consistency main↔tray↔overlay (overlay toggle, pause state, tray refresh, real reset through tray confirm, main toggle after reset).
  - `overlay`: default bar; all 10 items + extreme values (8888/100%/100°C/FPS 144); box all items; scale max/min; opacity min; paused + unavailable cache; single-item bar; two-item reorder.
  - `edge`: empty state/hit map/Clear inert/pause/reset no-op/DEV admin no-op/all items disabled + Reset restores; extreme main values/settings; empty tray idle (no reset, wheel no-op, Esc); extreme tray (huge numbers, long sensor text, Install pill, confirm Yes, Esc); elevated admin inert; short-height wheel clamp.
- Not covered by the flows (never faked PASS): anything needing a visible window or real OS delivery — `PrintWindow`/live capture, OS `WM_HOTKEY` delivery, tray icon bitmap/tooltip, modal UAC/`MessageBox` prompts, real mouse capture/clipping, ETW/PawnIO/LightLink/HKCU Run effects, the dormant History view, the setup/installer executable, and a visible main-window Pause/Reset-session button (main layout has no rect for `ID_PAUSE`/`ID_RESET`; their hotkey/activate handlers and the tray Reset confirm are covered instead). Real windows must still be captured with `PrintWindow` and inspected (main, overlay, tray panel) for spacing, alignment, fonts, colors and text hierarchy at phase-2 before claiming live visual verification.
- Paint is DirectWrite text over a GDI Canvas DIB (`src\ui\text.cpp`/`gfx.cpp`); the overlay additionally renders outlined glyphs into a premultiplied DIB for `UpdateLayeredWindow`. Text only rasterizes after `text_init()` — the harness probes a known string and fails loudly when no glyphs are drawn.


## Coverage inventory

Every window/page/dialog/button/menu/shortcut listed from code with its status (probado / falla / no cubrible / pendiente) and code/harness reference: `docs\qa-coverage.md`. Keep it updated when a control or harness item is added; it is a reference map, not a per-iteration ritual.
