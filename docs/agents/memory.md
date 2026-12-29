# Agent Memory — LightAPM

Floating memory: newest entries first. Format: `date | user intent | summary of work done | commit`.
Keep at most 30 entries; archive older entries under `docs/agents/history/`.

- 2026-12-29 | Idempotent Release workflow publish | `release.yml` now checks `gh release view`; existing release is updated (`edit` title + `upload --clobber`), otherwise created with generated notes; moved v1.11.1 tag to fix commit (rerun replays original SHA), Release run green, release republished, 4 assets + SHA-256 verified | 9573042
- 2026-12-29 | Resolution-adaptive main window layout (v1.11.1) | Added core `resolve_ui_dpi` (drives effective UI DPI/fonts/geometry from real monitor DPI + work area, honoring OS scaling, growing on 2K/4K, clamped to fit 1080p/768p notebooks); `MainWindow` resyncs on DPI, display, work-area and monitor changes; released v1.11.1 | v1.11.1
- 2026-12-28 | v1.11.0 public release | Release build/tests/package + publish v1.11.0 assets | pending
- 2026-12-28 | Updates & Devices final polish | Single adaptive update action (ID_UPDATE_ACTION: Check for updates > Download & Install > Downloading/Verifying/Installing, disabled while busy); two stacked update/PawnIO rows with measured right-aligned buttons + wider ellipsized status; removed elevated-pill check icon; TEST_OK 480, render main 6/0 (light-96), flow main 54/0 | pending
- 2026-12-28 | Updates & Devices one-row actions | Rearranged Options update/PawnIO action buttons side-by-side in one row with measured widths, left stacked status lines ellipsized before buttons, synced hit rects; added `render:main/updates|updates-long`; full render 52/0, flow main 54/0, tests 480 | pending
- 2026-12-28 | In-app updater, UAC-less admin handoff, clean install, LightAPO style | Added release parser + WinHTTP/BCrypt updater (check > download > SHA-256 sidecar > elevated setup/portable), task-based no-UAC update handoff, setup unattended self-elevation + COM task + driver step + all-users shortcuts, static build guard, PawnIO repair/readiness UI; Options/Updates & Devices restyled to LightAPO type scale/spacing and measured admin pill. Tests TEST_OK 480, render 44/0, flows 54/0 (main) | pending
- 2026-12-28 | Docs/harness sweep | Removed legacy handoff/archive docs; trimmed pending; baseline green: TEST_OK 460, render failures=0, UX_ALL_DONE ran=5 failures=0 | pending
- 2026-12-27 | Create repo-specific agent rules after global rules reset | Added `AGENTS.md` and `docs/agents/memory.md`; legacy handoff docs removed later | pending
