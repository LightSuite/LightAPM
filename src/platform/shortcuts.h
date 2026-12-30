#pragma once

enum class ShortcutKind {
    Desktop,
    StartMenu,
};

// Per-user shortcut state (user shortcut or the installer's all-users
// shortcut). DEV builds are read-only/blocked and report no shortcut.
bool shortcut_is_enabled(ShortcutKind kind);

// Create or remove the current user's shortcut; disabling also tries to remove
// the app's all-users shortcut when permission allows. No-op in DEV.
bool shortcut_set(ShortcutKind kind, bool enabled);
