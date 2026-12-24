"""JSON bridge between the C++ Noctalia UI and the Niri config backend."""
from __future__ import annotations

import copy
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any

from . import config, kdl
from . import profiles as display_profiles
from .schema import SETTINGS, Setting

PAGE_META = [
    ("Overview", "Overview", "settings", "Compositor status, configuration locations, connected displays and theme source", ""),
    ("General", "General", "adjustments", "Compositor, cursor, Xwayland, notifications, switch events", "Session"),
    ("Input", "Input", "keyboard", "Keyboard, pointer devices, touch, tablet, focus, Mod keys", "Session"),
    ("Layout", "Layout", "layout", "Gaps, columns, focus ring, border, shadow, tabs, blur, overview", "Session"),
    ("Gestures", "Gestures", "mouse-2", "Edge scroll, workspace switch, hot corners, recent windows", "Session"),
    ("Animations", "Animations", "sparkles", "Global animation state, slowdown, per-animation motion", "Session"),
    ("Displays", "Displays", "device-desktop", "Modes, scaling, rotation, arrangement, startup focus", "Configuration"),
    ("Keybinds", "Keybinds", "keyboard", "Active keybinds from the Niri config", "Configuration"),
    ("Autostart", "Autostart", "rocket", "Managed spawn-at-startup commands", "Configuration"),
    ("KDL", "Rules & KDL", "window", "Window/layer rules and named workspace blocks", "System"),
    ("System", "System", "settings", "Environment variables and debug options", "System"),
    ("Files", "Config files", "file-text", "Inspect and edit included config files and companion KDL", "System"),
    ("Transfer", "Import & Export", "arrow-back-up", "Export or import settings and display profiles with preview", "System"),
    ("Check", "Check", "check", "Missing programs, duplicate shortcuts, include problems and config validation", "System"),
    ("Backups", "Backups", "history", "Restore or delete timestamped configuration backups", "System"),
]
TRANSFORMS = ["normal", "90", "180", "270", "flipped", "flipped-90", "flipped-180", "flipped-270"]

RAW_OPTIONS = [
    ("KDL", "Window rules", "raw.window-rule", "Window rules KDL", "window-rule"),
    ("KDL", "Layer rules", "raw.layer-rule", "Layer rules KDL", "layer-rule"),
    ("KDL", "Workspaces", "raw.workspace", "Workspace blocks KDL", "workspace"),
]
RAW_RULE_KEYS = ("window-rule", "layer-rule", "workspace")


def ui_kind(setting: Setting) -> tuple[str, bool]:
    kind = setting.kind
    if kind == "bool":
        return "bool", True
    if kind == "int":
        return "int", True
    if kind == "optional_int":
        return "int", False
    if kind == "float":
        return "float", True
    if kind == "optional_float":
        return "float", False
    if kind == "enum":
        return "enum", True
    if kind == "optional_enum":
        return "enum", False
    if kind == "color":
        return "color", True
    if kind == "optional_color":
        return "color", False
    if kind in ("preset_list", "string_list", "repeated_child"):
        return "string_array", True
    if kind == "float_list":
        return "float_array", True
    if kind == "map":
        return "string_array", False
    if kind in ("optional_string", "percent", "gradient", "children_raw", "kdl_children"):
        return "string", False
    return "string", True


def ui_value(setting: Setting, value: Any) -> Any:
    if setting.kind == "map":
        if isinstance(value, dict):
            return [f"{key}={val}" for key, val in value.items()]
        return []
    if setting.kind == "bool":
        return bool(value)
    if setting.kind in ("int", "optional_int"):
        return None if value is None else int(value)
    if setting.kind in ("float", "optional_float"):
        return None if value is None else float(value)
    if setting.kind in ("preset_list", "string_list", "repeated_child", "float_list"):
        return list(value or [])
    if setting.kind == "optional_enum":
        return None if value in (None, "") else str(value)
    if value is None:
        return None
    return str(value)


def option_json(setting: Setting) -> dict[str, Any]:
    type_name, has_default = ui_kind(setting)
    entry: dict[str, Any] = {
        "path": setting.key,
        "type": type_name,
        "has_default": has_default,
        "page": setting.page,
        "section": setting.section,
        "label": setting.label,
        "description": setting.description,
        "niri_kind": setting.kind,
        "form": setting.form,
        "unit": setting.unit,
        "placeholder": setting.placeholder,
    }
    if setting.kind == "map":
        entry["placeholder"] = "KEY=VALUE"
    elif setting.kind == "percent":
        entry["placeholder"] = "30%"
    elif setting.kind == "screenshot":
        entry["placeholder"] = "leave empty to disable saving"
    if setting.choices:
        entry["values"] = list(setting.choices)
    if setting.min is not None:
        entry["min"] = setting.min
    if setting.max is not None:
        entry["max"] = setting.max
    if has_default:
        default = setting.default
        if setting.kind == "map":
            default = []
        entry["default"] = ui_value(setting, default)
    return entry


PALETTE_DEFAULTS: dict[str, str] = {
    "primary": "#cbbeffff",
    "on_primary": "#32285eff",
    "primary_container": "#493e76ff",
    "on_primary_container": "#e6deffff",
    "secondary": "#cac3dcff",
    "on_secondary": "#322e41ff",
    "secondary_container": "#484458ff",
    "on_secondary_container": "#e6dff9ff",
    "tertiary": "#edb8cbff",
    "on_tertiary": "#492534ff",
    "tertiary_container": "#623b4bff",
    "on_tertiary_container": "#ffd9e5ff",
    "error": "#ffb4abff",
    "on_error": "#690005ff",
    "error_container": "#93000aff",
    "on_error_container": "#ffdad6ff",
    "surface": "#141318ff",
    "on_surface": "#e6e1e9ff",
    "on_surface_variant": "#c9c4d0ff",
    "surface_container_low": "#1c1b20ff",
    "surface_container": "#201f24ff",
    "surface_container_high": "#2b292fff",
    "surface_container_highest": "#36343aff",
    "outline_variant": "#48454eff",
    "shadow": "#000000ff",
    "scrim": "#000000ff",
    "hover": "#623b4bff",
    "on_hover": "#ffd9e5ff",
}


def _hex8(value: Any, fallback: str) -> str:
    if not isinstance(value, str) or not value.startswith("#"):
        return fallback
    body = value[1:]
    if len(body) == 6 and all(c in "0123456789abcdefABCDEF" for c in body):
        return "#" + body.lower() + "ff"
    if len(body) == 8 and all(c in "0123456789abcdefABCDEF" for c in body):
        return "#" + body.lower()
    return fallback


def _normalize_palette(colors: dict[str, Any]) -> dict[str, str]:
    return {key: _hex8(colors.get(key), fallback) for key, fallback in PALETTE_DEFAULTS.items()}


def noctalia_ui_scale() -> float:
    import tomllib

    state_home = Path(os.environ.get("XDG_STATE_HOME") or Path.home() / ".local" / "state")
    for path in (
        state_home / "noctalia" / "settings.toml",
        config.config_home() / "noctalia" / "config.toml",
    ):
        if not path.exists():
            continue
        try:
            with path.open("rb") as handle:
                document = tomllib.load(handle)
            accessibility = document.get("accessibility")
            if isinstance(accessibility, dict):
                value = accessibility.get("ui_scale")
                if isinstance(value, (int, float)) and value > 0:
                    return float(value)
        except Exception:
            pass
    return 1.0


def colors_json() -> dict[str, Any]:
    # Noctalia's niri_settings user template renders Niri's own full Material 3
    # palette here; the app does not depend on Umbriel's palette file.
    palette_file = config.config_home() / "niri" / "noctalia-palette.json"
    if palette_file.exists():
        try:
            decoded = json.loads(palette_file.read_text(encoding="utf-8"))
            if isinstance(decoded, dict) and ("surface" in decoded or "primary" in decoded):
                return _normalize_palette(decoded)
        except Exception:
            pass
    return dict(PALETTE_DEFAULTS)


def display_options(outputs: list[dict[str, Any]]) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    options: list[dict[str, Any]] = []
    values: dict[str, Any] = {}
    for output in outputs:
        name = output["name"]
        section = output.get("description") or name
        prefix = f"display.{name}"
        options.append(
            {
                "path": f"{prefix}.enabled",
                "type": "bool",
                "has_default": True,
                "default": True,
                "page": "Displays",
                "section": section,
                "label": "Enabled",
                "description": "Enable this output",
                "niri_kind": "bool",
                "form": "display",
            }
        )
        values[f"{prefix}.enabled"] = bool(output.get("enabled", True))

        mode_choices = []
        for mode in output.get("modes") or []:
            if not isinstance(mode, dict):
                continue
            mode_choices.append(
                f"{int(mode.get('width', 0))}x{int(mode.get('height', 0))}@{float(mode.get('refresh_rate', 0)) / 1000:.3f}"
            )
        current_mode = output.get("mode") or ""
        if current_mode and current_mode not in mode_choices:
            mode_choices.insert(0, current_mode)
        if not mode_choices:
            mode_choices = [current_mode] if current_mode else []
        options.append(
            {
                "path": f"{prefix}.mode",
                "type": "enum",
                "has_default": True,
                "default": current_mode or (mode_choices[0] if mode_choices else ""),
                "values": mode_choices,
                "page": "Displays",
                "section": section,
                "label": "Mode / refresh rate",
                "description": "Resolution and refresh rate",
                "niri_kind": "enum",
                "form": "display",
            }
        )
        values[f"{prefix}.mode"] = current_mode
        options.append(
            {
                "path": f"{prefix}.scale",
                "type": "float",
                "has_default": True,
                "default": 1.0,
                "min": 0.25,
                "max": 10.0,
                "page": "Displays",
                "section": section,
                "label": "Scale",
                "description": "Output scale factor",
                "niri_kind": "float",
                "form": "display",
            }
        )
        values[f"{prefix}.scale"] = float(output.get("scale", 1.0))
        options.append(
            {
                "path": f"{prefix}.transform",
                "type": "enum",
                "has_default": True,
                "default": "normal",
                "values": TRANSFORMS,
                "page": "Displays",
                "section": section,
                "label": "Transform",
                "description": "Rotation / flip",
                "niri_kind": "enum",
                "form": "display",
            }
        )
        values[f"{prefix}.transform"] = output.get("transform", "normal")
        for field, label, default in (("x", "Position X", 0), ("y", "Position Y", 0)):
            options.append(
                {
                    "path": f"{prefix}.{field}",
                    "type": "int",
                    "has_default": True,
                    "default": default,
                    "min": -100000,
                    "max": 100000,
                    "page": "Displays",
                    "section": section,
                    "label": label,
                    "description": "Global output position in logical pixels",
                    "niri_kind": "int",
                    "form": "display",
                }
            )
            values[f"{prefix}.{field}"] = int(output.get(field, default))
        options.append(
            {
                "path": f"{prefix}.focus_at_startup",
                "type": "bool",
                "has_default": True,
                "default": False,
                "page": "Displays",
                "section": section,
                "label": "Focus at startup",
                "description": "Focus this output when Niri starts",
                "niri_kind": "bool",
                "form": "display",
            }
        )
        extra_options = [
            (
                "vrr",
                "Variable refresh rate",
                "enum",
                ["off", "on", "on-demand"],
                "off",
                "Adaptive sync: off, always on, or on demand for VRR window rules.",
            ),
            (
                "backdrop_color",
                "Backdrop color",
                "color",
                None,
                None,
                "Color behind workspaces and the overview for this output.",
            ),
            (
                "background_color",
                "Background color",
                "color",
                None,
                None,
                "Workspace background color for this output.",
            ),
            (
                "hot_corners",
                "Hot corners",
                "enum",
                ["inherit", "off", "all", "top-left", "top-right", "bottom-left", "bottom-right"],
                "inherit",
                "Override the global hot corners for this output.",
            ),
        ]
        for field, label, type_name, choices, default, description in extra_options:
            option: dict[str, Any] = {
                "path": f"{prefix}.{field}",
                "type": type_name,
                "has_default": default is not None,
                "page": "Displays",
                "section": section,
                "label": label,
                "description": description,
                "niri_kind": "optional_color" if type_name == "color" else type_name,
                "form": "display",
            }
            if default is not None:
                option["default"] = default
            if choices is not None:
                option["values"] = list(choices)
            if type_name == "color":
                option["placeholder"] = "#rrggbb"
            options.append(option)
            values_value = output.get(field, default)
            if field == "backdrop_color" or field == "background_color":
                values_value = values_value or None
            values[f"{prefix}.{field}"] = values_value
        values[f"{prefix}.focus_at_startup"] = bool(output.get("focus_at_startup", False))
    return options, values


def binds_path(config_path: Path) -> Path:
    return config_path.parent / "binds.kdl"


def _brace_delta(line: str) -> int:
    delta = 0
    in_string = False
    escaped = False
    for char in line:
        if in_string:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                in_string = False
            continue
        if char == '"':
            in_string = True
        elif char == "{":
            delta += 1
        elif char == "}":
            delta -= 1
    return delta


def parse_bind_categories(text: str, count: int) -> list[str]:
    categories: list[str] = []
    current = "Keybinds"
    depth = 0
    for raw_line in text.splitlines():
        stripped = raw_line.strip()
        comment = re.match(r'//\s*#"(.*)"\s*$', stripped)
        if comment:
            current = comment.group(1)
            continue
        if not stripped or stripped.startswith("//"):
            continue
        before = depth
        if before == 1 and not stripped.startswith("}"):
            categories.append(current)
        depth += _brace_delta(stripped)
    while len(categories) < count:
        categories.append("Keybinds")
    return categories[:count]


def serialize_binds_file(binds_node: kdl.Node, categories: list[str]) -> str:
    lines = ["binds {"]
    last_category: str | None = None
    for index, child in enumerate(binds_node.children):
        category = categories[index] if index < len(categories) else "Keybinds"
        if category != last_category:
            lines.append(f'    // #"{category}"')
            last_category = category
        lines.append("    " + kdl.serialize_node(child, inline=True))
    lines.append("}")
    return "\n".join(lines) + "\n"


def active_keybinds(config_path: Path) -> list[dict[str, Any]]:
    path = binds_path(config_path)
    categories: list[str] = []
    if path.exists():
        try:
            text = path.read_text(encoding="utf-8")
            nodes = kdl.parse(text)
        except Exception:
            return []
        binds_nodes = [node for node in nodes if node.name == "binds"]
        bind_count = sum(len(node.children) for node in binds_nodes)
        categories = parse_bind_categories(text, bind_count)
    else:
        if not config_path.exists():
            return []
        try:
            nodes = kdl.load_with_includes(config_path)
        except Exception:
            return []
    binds: list[dict[str, Any]] = []
    bind_index = 0
    for node in nodes:
        if node.name != "binds":
            continue
        for chord in node.children:
            action = "; ".join(kdl.serialize_node(child, inline=True) for child in chord.children)
            title = chord.props.get("hotkey-overlay-title")
            title_text = title if isinstance(title, str) else ""
            description = f"{title_text} · {action}" if title_text else action
            category = categories[bind_index] if bind_index < len(categories) else "Keybinds"
            binds.append(
                {
                    "category": category,
                    "chord": chord.name,
                    "action": action,
                    "description": description,
                    "props": dict(chord.props),
                }
            )
            bind_index += 1
    return binds


def niri_actions() -> list[dict[str, str]]:
    try:
        result = config.run_command(["niri", "msg", "action"], timeout=5)
    except Exception:  # noqa: BLE001
        return []
    text = result.stderr or result.stdout
    actions: list[dict[str, str]] = []
    in_actions = False
    lines = text.splitlines()
    for index, line in enumerate(lines):
        if line.strip() == "Actions:":
            in_actions = True
            continue
        if not in_actions:
            continue
        if line.startswith("  ") and not line.startswith("    ") and line.strip():
            name = line.strip()
            description = ""
            if index + 1 < len(lines) and lines[index + 1].startswith("        "):
                description = lines[index + 1].strip()
            actions.append({"name": name, "description": description})
    return actions


def niri_windows() -> list[dict[str, Any]]:
    try:
        result = config.run_command(["niri", "msg", "--json", "windows"], timeout=5)
        raw = json.loads(result.stdout) if result.returncode == 0 else []
    except Exception:  # noqa: BLE001
        return []
    windows: list[dict[str, Any]] = []
    if not isinstance(raw, list):
        return windows
    for item in raw:
        if not isinstance(item, dict):
            continue
        windows.append(
            {
                "id": int(item.get("id", 0) or 0),
                "title": str(item.get("title", "") or ""),
                "app_id": str(item.get("app_id", "") or ""),
                "workspace_id": item.get("workspace_id"),
                "is_focused": bool(item.get("is_focused", False)),
                "is_floating": bool(item.get("is_floating", False)),
            }
        )
    return windows


def niri_layers() -> list[dict[str, Any]]:
    try:
        result = config.run_command(["niri", "msg", "--json", "layers"], timeout=5)
        raw = json.loads(result.stdout) if result.returncode == 0 else []
    except Exception:  # noqa: BLE001
        return []
    layers: list[dict[str, Any]] = []
    if not isinstance(raw, list):
        return layers
    for item in raw:
        if not isinstance(item, dict):
            continue
        layers.append(
            {
                "namespace": str(item.get("namespace", "") or ""),
                "output": str(item.get("output", "") or ""),
                "layer": str(item.get("layer", "") or ""),
                "keyboard_interactivity": str(item.get("keyboard_interactivity", "") or ""),
            }
        )
    return layers

ACTIVE_RAW_SECTIONS = {
    "spawn-at-startup": ("Autostart", "Active startup commands"),
    "spawn-sh-at-startup": ("Autostart", "Active shell startup commands"),
    "window-rule": ("KDL", "Active window rules"),
    "layer-rule": ("KDL", "Active layer rules"),
    "workspace": ("KDL", "Active workspaces"),
}


def active_raw_entries(config_path: Path, skip: Path | None = None) -> list[tuple[str, str, str, str]]:
    if not config_path.exists():
        return []
    try:
        skip_paths = {skip.resolve()} if skip is not None and skip.exists() else None
        nodes = kdl.load_with_includes(config_path, skip=skip_paths)
    except Exception:
        return []
    entries: list[tuple[str, str, str, str]] = []
    for node in nodes:
        section = ACTIVE_RAW_SECTIONS.get(node.name)
        if section is None:
            continue
        page, section_title = section
        body = kdl.serialize_node(node)
        if node.name in ("window-rule", "layer-rule"):
            match = next((child for child in node.children if child.name == "match"), None)
            if match is not None:
                label = kdl.serialize_node(match, inline=True)
            else:
                label = node.name + " · " + ", ".join(child.name for child in node.children)
        elif node.name == "workspace":
            name = str(node.args[0]) if node.args else ""
            label = f'workspace "{name}"' if name else "workspace"
        else:
            label = body.splitlines()[0]
            body = ""
        entries.append((page, section_title, label, body))
    return entries


def raw_inherited_rules(config_path: Path, managed_path: Path) -> dict[str, list[dict[str, str]]]:
    result: dict[str, list[dict[str, str]]] = {key: [] for key in RAW_RULE_KEYS}
    for node in config.inherited_nodes(config_path, managed_path):
        if node.name not in result:
            continue
        body = kdl.serialize_node(node)
        if node.name in ("window-rule", "layer-rule"):
            match = next((child for child in node.children if child.name == "match"), None)
            if match is not None:
                label = kdl.serialize_node(match, inline=True)
            else:
                label = node.name + " · " + ", ".join(child.name for child in node.children)
        else:
            name = str(node.args[0]) if node.args else ""
            label = f'workspace "{name}"' if name else "workspace"
        result[node.name].append({"label": label, "body": body})
    return result


def raw_managed_blocks(nodes: list[kdl.Node]) -> dict[str, list[str]]:
    result: dict[str, list[str]] = {key: [] for key in RAW_RULE_KEYS}
    for node in nodes:
        if node.name in result:
            result[node.name].append(kdl.serialize_node(node))
    return result


def niri_version() -> str:
    try:
        result = config.run_command(["niri", "--version"], timeout=3)
    except Exception:
        return ""
    if result.returncode != 0:
        return ""
    lines = (result.stdout or "").strip().splitlines()
    return lines[0].strip() if lines else ""


def backend_state(config_path: Path, managed_path: Path, outputs_path: Path) -> dict[str, Any]:
    state = config.ConfigState(config_path, managed_path, outputs_path)
    state.load()
    pages = [
        {
            "id": page_id,
            "title": title,
            "glyph": glyph,
            "description": description,
            "group": group,
            "keywords": f"{title} {page_id} {description} {group}",
        }
        for page_id, title, glyph, description, group in PAGE_META
    ]
    options = [option_json(setting) for setting in SETTINGS]
    values: dict[str, Any] = {}
    for setting in SETTINGS:
        values[setting.key] = ui_value(setting, state.effective.get(setting.key, setting.default))

    for index, (page_id, section, label, body) in enumerate(
        active_raw_entries(config_path, managed_path)
    ):
        key = f"active.raw.{index}"
        options.append(
            {
                "path": key,
                "type": "string",
                "has_default": True,
                "default": "",
                "page": page_id,
                "section": section,
                "label": label,
                "description": body,
                "niri_kind": "readonly",
                "form": "readonly",
            }
        )
        values[key] = ""

    for page_id, section, key, label, raw_key in RAW_OPTIONS:
        options.append(
            {
                "path": key,
                "type": "string",
                "has_default": False,
                "page": page_id,
                "section": section,
                "label": label,
                "description": f"Managed {raw_key} KDL",
                "niri_kind": "raw",
                "form": "raw",
                "placeholder": f"{raw_key} {{ ... }}",
            }
        )
        values[key] = state.raw_managed.get(raw_key) or ""

    for index, bind in enumerate(active_keybinds(config_path)):
        key = f"keybind.{index}"
        options.append(
            {
                "path": key,
                "type": "string",
                "has_default": True,
                "default": bind["action"],
                "page": "Keybinds",
                "section": bind["category"],
                "label": bind["chord"],
                "description": bind["description"],
                "chord": bind["chord"],
                "action": bind["action"],
                "props": bind["props"],
                "niri_kind": "keybind",
                "form": "keybind",
            }
        )
        values[key] = bind["action"]

    outputs = config.query_outputs()
    config.annotate_outputs(outputs, outputs_path)
    dis_options, dis_values = display_options(outputs)
    options.extend(dis_options)
    values.update(dis_values)

    managed: list[str] = list(state.managed.keys())
    for page_id, section, key, label, raw_key in RAW_OPTIONS:
        if (state.raw_managed.get(raw_key) or "").strip():
            managed.append(key)

    autostart = {
        "managed": config.startup_lists(state.managed_nodes),
        "inherited": config.startup_lists(config.inherited_nodes(config_path, managed_path)),
    }
    raw_inherited = raw_inherited_rules(config_path, managed_path)
    raw_blocks = raw_managed_blocks(state.managed_nodes)

    profile_list = display_profiles.list_profiles(config_path, outputs_path, outputs)
    if any(profile.get("auto") for profile in profile_list):
        display_profiles.ensure_watcher(config_path, managed_path, outputs_path)

    welcome = should_show_welcome(managed_path, profile_list)
    if welcome:
        pages.insert(
            0,
            {
                "id": "Welcome",
                "title": "Welcome",
                "glyph": "sparkles",
                "description": "First-run overview of what Niri Settings changes and where to start",
                "group": "",
                "keywords": "welcome first run setup start onboarding",
            },
        )

    return {
        "pages": pages,
        "options": options,
        "values": values,
        "managed": managed,
        "warning": state.warning,
        "config_path": str(config_path),
        "managed_path": str(managed_path),
        "outputs_path": str(outputs_path),
        "niri_version": niri_version(),
        "managed_exists": managed_path.exists(),
        "managed_included": state.managed_included,
        "raw_blocks": raw_blocks,
        "raw_inherited": raw_inherited,
        "autostart": autostart,
        "colors": colors_json(),
        "ui_scale": noctalia_ui_scale(),
        "display_profiles": profile_list,
        "welcome": welcome,
        "config_files": config.list_config_files(config_path, managed_path, outputs_path),
        "niri_actions": niri_actions(),
        "windows": niri_windows(),
        "layers": niri_layers(),
    }


def welcome_dismissed_path() -> Path:
    return config.state_home() / "niri-settings" / "welcome.dismissed"


def should_show_welcome(managed_path: Path, profile_list: list[dict[str, Any]]) -> bool:
    if welcome_dismissed_path().exists():
        return False
    return not managed_path.exists() and not profile_list


def backend_dismiss_welcome() -> dict[str, Any]:
    path = welcome_dismissed_path()
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("dismissed\n", encoding="utf-8")
    except OSError as error:
        return {"ok": False, "message": f"Could not save welcome state: {error}"}
    return {"ok": True, "message": "Welcome dismissed."}


def backend_save_file(
    config_path: Path,
    managed_path: Path,
    outputs_path: Path,
    target_path: Path,
    content: str,
) -> dict[str, Any]:
    ok, message = config.save_config_file(
        config_path, managed_path, outputs_path, target_path, content
    )
    if ok:
        try:
            if Path(str(target_path)).expanduser().resolve() == outputs_path.resolve():
                _run_output_save()
        except OSError:
            pass
    return {"ok": ok, "message": message}


def backend_backup_diff(backup_path: Path) -> dict[str, Any]:
    import difflib

    if not config._backup_inside_dir(backup_path) or not backup_path.is_file():  # noqa: SLF001
        return {"ok": False, "message": "Refusing to read a file outside the backup directory."}
    meta = backup_path.with_name(backup_path.name + ".meta")
    try:
        target = Path(meta.read_text(encoding="utf-8").strip())
    except OSError:
        return {"ok": False, "message": "This backup has no recorded target path."}
    try:
        snapshot = backup_path.read_text(encoding="utf-8")
    except OSError as error:
        return {"ok": False, "message": f"Could not read snapshot: {error}"}
    try:
        current = target.read_text(encoding="utf-8") if target.is_file() else ""
    except OSError:
        current = ""
    lines = list(
        difflib.unified_diff(
            current.splitlines(),
            snapshot.splitlines(),
            fromfile=f"{target.name} (current)",
            tofile=f"snapshot {backup_path.name}",
            lineterm="",
        )
    )
    if len(lines) > 400:
        lines = lines[:400] + ["… diff truncated …"]
    return {
        "ok": True,
        "diff": "\n".join(lines) if lines else "No differences.",
        "target": str(target),
    }


def backend_apply(
    config_path: Path, managed_path: Path, outputs_path: Path, payload: dict[str, Any]
) -> dict[str, Any]:
    trial_mode = bool(payload.get("trial"))
    state = config.ConfigState(config_path, managed_path, outputs_path)
    state.load()
    merged = copy.deepcopy(state.managed)
    raw = dict(state.raw_managed)
    outputs = config.query_outputs()
    config.annotate_outputs(outputs, outputs_path)
    outputs_dirty = False
    by_key = {setting.key: setting for setting in SETTINGS}
    pending = payload.get("values")
    if not isinstance(pending, dict):
        pending = {}
    hot_prefix = "gestures.hot-corners."
    hot_corners = ("off", "top-left", "top-right", "bottom-left", "bottom-right")
    hot_pending = {key: value for key, value in pending.items() if key.startswith(hot_prefix)}
    hot_reset = bool(hot_pending) and all(value is None for value in hot_pending.values())
    bind_prefix = "keybind."
    bind_new = pending.get("keybind.new")
    bind_pending = {
        key: value
        for key, value in pending.items()
        if key.startswith(bind_prefix) and key != "keybind.new"
    }

    for key, value in pending.items():
        if key == "autostart" or key.startswith(hot_prefix) or key.startswith(bind_prefix):
            continue
        if key.startswith("raw."):
            raw_key = key[4:]
            if value is None:
                raw[raw_key] = ""
            elif isinstance(value, list):
                raw[raw_key] = "\n".join(str(item) for item in value)
            else:
                raw[raw_key] = str(value)
            continue
        if key.startswith("display."):
            rest = key[len("display.") :]
            parts = rest.rsplit(".", 1)
            if len(parts) != 2:
                continue
            output_name, field = parts
            target = next((item for item in outputs if item["name"] == output_name), None)
            if target is None:
                continue
            if value is None:
                if field in ("backdrop_color", "background_color"):
                    target[field] = None
                    outputs_dirty = True
                continue
            if field in ("enabled", "focus_at_startup"):
                target[field] = bool(value)
            elif field == "scale":
                target[field] = float(value)
            elif field in ("x", "y"):
                target[field] = int(value)
            elif field in ("backdrop_color", "background_color"):
                text = str(value).strip()
                target[field] = text or None
            else:
                target[field] = str(value)
            outputs_dirty = True
            continue
        setting = by_key.get(key)
        if setting is None:
            continue
        if value is None:
            merged.pop(key, None)
            continue
        kind = setting.kind
        if kind == "map":
            env: dict[str, str] = {}
            if isinstance(value, list):
                for item in value:
                    text = str(item)
                    if "=" in text:
                        name, val = text.split("=", 1)
                        if name.strip():
                            env[name.strip()] = val
            elif isinstance(value, dict):
                env = {str(k): str(v) for k, v in value.items()}
            value = env
        elif kind in ("int", "optional_int"):
            value = int(value)
        elif kind in ("float", "optional_float"):
            value = float(value)
        elif kind == "bool":
            value = bool(value)
        elif kind in ("preset_list", "string_list", "repeated_child", "float_list"):
            value = list(value) if isinstance(value, list) else []
        elif value is None:
            value = ""
        else:
            value = str(value)
        merged[key] = value

    if hot_reset:
        for name in hot_corners:
            merged.pop(hot_prefix + name, None)
    elif hot_pending:
        off = bool(state.effective.get(hot_prefix + "off", False))
        corners = {
            name: bool(state.effective.get(hot_prefix + name, name == "top-left"))
            for name in hot_corners
            if name != "off"
        }
        for key, value in hot_pending.items():
            if value is None:
                continue
            name = key[len(hot_prefix) :]
            if name == "off":
                off = bool(value)
            elif name in corners:
                corners[name] = bool(value)
        if off:
            for name in corners:
                corners[name] = False
        elif not any(corners.values()):
            if hot_prefix + "off" in hot_pending and not bool(hot_pending[hot_prefix + "off"]):
                corners["top-left"] = True
            else:
                off = True
        merged[hot_prefix + "off"] = off
        for name, value in corners.items():
            merged[hot_prefix + name] = value

    if "autostart" in pending:
        autostart = pending.get("autostart")
        if autostart is None:
            autostart = {"command": [], "shell": []}
        if not isinstance(autostart, dict):
            return {"ok": False, "message": "Invalid autostart payload."}
        sections, error = config.build_startup_sections(
            autostart.get("command", []), autostart.get("shell", [])
        )
        if error:
            return {"ok": False, "message": error}
        raw["spawn-at-startup"] = sections["spawn-at-startup"]
        raw["spawn-sh-at-startup"] = sections["spawn-sh-at-startup"]

    bind_content: str | None = None
    if bind_pending or bind_new is not None:
        path = binds_path(config_path)
        if not path.exists():
            return {
                "ok": False,
                "message": f"Keybind file not found: {path}. Rebuild once to seed it before editing keybinds.",
            }
        try:
            bind_text = path.read_text(encoding="utf-8")
            bind_nodes = kdl.parse(bind_text)
            binds_node = next((node for node in bind_nodes if node.name == "binds"), None)
            if binds_node is None:
                raise ValueError("binds.kdl has no binds block")
            children = list(binds_node.children)
            categories = parse_bind_categories(bind_text, len(children))
            for key, value in sorted(
                bind_pending.items(),
                key=lambda item: int(item[0][len(bind_prefix) :]),
                reverse=True,
            ):
                index = int(key[len(bind_prefix) :])
                if index >= len(children):
                    continue
                if value is None:
                    del children[index]
                    del categories[index]
                    continue
                old_chord = children[index]
                props_override: dict[str, Any] | None = None
                if isinstance(value, dict):
                    chord_text = str(value.get("chord", "")).strip()
                    action_text = str(value.get("action", "")).strip()
                    if isinstance(value.get("props"), dict):
                        props_override = {str(k): v for k, v in value["props"].items()}
                else:
                    chord_text = old_chord.name
                    action_text = str(value).strip()
                if not chord_text or not action_text:
                    raise ValueError("Keybind chord and action are required")
                parsed_chords = kdl.parse(f"{chord_text} {{\n{action_text}\n}}")
                if len(parsed_chords) != 1:
                    raise ValueError(f"Invalid keybind: {chord_text}")
                new_chord = parsed_chords[0]
                new_chord.props = {**old_chord.props, **new_chord.props}
                if props_override is not None:
                    new_chord.props = props_override
                if not new_chord.children:
                    raise ValueError(f"Invalid keybind action: {action_text}")
                children[index] = new_chord
            if bind_new is not None:
                if not isinstance(bind_new, dict):
                    raise ValueError("Invalid new keybind")
                chord_text = str(bind_new.get("chord", "")).strip()
                action_text = str(bind_new.get("action", "")).strip()
                if not chord_text or not action_text:
                    raise ValueError("Keybind chord and action are required")
                parsed_chords = kdl.parse(f"{chord_text} {{\n{action_text}\n}}")
                if len(parsed_chords) != 1 or not parsed_chords[0].children:
                    raise ValueError(f"Invalid new keybind: {chord_text}")
                if isinstance(bind_new.get("props"), dict):
                    parsed_chords[0].props = {str(k): v for k, v in bind_new["props"].items()}
                children.append(parsed_chords[0])
                categories.append("Custom")
            binds_node.children = children
            bind_content = serialize_binds_file(binds_node, categories)
        except Exception as error:
            return {"ok": False, "message": f"Invalid keybind KDL: {error}"}
        ok, error = config.validate_kdl(path, bind_content)
        if not ok:
            return {"ok": False, "message": "Niri rejected the keybind change:\n" + error}

    settings_changed = bool(pending) and any(
        not key.startswith("display.")
        and not key.startswith(bind_prefix)
        and key != "keybind.new"
        for key in pending
    )
    outputs_changed = outputs_dirty
    if settings_changed:
        ok, message = config.apply_managed(managed_path, merged, raw, reload_niri=False)
        if not ok:
            return {"ok": False, "message": message}
    if outputs_changed:
        ok, message = config.apply_outputs(outputs_path, outputs, reload_niri=False)
        if not ok:
            return {"ok": False, "message": message}
    binds_changed = bind_content is not None
    if binds_changed:
        path = binds_path(config_path)
        config.backup_file(path)
        config.write_atomic(path, bind_content)
    if settings_changed or outputs_changed or binds_changed:
        result = config.run_command(["niri", "msg", "action", "load-config-file"])
        if result.returncode != 0:
            detail = (result.stderr or result.stdout).strip() or "unknown error"
            return {"ok": True, "message": f"Saved, but Niri reload failed: {detail}"}
        if outputs_changed and not trial_mode:
            _run_output_save()
        return {"ok": True, "message": "Saved and reloaded Niri."}
    return {"ok": True, "message": "Nothing to apply."}


def _run_output_save() -> None:
    savers = Path.home() / "nixos-btw" / "scripts" / "desktop" / "niri-output-save"
    command = shutil.which("niri-output-save")
    if command:
        cmd = [command]
    elif savers.exists():
        cmd = [sys.executable, str(savers)]
    else:
        cmd = []
    if cmd:
        try:
            subprocess.run(cmd, capture_output=True, text=True, timeout=15, check=False)
        except Exception:
            pass


def backend_trial_apply(
    config_path: Path, managed_path: Path, outputs_path: Path, payload: dict[str, Any]
) -> dict[str, Any]:
    from . import trial

    values = payload.get("values")
    if not isinstance(values, dict) or not values:
        return {"ok": False, "message": "Nothing to try."}
    if any(not str(key).startswith("display.") for key in values):
        return {"ok": False, "message": "Try applies display changes only."}
    if all(value is None for value in values.values()):
        return {"ok": False, "message": "Nothing to try."}
    try:
        token = trial.arm(config_path, outputs_path)
    except Exception as error:
        return {"ok": False, "message": f"Could not start the display trial: {error}"}
    result = backend_apply(config_path, managed_path, outputs_path, {**payload, "trial": True})
    if not result.get("ok") or result.get("message") == "Nothing to apply.":
        trial.restore_now(token["id"], config_path)
        if result.get("ok"):
            return {"ok": False, "message": "Nothing to try."}
        return result
    result["trial_id"] = token["id"]
    result["trial_deadline_ms"] = token["deadline_ms"]
    return result


def backend_trial_keep(config_path: Path, trial_id: str) -> dict[str, Any]:
    from . import trial

    token = trial.keep(trial_id, config_path)
    if token is None:
        return {"ok": False, "message": "The display trial already ended."}
    _run_output_save()
    return {"ok": True, "message": "Kept the display changes."}


def backend_trial_restore(config_path: Path, trial_id: str) -> dict[str, Any]:
    from . import trial

    if not trial.restore_now(trial_id, config_path):
        return {"ok": False, "message": "The display trial already ended."}
    return {"ok": True, "message": "Restored the previous display settings."}


def backend_trial_pending(config_path: Path) -> dict[str, Any]:
    from . import trial

    return trial.pending(config_path)


def backend_trial_outcome(trial_id: str) -> dict[str, Any]:
    from . import trial

    return trial.outcome(trial_id)


def backend_backups() -> list[dict[str, Any]]:
    return config.list_backups()


def backend_check(config_path: Path, managed_path: Path, outputs_path: Path) -> dict[str, Any]:
    from . import check

    items = check.run_checks(config_path, managed_path, outputs_path)
    return {"ok": True, "items": items, **check.summary(items)}


def _reload_niri() -> str:
    try:
        result = config.run_command(["niri", "msg", "action", "load-config-file"])
    except Exception as error:  # noqa: BLE001
        return str(error)
    if result.returncode != 0:
        return (result.stderr or result.stdout).strip() or "unknown error"
    return ""


def backend_backup_restore(backup_path: Path) -> dict[str, Any]:
    ok, message = config.restore_backup(backup_path)
    if not ok:
        return {"ok": False, "message": message}
    target_name = ""
    try:
        meta = backup_path.with_name(backup_path.name + ".meta")
        target_name = Path(meta.read_text(encoding="utf-8").strip()).name
    except OSError:
        target_name = ""
    reload_error = _reload_niri()
    if target_name == "outputs.kdl" and not reload_error:
        _run_output_save()
    if reload_error:
        message += f" Niri reload failed: {reload_error}"
    return {"ok": True, "message": message}


def backend_backup_delete(backup_path: Path) -> dict[str, Any]:
    ok, message = config.delete_backup(backup_path)
    return {"ok": ok, "message": message}
