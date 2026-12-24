# Niri Settings

A standalone settings application for the [Niri](https://github.com/YaLTeR/niri) Wayland compositor, built with the same **Noctalia UI 5.6.0** C++ library, layout, palette and controls as [Umbriel Settings](https://github.com/zhafribs/umbriel-settings).

The app exposes every setting in the Niri 26.04 configuration language. Numeric, boolean, enum, string, color, preset-size, gradient, list, animation, gesture, recent-window, environment and debug options come from the schema catalog (`niri_settings/schema.py`); a small Python backend feeds KDL state to the C++ UI. Displays, active keybinds, autostart and KDL-only sections (window rules, layer rules, named workspaces) are included on dedicated pages.

## Managed configuration contract

The app writes a sparse KDL fragment:

```
$XDG_CONFIG_HOME/niri/niri-settings.kdl
```

Include it **last** from your main config so its values override earlier includes:

```kdl
include "niri-settings.kdl" optional=true
```

For example, in `~/.config/niri/config.kdl` after `binds`, `window-rule`, `include "outputs.kdl"`, etc.

Apply flow:

1. Edits are staged and autosaved as a draft under
   `$XDG_STATE_HOME/niri-settings/draft.json`; closing the window keeps them for
   the next launch (a banner confirms when a draft is restored). Ctrl+S opens
   review, then confirms Apply.
2. **Apply** generates the managed KDL file and validates a temporary candidate with `niri validate -c`.
3. The current managed file (and outputs file when changed) is backed up under
   `$XDG_STATE_HOME/niri-settings/backups/`.
4. The candidate is written atomically.
5. `niri msg action load-config-file` reloads the compositor.

On the Displays page, pending display-only changes can be tested with **Try**
instead of Apply. Try arms a 30-second detached rollback watcher, applies the
output changes without touching the shared output-save state, and shows
**Keep** / **Go back** controls. Leaving the trial unanswered restores the
previous `outputs.kdl` automatically and reloads Niri; Keep runs the shared
`niri-output-save` sync.

The **Backups** page lists timestamped snapshots from
`$XDG_STATE_HOME/niri-settings/backups/`, with Restore (reloads Niri, and
re-syncs shared outputs when `outputs.kdl` is restored) and two-step Delete.
Ctrl+R reloads files from disk and Ctrl+F focuses search. Displays and Keybinds
refresh live every 1.5 seconds while there are no pending edits.

Niri merges included config files field by field. Booleans written as bare flags in Niri's own syntax (`numlock`, `prefer-no-csd`, `tap`, ...) can only be enabled by an include; there is no explicit `false` syntax. Unchecking one removes it from `niri-settings.kdl`; it becomes disabled only if no earlier config file enables it.

## Pages

| Page | Contents |
| --- | --- |
| General | CSD preference, screenshot path, hotkey overlay, config notification, clipboard, cursor, Xwayland satellite, switch events |
| Input | Keyboard/XKB, repeat, touchpad, mouse, trackpoint, trackball, tablet, touch, focus/warp, Mod keys |
| Layout | Gaps, columns, preset widths/heights, struts, focus ring, border, shadow, tab indicator, insert hint, blur, overview |
| Gestures | Drag-and-drop edge scroll/workspace switch, hot corners, recent-windows (MRU) |
| Animations | Global on/off and slowdown, per-animation KDL bodies |
| System | Environment variables and all debug options |
| Displays | Per-output enabled, mode/refresh, scale, transform, position, focus-at-startup; writes `$XDG_CONFIG_HOME/niri/outputs.kdl` and syncs shared outputs |
| Keybinds | Active keybinds from `~/.config/niri/binds.kdl`, grouped by category; search, edit chord/action, remove, or stage a new binding (validated with `niri validate` on Apply); header button opens the file with GIO |
| Autostart | Managed `spawn-at-startup` and `spawn-sh-at-startup` entries |
| Rules & KDL | Managed `window-rule`, `layer-rule`, `workspace` blocks |
| Backups | Timestamped snapshots of managed/outputs/keybind files; restore or delete |

The full setting catalog is listed in [docs/SETTINGS.md](docs/SETTINGS.md) and can be printed with:

```sh
niri-settings --list-settings
niri-settings --list-settings --json
```

## Build and run

With Nix:

```sh
nix build .#niri-settings
./result/bin/niri-settings
# or install into the user profile
./build-nix.sh
```

Development shell:

```sh
nix develop
meson setup build
meson compile -C build
./build/niri-settings
```

Backend/CLI checks:

```sh
PYTHONPATH="$PWD" python3 -m niri_settings --self-test
PYTHONPATH="$PWD" python3 -m niri_settings --list-settings
```

CLI options:

```
--config <path>    Niri config.kdl path (default ~/.config/niri/config.kdl)
--managed <path>   Managed fragment path (default ~/.config/niri/niri-settings.kdl)
--outputs <path>   Live output include path (default ~/.config/niri/outputs.kdl)
--page <id>        Open a page (General, Input, Layout, Displays, ...)
--scale <n>        UI scale, 0.5 through 4.0
```

The UI is a C++ executable built against the vendored `vendor/noctalia-ui` (Noctalia 5.6.0) and mirrors Noctalia Settings' header, sidebar, cards, filter row, controls and Material 3 palette (read from `~/.config/niri/noctalia-palette.json`). By default it follows Noctalia's `accessibility.ui_scale`; `--scale` or `NIRI_SETTINGS_SCALE` overrides it. `niri-settings-backend` is an internal Python helper that owns the KDL parser/writer and `niri validate` integration.

## Displays

The Displays page queries `niri msg --json outputs` and edits output blocks directly in `$XDG_CONFIG_HOME/niri/outputs.kdl`. That file must be included from `config.kdl` (optional include):

```kdl
include "outputs.kdl" optional=true
```

The app writes output blocks, reloads Niri's configuration, and then runs the `nixos-btw` helper `niri-output-save` to copy the live output state into the shared per-machine `outputs.local.toml` (used by Umbriel and Niri Displays). Live Niri IPC changes (`niri msg output`) are not used, so values persist across reloads and restarts.

## Notes

- The catalog is pinned to Niri 26.04's configuration schema.
- Window rules, layer rules, named workspaces and autostart are edited as KDL blocks and checked by `niri validate` before saving.
- Keybinds live in `~/.config/niri/binds.kdl` (seeded from the Nix-rendered default on first activation) because Niri rejects duplicate `binds` blocks; Niri Settings edits and validates that file directly.
- No network access and no data collection.
