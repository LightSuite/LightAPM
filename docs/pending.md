# Pending doubts (rules purge, 2026-12-27)

- **No separate UI/QA skills exist** in this repo (only `lightapm-engineering` + `lightapm-release`, per `../AGENTS.md` map), although the purge brief assumed UI/QA skill files. Kept current behaviour: UI measures live as the single table in the engineering skill, and QA lives there as a repo-only profile citing the canonical contract in `../AGENTS.md`. Split into separate skills only if the parent session asks.
- **History tabs**: code still contains the dormant History view and its `ID_TAB_HISTORY` handler (`src\ui\main_window.cpp` sets `show_history_=true`), but layout/paint force it hidden. Docs describe it as dormant/unreachable, matching current paint/hit-test behaviour; if the handler is ever wired live, this needs re-verification.
- **`README.md` not purged**: out of the allowed file scope for this purge (only `AGENTS.md`, `skills\**\*.md`, `docs\**\*.md`, `plan*.md`). Not read for rule contradictions beyond links from `AGENTS.md`/skills; a separate pass may be needed.
- No executed plan files (`plan*.md`) were found in the repo.
