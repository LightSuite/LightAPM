# Pending doubts — LightAPM

- **Main window Pause / Reset controls**: `MainWindow::activate` handles `ID_PAUSE`/`ID_RESET`, but `layout()`/`paint()` define no rects/labels; hotkeys and tray Reset confirm are covered, no clickable main-window button exists.
- **History tabs**: dormant History view and `ID_TAB_HISTORY` handler exist, but layout/paint keep it hidden; re-verify if wired live.
