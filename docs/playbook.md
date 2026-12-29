# Playbook — LightAPM

Dated learnings and findings from iterations to avoid repeating mistakes.
Newest first; one entry per line, 1-2 lines max: `- YYYY-MM-DD — finding/lesson`.

- 2026-12-29 — Resolve `TaskDialogIndirect` dynamically via `LoadLibraryW(L"comctl32.dll")` (activation context + MessageBox fallback); hard-importing it crashes manifest-less harness exes at load with STATUS_ENTRYPOINT_NOT_FOUND.
