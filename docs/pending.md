# Pending doubts (rules purge, 2026-12-27)

- **Main window Pause / Reset session controls**: `MainWindow::activate` still handles `ID_PAUSE` and `ID_RESET`, but `layout()`/`paint()` define no rects or labels for them (only hotkeys `Ctrl+Shift+P/R` and the tray panel `Reset session` confirm reach pause/reset). The flows harness covers the hotkey/activate handlers and tray confirm; a clickable main-window button is not covered because none exists. Add controls or remove the dormant IDs only if the parent asks.
- **History tabs**: code still contains the dormant History view and its `ID_TAB_HISTORY` handler (`src\ui\main_window.cpp` sets `show_history_=true`), but layout/paint force it hidden. Docs describe it as dormant/unreachable, matching current paint/hit-test behaviour; if the handler is ever wired live, this needs re-verification.
- **`README.md` not purged**: out of the allowed file scope for the rules purge (only `AGENTS.md`, `skills\**\*.md`, `docs\**\*.md`, `plan*.md`). Not read for rule contradictions beyond links from `AGENTS.md`/skills; a separate pass may be needed.
- No executed plan files (`plan*.md`) were found in the repo.
