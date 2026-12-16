"""JSON bridge between the C++ Noctalia UI and the Niri config backend."""
from __future__ import annotations

import copy
import json
import subprocess
from pathlib import Path
from typing import Any

from . import config
from .schema import SETTINGS, Setting

PAGE_META = [
    ("General", "General", "adjustments", "Compositor, cursor, Xwayland, notifications, switch events"),
    ("Input", "Input", "keyboard", "Keyboard, pointer devices, touch, tablet, focus, Mod keys"),
    ("Layout", "Layout", "layout", "Gaps, columns, focus ring, border, shadow, tabs, blur, overview"),
    ("Gestures", "Gestures", "mouse-2", "Edge scroll, workspace switch, hot corners, recent windows"),
    ("Animations", "Animations", "sparkles", "Global animation state, slowdown, per-animation KDL"),
    ("System", "System", "settings", "Environment variables and debug options"),
    ("Displays", "Displays", "device-desktop", "Modes, scaling, rotation, arrangement"),
    ("Autostart", "Autostart", "rocket", "Managed spawn-at-startup commands"),
    ("KDL", "Rules & KDL", "window", "Window/layer rules, workspaces and keybind blocks"),
]
TRANSFORMS = ["normal", "90", "180", "270", "flipped", "flipped-90", "flipped-180", "flipped-270"]

RAW_OPTIONS = [
    ("Autostart", "Startup commands", "raw.spawn-at-startup", "spawn-at-startup lines", "spawn-at-startup"),
    ("Autostart", "Shell startup commands", "raw.spawn-sh-at-startup", "spawn-sh-at-startup lines", "spawn-sh-at-startup"),
    ("KDL", "Window rules", "raw.window-rule", "window-rule blocks", "window-rule"),
    ("KDL", "Layer rules", "raw.layer-rule", "layer-rule blocks", "layer-rule"),
    ("KDL", "Workspaces", "raw.workspace", "named workspace blocks", "workspace"),
    ("KDL", "Keybinds", "raw.binds-body", "lines inside binds { ... }", "binds-body"),
]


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
    if kind in ("preset_list", "string_list", "repeated_child"):
        return "string_array", True
    if kind == "float_list":
        return "float_array", True
    if kind == "map":
        return "string_array", False
    if kind in ("optional_string", "optional_color", "percent", "gradient", "children_raw"):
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


def colors_json() -> dict[str, Any]:
    import tomllib

    # Noctalia's built-in Umbriel template renders the live wallpaper palette
    # here and Umbriel config includes it automatically.
    palette_file = config.config_home() / "umbriel" / "noctalia.toml"
    if palette_file.exists():
        try:
            with palette_file.open("rb") as handle:
                document = tomllib.load(handle)
            colors = document.get("colors")
            if isinstance(colors, dict):
                border = colors.get("border") if isinstance(colors.get("border"), dict) else {}
                return {
                    "background": colors.get("background", "#141419ff"),
                    "text_primary": colors.get("text_primary", "#e8e8eaff"),
                    "text_muted": colors.get("text_muted", "#8a8a92ff"),
                    "accent_primary": colors.get("accent_primary", "#7aa3ffff"),
                    "accent_secondary": colors.get("accent_secondary", "#f5c96bff"),
                    "warning": colors.get("warning", "#f5c96bff"),
                    "error": colors.get("error", "#ff6b6bff"),
                    "backdrop": colors.get("backdrop", "#0000007f"),
                    "border": {
                        "focused": border.get("focused", colors.get("accent_primary", "#7aa3ffff")),
                        "unfocused": border.get("unfocused", "#292933ff"),
                    },
                }
        except Exception:
            pass
    try:
        result = subprocess.run(
            ["umbriel", "config", "get", "colors", "--json"],
            capture_output=True,
            text=True,
            timeout=5,
            check=False,
        )
        if result.returncode == 0:
            decoded = json.loads(result.stdout)
            if isinstance(decoded, dict) and isinstance(decoded.get("value"), dict):
                return decoded["value"]
            if isinstance(decoded, dict):
                return decoded
    except Exception:
        pass
    return {
        "background": "#141419ff",
        "text_primary": "#e8e8eaff",
        "text_muted": "#8a8a92ff",
        "accent_primary": "#7aa3ffff",
        "accent_secondary": "#f5c96bff",
        "warning": "#f5c96bff",
        "error": "#ff6b6bff",
        "backdrop": "#0000007f",
        "border": {"focused": "#7aa3ffff", "unfocused": "#292933ff"},
    }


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
        values[f"{prefix}.focus_at_startup"] = bool(output.get("focus_at_startup", False))
    return options, values


def backend_state(config_path: Path, managed_path: Path, outputs_path: Path) -> dict[str, Any]:
    state = config.ConfigState(config_path, managed_path, outputs_path)
    state.load()
    pages = [
        {
            "id": page_id,
            "title": title,
            "glyph": glyph,
            "description": description,
            "keywords": f"{title} {page_id} {description}",
        }
        for page_id, title, glyph, description in PAGE_META
    ]
    options = [option_json(setting) for setting in SETTINGS]
    values: dict[str, Any] = {}
    for setting in SETTINGS:
        values[setting.key] = ui_value(setting, state.effective.get(setting.key, setting.default))

    for page_id, section, key, label, raw_key in RAW_OPTIONS:
        lines = [line for line in (state.raw_managed.get(raw_key) or "").splitlines()]
        options.append(
            {
                "path": key,
                "type": "string_array",
                "has_default": False,
                "page": page_id,
                "section": section,
                "label": label,
                "description": f"Managed {raw_key} KDL",
                "niri_kind": "raw",
                "form": "raw",
            }
        )
        values[key] = lines

    outputs = config.query_outputs()
    dis_options, dis_values = display_options(outputs)
    options.extend(dis_options)
    values.update(dis_values)

    managed: list[str] = list(state.managed.keys())
    for page_id, section, key, label, raw_key in RAW_OPTIONS:
        if (state.raw_managed.get(raw_key) or "").strip():
            managed.append(key)

    return {
        "pages": pages,
        "options": options,
        "values": values,
        "managed": managed,
        "warning": state.warning,
        "config_path": str(config_path),
        "managed_path": str(managed_path),
        "outputs_path": str(outputs_path),
        "colors": colors_json(),
    }


def backend_apply(
    config_path: Path, managed_path: Path, outputs_path: Path, payload: dict[str, Any]
) -> dict[str, Any]:
    state = config.ConfigState(config_path, managed_path, outputs_path)
    state.load()
    merged = copy.deepcopy(state.managed)
    raw = dict(state.raw_managed)
    outputs = config.query_outputs()
    outputs_dirty = False
    by_key = {setting.key: setting for setting in SETTINGS}
    pending = payload.get("values")
    if not isinstance(pending, dict):
        pending = {}

    for key, value in pending.items():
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
                continue
            if field in ("enabled", "focus_at_startup"):
                target[field] = bool(value)
            elif field == "scale":
                target[field] = float(value)
            elif field in ("x", "y"):
                target[field] = int(value)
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

    settings_changed = bool(pending) and any(not key.startswith("display.") for key in pending)
    outputs_changed = outputs_dirty
    if settings_changed:
        ok, message = config.apply_managed(managed_path, merged, raw, reload_niri=False)
        if not ok:
            return {"ok": False, "message": message}
    if outputs_changed:
        ok, message = config.apply_outputs(outputs_path, outputs, reload_niri=False)
        if not ok:
            return {"ok": False, "message": message}
    if settings_changed or outputs_changed:
        result = config.run_command(["niri", "msg", "action", "load-config-file"])
        if result.returncode != 0:
            detail = (result.stderr or result.stdout).strip() or "unknown error"
            return {"ok": True, "message": f"Saved, but Niri reload failed: {detail}"}
        return {"ok": True, "message": "Saved and reloaded Niri."}
    return {"ok": True, "message": "Nothing to apply."}
