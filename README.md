# Niri Settings

A standalone settings application for the [Niri](https://github.com/YaLTeR/niri) Wayland compositor, built with the same **Noctalia UI 5.6.0** C++ library, layout, palette and controls as [Umbriel Settings](https://github.com/zhafribs/umbriel-settings).

The app exposes every setting in the Niri 26.04 configuration language. Numeric, boolean, enum, string, color, preset-size, gradient, list, animation, gesture, recent-window, environment and debug options come from the schema catalog (`niri_settings/schema.py`); a small Python backend feeds KDL state to the C++ UI. The interface mirrors Umbriel Settings: an Overview dashboard, grouped sidebar, page/section search, pinned section shortcuts, visual editors for Displays, Keybinds, Gestures and Animations, card-based rule editors, an Autostart list editor and a Backups page.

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

Search adapts to the page: schema pages show cross-page search results cards
and rows, while Displays, Keybinds, Autostart, Rules & KDL, Gestures, Animations
and Backups filter their own content. The sidebar filters pages and groups by
title, description, keyword, and matching settings. `Advanced` reveals
technical metadata, gradient fields and the Debug section; `Overridden` limits
schema pages to managed or staged settings; `Reset Page` stages page overrides
for removal (or discards pending edits on custom pages).

Niri merges included config files field by field. Booleans written as bare flags in Niri's own syntax (`numlock`, `prefer-no-csd`, `tap`, ...) can only be enabled by an include; there is no explicit `false` syntax. Unchecking one removes it from `niri-settings.kdl`; it becomes disabled only if no earlier config file enables it.

## Pages

| Page | Contents |
| --- | --- |
| Welcome | First-run overview shown only when no managed config or display profile exists yet; explains managed overrides, displays/keybinds, backups, with quick links and a Dismiss button that writes only a state marker |
| Overview | Session summary cards, compositor version, config locations, managed include status, outputs, palette, keybind/backup counts and build details |
| General | CSD preference, screenshot path, hotkey overlay, config notification, clipboard, cursor, Xwayland satellite, switch events (multiline KDL editors) |
| Input | Keyboard/XKB, repeat, touchpad, mouse, trackpoint, trackball, tablet, touch, focus/warp, Mod keys; color/gradient controls and collapsible sections |
| Layout | Gaps, columns, preset widths/heights (reorderable list editor), struts, focus ring, border, shadow, tab indicator, insert hint, blur, overview; color swatches and advanced gradients |
| Gestures | Visual clickable hot-corner desktop preview plus drag-and-drop edge scroll/workspace switch and recent-windows (MRU) settings |
| Animations | Global on/off and slowdown, motion style presets (Snappy/Balanced/Expressive/Niri defaults) and per-animation editors for easing duration/curve, cubic Bézier control points and spring damping-ratio/stiffness/epsilon, with raw KDL fallback for custom shaders |
| System | Environment variables (`KEY=VALUE` list editor) and debug options (Debug section hidden until Advanced) |
| Displays | Draggable arrangement canvas with edge snapping, per-output picture/startup cards, mode Auto max, scale, rotation, position steppers, focus-at-startup, variable refresh rate (off/on/on-demand), backdrop/background colors, per-output hot corners, and saved display profiles keyed by connected monitor set; writes `$XDG_CONFIG_HOME/niri/outputs.kdl` and syncs shared outputs |
| Keybinds | Active keybinds from `~/.config/niri/binds.kdl`, grouped by category with chord badges; search, shortcut recorder (Record / Escape cancels), niri action picker, bind property controls (overlay title or `null`, repeat, allow-when-locked, allow-inhibiting, cooldown), duplicate-chord conflict badges, inline edit card, staged remove/undo, staged add card, validation on Apply; file button opens with GIO |
| Autostart | Separate managed command and shell-command lists with inherited entries, drag reorder, delete and add inputs; writes `spawn-at-startup` / `spawn-sh-at-startup` nodes |
| Rules & KDL | Tabbed Window rules / Layer rules / Workspaces page with open-window and layer-surface pickers, a rule builder (match fields, open-floating/maximized/fullscreen, place-within-backdrop, opacity), managed block cards (multiline KDL editor, duplicate, reorder, delete), inherited rules from config.kdl with Copy to managed |
| Config files | Include tree and companion files with Loaded/Editable badges; multiline editor for writable files, read-only for Nix-store symlinks; Save validates the file and combined config, backs up and reloads |
| Import & Export | Export managed overrides, keybinds, outputs and display profiles to one JSON bundle; import previews changed/new files and profile count before Confirm import, with backup and rollback validation |
| Check | Read-only checks: `niri validate` result, managed/outputs/binds include problems, unloaded `.kdl` files, duplicate keybind chords, and missing programs referenced by keybinds or startup commands, each with a fix hint |
| Backups | Timestamped snapshots (newest 30 per file) with unified **Diff** preview against the current file, Restore/undo or two-step Delete |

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
PYTHONPATH="$PWD" python3 -m niri_settings --check        # add --json for machine output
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

The arrangement canvas shows logical output sizes and supports drag-to-move with edge snapping; the selected output is highlighted across the page. Per-output cards expose `Enabled`, mode/refresh (with **Auto max** for the highest refresh at the current resolution), scale, rotation/flip, position steppers, focus-at-startup, variable refresh rate (off/on/on-demand), backdrop/background colors and per-output hot corners. **Display profiles** save the current setup under a name; Apply is enabled when the same set of monitors (matched by make/model/serial when available, else connector) is connected. Profiles saved with **Auto-switch** enabled are applied by a small detached watcher when that monitor set is plugged in or unplugged (it starts when the app opens and exits after the last auto profile is removed). The app writes output blocks, reloads Niri's configuration, and then runs the `nixos-btw` helper `niri-output-save` to copy the live output state into the shared per-machine `outputs.local.toml` (used by Umbriel and Niri Displays). Live Niri IPC changes (`niri msg output`) are not used, so values persist across reloads and restarts.

## Check

The **Check** page (and `python3 -m niri_settings --check [--json]`, exit status 1 on errors) runs read-only diagnostics: `niri validate` on `config.kdl`, include problems for the managed file, `binds.kdl` and `outputs.kdl`, unloaded sibling `.kdl` files, duplicate keybind chords, and programs referenced by `spawn`/`spawn-sh`/`spawn-at-startup` that are missing from `PATH`. Each finding includes a fix hint. No files are changed from this page.

## Transfer bundles

**Import & Export** writes/reads a JSON bundle containing `managed` (`niri-settings.kdl`), `binds` (`binds.kdl`), `outputs` (`outputs.kdl`) and `display_profiles`. Export never includes `config.kdl` (usually Nix-generated). Import always previews the bundle first; Confirm import validates each changed file, backs it up, writes atomically, validates the combined config, reloads Niri, and rolls back on validation failure.

## Notes

- The catalog is pinned to Niri 26.04's configuration schema.
- Window rules, layer rules, named workspaces and autostart are edited as KDL blocks/lists and checked by `niri validate` before saving. Inherited entries from `config.kdl` are shown read-only beside managed blocks, and managed rules can be copied from inherited definitions.
- Keybinds live in `~/.config/niri/binds.kdl` (seeded from the Nix-rendered default on first activation) because Niri rejects duplicate `binds` blocks; Niri Settings edits and validates that file directly.
- No network access and no data collection.
