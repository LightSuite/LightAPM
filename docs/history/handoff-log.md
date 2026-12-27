# LightAPM - Floating Memory

Short internal handoff between models, chats and sessions. Newest entry first. Add date, commit/tag, files touched, summary, verification and open follow-ups. No secrets or machine-specific data.

Governance: this file is a non-normative log. Only the newest/current handoff entries are operative reading; older entries are history and may describe superseded behavior. Current truth lives in `AGENTS.md`, skills and code — promote any lasting invariant learned here into those files instead of leaving it only in an entry. When entries accumulate, archive superseded ones rather than leaving contradictions in place.

## Current state

- Truth lives in `AGENTS.md`, skills and code. This file records recent verified work and open follow-ups only; it does not restate the spec.

## Open follow-ups

- None recorded yet.

## Recent handoff

<!-- Newest entry first: date, commit/tag, files touched, summary, verification, open follow-ups. -->

## 2026-12-27 - DEV sandbox identity, windowless flows harness, docs dedupe (uncommitted)

- Files: `src\platform\util.*`, `src\main.cpp`, `src\app.cpp`, `src\ui\{main_window,overlay,tray_panel}.*`, `src\tests\test_main.cpp`, `src\tests\render_windows.cpp`, `AGENTS.md`, `skills\lightapm-ui\SKILL.md`, `docs\pending.md`.
- DEV sandbox: centralized pure identity helpers (paths, mutex, classes, AUMID, messages, titles/tray tip) used by `wWinMain` before AUMID/mutex/data; fail-closed checks APPDATA+LOCALAPPDATA DEV folders; existing walls kept (no ETW FPS, no `LightAPM FPS` task, no Run startup, no PawnIO install, no hotkeys/input hook/LightLink/run-as-admin, overlay forced hidden at load, unelevated).
- Tests/harness: `test_dev_identity` now asserts prod and DEV names/paths/mutex/AUMID/titles plus `-DEV.` basename detection; `test_render.exe --flows <dir> [flow]` (alias `--ux`) drives tray/main/jump/overlay/edge with fake state, prints PASS/FAIL per check and writes one PNG per step; `--render` stays 44 PNGs. Harness children set dev mode first; hidden never-shown windows only, no synthetic input.
- Verification: `scripts\build.bat` -> `TEST_OK 460 checks` + `BUILD_OK`; `--render build\qa\renders` -> 44 PNG / 0 failures; `--flows build\qa\flows` -> 15 runs, 414 steps/PNGs, 0 failures. Not verified live (no DEV/GUI launch; phase 2 parent).
- Docs: `AGENTS.md` deduped to one DEV section (8186 B); `skills\lightapm-ui\SKILL.md` documents render + flows commands/coverage/not-covered; `docs\pending.md` stale no-UI-skill doubt replaced with main-window pause/reset layout note.
- Follow-ups: parent phase-2 live check of DEV launch/identity/walls if desired; main window still has no visible Pause/Reset buttons (handlers only).
