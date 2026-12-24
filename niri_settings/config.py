"""Niri configuration state, KDL serialization, validation, and apply pipeline."""
from __future__ import annotations

import copy
import json
import os
import shlex
import shutil
import subprocess
import tempfile
from dataclasses import dataclass, field
from datetime import datetime
from pathlib import Path
from typing import Any

from . import kdl
from .schema import SETTINGS, Setting

DELETE = object()

RAW_NODE_NAMES = ("window-rule", "layer-rule", "workspace", "spawn-at-startup", "spawn-sh-at-startup")


def config_home() -> Path:
    return Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config")


def state_home() -> Path:
    return Path(os.environ.get("XDG_STATE_HOME") or Path.home() / ".local" / "state")


def default_paths() -> tuple[Path, Path, Path]:
    directory = config_home() / "niri"
    return directory / "config.kdl", directory / "niri-settings.kdl", directory / "outputs.kdl"


def coerce_value(setting: Setting, value: Any) -> Any:
    kind = setting.kind
    if value is None:
        return None
    if kind in ("int", "optional_int"):
        try:
            return int(float(value))
        except (TypeError, ValueError):
            return setting.default
    if kind in ("float", "optional_float", "percent"):
        if kind == "percent":
            return str(value)
        try:
            return float(value)
        except (TypeError, ValueError):
            return setting.default
    if kind == "bool":
        return bool(value)
    if kind == "float_list":
        if isinstance(value, list):
            return [float(item) for item in value]
        if isinstance(value, str):
            items = []
            for item in value.replace(",", " ").split():
                try:
                    items.append(float(item))
                except ValueError:
                    pass
            return items
        return []
    if kind in ("string_list", "preset_list"):
        if isinstance(value, list):
            return [str(item) for item in value]
        if isinstance(value, str):
            return [item.strip() for item in value.split(",") if item.strip()]
        return []
    if kind == "map":
        return dict(value) if isinstance(value, dict) else {}
    return value


def _node_scalar(node: kdl.Node) -> Any:
    return node.args[0] if node.args else None


def _gradient_text(node: kdl.Node) -> str:
    parts = []
    for key, value in node.props.items():
        parts.append(f"{key}={kdl.format_value(value)}")
    return " ".join(parts)


def resolve_settings(
    nodes: list[kdl.Node],
    settings: list[Setting] | None = None,
    base_values: dict[str, Any] | None = None,
    defaults_override: dict[str, Any] | None = None,
) -> tuple[dict[str, Any], set[str]]:
    """Read values from a KDL node forest.

    Later occurrences override earlier ones (matching Niri's include merge for
    single-valued settings). Returns (values, keys_found_in_nodes).
    """
    catalog = SETTINGS if settings is None else settings
    values = copy.deepcopy(base_values) if base_values is not None else {
        setting.key: copy.deepcopy(setting.default) for setting in catalog
    }
    if defaults_override:
        for key, value in defaults_override.items():
            if key not in values or base_values is None:
                values[key] = copy.deepcopy(value)
    found: set[str] = set()

    # Flatten traversal; children paths are needed per setting.
    events: list[tuple[tuple[str, ...], kdl.Node]] = []

    def walk(items: list[kdl.Node], prefix: tuple[str, ...]) -> None:
        for node in items:
            path = prefix + (node.name,)
            events.append((path, node))
            walk(node.children, path)

    walk(nodes, ())

    for setting in catalog:
        path = setting.path
        form = setting.form
        kind = setting.kind
        if form == "repeated_child":
            collected: list[str] = []
            for event_path, node in events:
                if event_path == path:
                    for child in node.children:
                        if child.name == setting.child_name and child.args:
                            collected.append(str(child.args[0]))
                    found.add(setting.key)
            if setting.key in found:
                values[setting.key] = collected
            continue
        if form == "child_flag":
            seen = False
            for event_path, node in events:
                if event_path == path:
                    seen = True
                    values[setting.key] = any(
                        child.name == setting.child_name for child in node.children
                    )
            if seen:
                found.add(setting.key)
            continue
        if form == "environment":
            existing_env = values.get(setting.key)
            env: dict[str, str] = dict(existing_env) if isinstance(existing_env, dict) else {}
            seen = False
            for event_path, node in events:
                if event_path == path:
                    seen = True
                    for child in node.children:
                        env[child.name] = str(child.args[0]) if child.args else ""
            if seen:
                values[setting.key] = env
                found.add(setting.key)
            continue

        for event_path, node in events:
            if event_path != path:
                continue
            if form in ("arg", "screenshot", "args_list", "preset", "preset_list", "gradient", "children_raw"):
                if form == "gradient":
                    text = _gradient_text(node)
                    values[setting.key] = text
                    found.add(setting.key)
                elif form == "children_raw":
                    body = "; ".join(kdl.serialize_node(child, inline=True) for child in node.children)
                    values[setting.key] = body
                    found.add(setting.key)
                elif form == "preset_list":
                    values[setting.key] = [
                        f"{child.name} {kdl.format_value(child.args[0]) if child.args else ''}".strip()
                        for child in node.children
                    ]
                    found.add(setting.key)
                elif form == "preset":
                    if node.children:
                        child = node.children[0]
                        values[setting.key] = (
                            f"{child.name} {kdl.format_value(child.args[0])}"
                            if child.args
                            else child.name
                        )
                    else:
                        values[setting.key] = ""
                    found.add(setting.key)
                elif form == "args_list":
                    values[setting.key] = [float(arg) for arg in node.args if isinstance(arg, (int, float))]
                    found.add(setting.key)
                elif form == "screenshot":
                    values[setting.key] = node.args[0] if node.args else None
                    found.add(setting.key)
                else:
                    if node.args:
                        values[setting.key] = coerce_value(setting, node.args[0])
                    elif kind in ("string", "optional_string", "enum", "optional_enum", "color", "optional_color"):
                        values[setting.key] = ""
                    elif kind in ("optional_int", "optional_float"):
                        values[setting.key] = None
                    elif kind in ("float", "int"):
                        values[setting.key] = setting.default
                    found.add(setting.key)
            elif form == "flag":
                value = True
                if node.args and isinstance(node.args[0], bool):
                    value = node.args[0]
                values[setting.key] = value
                found.add(setting.key)
            elif form == "toggle":
                has_on = any(child.name == "on" for child in node.children)
                has_off = any(child.name == "off" for child in node.children)
                if has_on or has_off:
                    # Niri's boolean toggles merge on/off flags; shadow and MRU let off win.
                    if setting.key in ("layout.shadow.enabled", "recent-windows.enabled"):
                        state = not has_off if has_off else bool(has_on)
                    else:
                        state = True if has_on else False
                    values[setting.key] = state
                    found.add(setting.key)
            elif form in ("property", "optional_property"):
                prop = setting.property or ""
                if prop in node.props:
                    values[setting.key] = coerce_value(setting, node.props[prop])
                    found.add(setting.key)
                elif form == "optional_property":
                    if prop == "mode":
                        values[setting.key] = "center-xy"
                    elif prop == "max-scroll-amount":
                        values[setting.key] = "0%"
                    found.add(setting.key)
    return values, found


def split_cache(value: Any) -> Any:
    return copy.deepcopy(value)


@dataclass
class ConfigState:
    config_path: Path
    managed_path: Path
    effective: dict[str, Any] = field(default_factory=dict)
    managed: dict[str, Any] = field(default_factory=dict)
    raw_managed: dict[str, str] = field(default_factory=dict)
    managed_nodes: list[kdl.Node] = field(default_factory=list)
    warning: str = ""
    managed_included: bool = False

    def load(self) -> None:
        self.warning = ""
        main_nodes: list[kdl.Node] = []
        include_ok = False
        try:
            main_text = self.config_path.read_text(encoding="utf-8")
            self.managed_included = self.managed_path.name in main_text
            main_nodes = kdl.load_with_includes(self.config_path)
            include_ok = True
        except Exception as error:  # noqa: BLE001 - show parse failures in UI
            self.warning = f"Could not parse {self.config_path}: {error}"
            self.managed_included = False

        managed_nodes: list[kdl.Node] = []
        self.raw_managed = {
            "window-rule": "",
            "layer-rule": "",
            "workspace": "",
            "binds-body": "",
            "spawn-at-startup": "",
            "spawn-sh-at-startup": "",
        }
        if self.managed_path.exists():
            try:
                managed_nodes = kdl.parse(self.managed_path.read_text(encoding="utf-8"))
            except Exception as error:  # noqa: BLE001
                self.warning = f"Could not parse {self.managed_path}: {error}"
                managed_nodes = []
        self.managed_nodes = managed_nodes

        schema_nodes: list[kdl.Node] = []
        raw_lines: dict[str, list[str]] = {key: [] for key in self.raw_managed}
        for node in managed_nodes:
            if node.name == "binds":
                for child in node.children:
                    raw_lines["binds-body"].append(kdl.serialize_node(child))
                continue
            if node.name in ("window-rule", "layer-rule", "workspace", "spawn-at-startup", "spawn-sh-at-startup"):
                raw_lines[node.name].append(kdl.serialize_node(node))
                continue
            schema_nodes.append(node)
        for key, lines in raw_lines.items():
            self.raw_managed[key] = "\n".join(lines)

        managed_vals, managed_found = resolve_settings(schema_nodes, base_values={})
        self.managed = {key: managed_vals[key] for key in managed_found}

        if include_ok:
            root_border_on = False
            try:
                for root_node in kdl.parse(main_text):
                    if root_node.name != "layout":
                        continue
                    for child in root_node.children:
                        if child.name != "border":
                            continue
                        has_on = any(grand.name == "on" for grand in child.children)
                        has_off = any(grand.name == "off" for grand in child.children)
                        if not has_on and not has_off:
                            root_border_on = True
            except Exception:
                pass
            effective_base_nodes = main_nodes
            if not self.managed_included and managed_nodes:
                effective_base_nodes = main_nodes + managed_nodes
            self.effective, _ = resolve_settings(
                effective_base_nodes,
                defaults_override={"layout.border.enabled": True} if root_border_on else None,
            )
        else:
            self.effective = {s.key: copy.deepcopy(s.default) for s in SETTINGS}
            for key, value in self.managed.items():
                self.effective[key] = value

        if not self.managed_included and not self.warning:
            self.warning = (
                f"Add `include \"{self.managed_path.name}\" optional=true` to "
                f"{self.config_path} so saved settings load in Niri."
            )

    def value_for_ui(self, setting: Setting) -> Any:
        return copy.deepcopy(self.effective.get(setting.key, setting.default))


def _parse_number(text: str) -> int | float | str:
    try:
        return int(text)
    except ValueError:
        pass
    try:
        return float(text)
    except ValueError:
        return text


def _parse_preset(item: str) -> kdl.Node | None:
    item = item.strip()
    if not item:
        return None
    parts = item.split(None, 1)
    if len(parts) != 2:
        return kdl.Node(parts[0])
    return kdl.Node(parts[0], [_parse_number(parts[1])])


def build_managed_nodes(
    values: dict[str, Any], raw_sections: dict[str, str] | None = None
) -> list[kdl.Node]:
    roots: dict[str, kdl.Node] = {}

    def ensure_node(path: tuple[str, ...]) -> kdl.Node:
        parent: kdl.Node | None = None
        for part in path:
            siblings = roots if parent is None else {c.name: c for c in parent.children}
            node = siblings.get(part)
            if node is None:
                node = kdl.Node(part)
                if parent is None:
                    roots[part] = node
                else:
                    parent.children.append(node)
            parent = node
        assert parent is not None
        return parent

    for setting in SETTINGS:
        if setting.key not in values:
            continue
        value = values[setting.key]
        form = setting.form
        kind = setting.kind
        if value is None and kind != "screenshot":
            continue
        if form == "arg":
            if kind in ("optional_string", "optional_enum", "optional_color", "percent") and (
                value is None or value == ""
            ):
                continue
            if kind in ("optional_int", "optional_float") and (value is None or value == ""):
                continue
            node = ensure_node(setting.path)
            if kind in ("int", "optional_int"):
                node.args = [int(float(value))]
            elif kind in ("float", "optional_float"):
                node.args = [float(value)]
            elif kind == "bool":
                node.args = [bool(value)]
            else:
                node.args = [str(value)]
        elif form == "flag":
            if not bool(value):
                continue
            node = ensure_node(setting.path)
            node.args = []
        elif form == "child_flag":
            container = ensure_node(setting.path)
            container.children = [
                child for child in container.children if child.name != setting.child_name
            ]
            if bool(value):
                container.children.append(kdl.Node(setting.child_name or ""))
        elif form == "toggle":
            container = ensure_node(setting.path)
            container.children = [
                child for child in container.children if child.name not in ("on", "off")
            ]
            container.children.append(kdl.Node("on" if bool(value) else "off"))
        elif form in ("property", "optional_property"):
            if value is None or (isinstance(value, str) and value == ""):
                continue
            node = ensure_node(setting.path)
            prop = setting.property or ""
            if kind in ("int", "optional_int"):
                node.props[prop] = int(float(value))
            elif kind in ("float", "optional_float"):
                node.props[prop] = float(value)
            elif kind == "bool":
                node.props[prop] = bool(value)
            else:
                node.props[prop] = str(value)
        elif form == "screenshot":
            node = ensure_node(setting.path)
            node.args = [None if value in (None, "") else str(value)]
        elif form == "preset_list":
            node = ensure_node(setting.path)
            node.children = []
            for item in value or []:
                child = _parse_preset(str(item))
                if child is not None:
                    node.children.append(child)
        elif form == "preset":
            node = ensure_node(setting.path)
            node.children = []
            child = _parse_preset(str(value)) if value else None
            if child is not None:
                node.children.append(child)
        elif form == "args_list":
            values_list = value or []
            if not values_list:
                continue
            node = ensure_node(setting.path)
            node.args = [float(item) for item in values_list]
        elif form == "gradient":
            text = str(value).strip()
            if not text:
                continue
            node = ensure_node(setting.path)
            node.raw_suffix = text
        elif form == "children_raw":
            text = str(value).strip()
            if not text:
                continue
            node = ensure_node(setting.path)
            node.raw_children = text
        elif form == "repeated_child":
            container = ensure_node(setting.path)
            container.children = [
                child for child in container.children if child.name != setting.child_name
            ]
            for item in value or []:
                if str(item).strip():
                    container.children.append(kdl.Node(setting.child_name or "", [str(item).strip()]))
        elif form == "environment":
            environment = value if isinstance(value, dict) else {}
            if not environment:
                continue
            node = ensure_node(setting.path)
            node.children = []
            for name, env_value in environment.items():
                name = str(name).strip()
                if not name:
                    continue
                node.children.append(
                    kdl.Node(name, [str(env_value)] if str(env_value) != "" else [])
                )

    result = list(roots.values())
    if raw_sections:
        for key in ("window-rule", "layer-rule", "workspace", "spawn-at-startup", "spawn-sh-at-startup"):
            text = (raw_sections.get(key) or "").strip()
            if text:
                result.extend(kdl.parse(text))
        binds_text = (raw_sections.get("binds-body") or "").strip()
        if binds_text:
            binds_node = kdl.Node("binds", children=kdl.parse(binds_text))
            result.append(binds_node)
    return result


def build_managed_text(values: dict[str, Any], raw_sections: dict[str, str] | None = None) -> str:
    header = (
        "// Generated by Niri Settings.\n"
        "// Managed overrides included from Niri config.kdl.\n\n"
    )
    body = kdl.serialize_nodes(build_managed_nodes(values, raw_sections))
    return header + body


def run_command(args: list[str], timeout: int = 15) -> subprocess.CompletedProcess[str]:
    return subprocess.run(args, capture_output=True, text=True, timeout=timeout, check=False)


def validate_kdl(path: Path, content: str) -> tuple[bool, str]:
    directory = path.parent if path.parent.exists() else None
    fd, tmp_name = tempfile.mkstemp(
        dir=directory, prefix=f".{path.name}.candidate.", suffix=".kdl"
    )
    tmp = Path(tmp_name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(content)
        result = run_command(["niri", "validate", "-c", str(tmp)])
        if result.returncode == 0:
            return True, ""
        detail = (result.stderr or result.stdout).strip()
        return False, detail or "niri validate failed"
    except FileNotFoundError:
        return False, "niri executable not found in PATH"
    except subprocess.TimeoutExpired:
        return False, "niri validate timed out"
    finally:
        tmp.unlink(missing_ok=True)


def backup_dir() -> Path:
    return state_home() / "niri-settings" / "backups"


def backup_file(path: Path) -> None:
    if not path.exists() or path.is_symlink():
        return
    directory = backup_dir()
    directory.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S-%f")
    backup = directory / f"{path.name}.{stamp}.bak"
    shutil.copy2(path, backup)
    resolved = str(path.resolve())
    backup.with_name(backup.name + ".meta").write_text(resolved, encoding="utf-8")
    # Keep a bounded history per target (newest 30 snapshots).
    entries: list[tuple[float, Path, Path]] = []
    for meta in directory.glob("*.meta"):
        candidate = directory / meta.name[: -len(".meta")]
        if not candidate.is_file() or not candidate.name.endswith(".bak"):
            continue
        try:
            if meta.read_text(encoding="utf-8").strip() != resolved:
                continue
            entries.append((candidate.stat().st_mtime, candidate, meta))
        except OSError:
            continue
    entries.sort(key=lambda item: item[0], reverse=True)
    for _, old_backup, old_meta in entries[30:]:
        old_backup.unlink(missing_ok=True)
        old_meta.unlink(missing_ok=True)


def list_backups() -> list[dict[str, Any]]:
    directory = backup_dir()
    if not directory.is_dir():
        return []
    items: list[dict[str, Any]] = []
    for path in directory.iterdir():
        if not path.is_file() or not path.name.endswith(".bak"):
            continue
        meta = path.with_name(path.name + ".meta")
        target = ""
        try:
            target = meta.read_text(encoding="utf-8").strip() if meta.is_file() else ""
        except OSError:
            target = ""
        items.append({"path": str(path), "target": target, "size": path.stat().st_size, "mtime": path.stat().st_mtime})
    items.sort(key=lambda item: float(item.get("mtime", 0)), reverse=True)
    return items


def _backup_inside_dir(path: Path) -> bool:
    try:
        resolved = path.resolve()
        return resolved.parent == backup_dir().resolve() and resolved.name.endswith(".bak")
    except OSError:
        return False


def restore_backup(backup_path: Path) -> tuple[bool, str]:
    if not _backup_inside_dir(backup_path) or not backup_path.is_file():
        return False, "Refusing to restore a file outside the backup directory."
    meta = backup_path.with_name(backup_path.name + ".meta")
    if not meta.is_file():
        return False, "This backup has no recorded target path."
    target_text = meta.read_text(encoding="utf-8").strip()
    if not target_text:
        return False, "This backup has no recorded target path."
    target = Path(target_text)
    content = backup_path.read_text(encoding="utf-8")
    if target.is_file():
        backup_file(target)
    write_atomic(target, content)
    return True, f"Restored {target.name} from backup."


def delete_backup(backup_path: Path) -> tuple[bool, str]:
    if not _backup_inside_dir(backup_path):
        return False, "Refusing to delete a file outside the backup directory."
    backup_path.unlink(missing_ok=True)
    backup_path.with_name(backup_path.name + ".meta").unlink(missing_ok=True)
    return True, f"Deleted backup {backup_path.name}."


def _writable_target(path: Path) -> Path:
    if path.is_symlink():
        try:
            return path.resolve(strict=False)
        except OSError:
            return path
    return path


def write_atomic(path: Path, content: str) -> None:
    target = _writable_target(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(dir=target.parent, prefix=f".{target.name}.")
    tmp = Path(tmp_name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as handle:
            handle.write(content)
        os.replace(tmp, target)
    finally:
        tmp.unlink(missing_ok=True)


def inherited_nodes(config_path: Path, managed_path: Path) -> list[kdl.Node]:
    """Parse the base config with includes, skipping the managed fragment."""
    if not config_path.exists():
        return []
    try:
        skip = {managed_path.resolve()} if managed_path.exists() else None
        return kdl.load_with_includes(config_path, skip=skip)
    except Exception:  # noqa: BLE001
        return []


def _include_references(path: Path) -> list[Path]:
    if not path.exists():
        return []
    try:
        nodes = kdl.parse(path.read_text(encoding="utf-8"))
    except Exception:  # noqa: BLE001
        return []
    refs: list[Path] = []
    for node in nodes:
        if node.name == "include" and node.args and isinstance(node.args[0], str):
            refs.append(kdl._expand_path(node.args[0], path.parent))
    return refs


def list_config_files(
    config_path: Path, managed_path: Path, outputs_path: Path
) -> list[dict[str, Any]]:
    """Return config.kdl, its include tree, and the writable companion files."""
    ordered: list[tuple[Path, str, Path]] = []
    seen: set[Path] = set()

    def key_for(path: Path) -> Path:
        try:
            return path.resolve()
        except OSError:
            return path.absolute()

    def add(path: Path, kind: str) -> bool:
        if not path.exists():
            return False
        key = key_for(path)
        if key in seen:
            return False
        seen.add(key)
        ordered.append((path, kind, key))
        return True

    if add(config_path, "config"):
        visited: set[Path] = set()

        def walk(path: Path) -> None:
            key = key_for(path)
            if key in visited:
                return
            visited.add(key)
            for include in _include_references(path):
                if include.exists() and add(include, "include"):
                    walk(include)

        walk(config_path)

    binds = config_path.parent / "binds.kdl"
    for path, kind in ((managed_path, "managed"), (binds, "binds"), (outputs_path, "outputs")):
        add(path, kind)

    included: set[Path] = set()
    visited_inc: set[Path] = set()

    def collect(path: Path) -> None:
        key = key_for(path)
        if key in visited_inc:
            return
        visited_inc.add(key)
        for include in _include_references(path):
            if include.exists():
                inc_key = key_for(include)
                included.add(inc_key)
                collect(include)

    if config_path.exists():
        included.add(key_for(config_path))
        collect(config_path)

    files: list[dict[str, Any]] = []
    for path, kind, key in ordered:
        try:
            content = path.read_text(encoding="utf-8")
        except Exception:  # noqa: BLE001
            content = ""
        try:
            resolved = path.resolve()
        except OSError:
            resolved = path
        writable = not str(resolved).startswith("/nix/store/") and os.access(resolved, os.W_OK)
        files.append(
            {
                "path": str(path),
                "name": path.name,
                "kind": kind,
                "included": key in included,
                "writable": bool(writable),
                "content": content,
            }
        )
    return files


def save_config_file(
    config_path: Path,
    managed_path: Path,
    outputs_path: Path,
    target_path: Path,
    content: str,
) -> tuple[bool, str]:
    target = Path(str(target_path)).expanduser()
    info = next(
        (item for item in list_config_files(config_path, managed_path, outputs_path)
         if Path(item["path"]) == target),
        None,
    )
    if info is None:
        return False, "Refusing to edit a file outside the loaded Niri config set."
    if not info["writable"]:
        return False, f"{target.name} is read-only (managed by Nix or not writable)."
    try:
        original = target.read_text(encoding="utf-8")
    except OSError as error:
        return False, f"Could not read {target.name}: {error}"
    if content == original:
        return True, f"No changes to save in {target.name}."
    ok, error = validate_kdl(target, content)
    if not ok:
        return False, f"Niri rejected {target.name}:\n{error}"
    backup_file(target)
    write_atomic(target, content)
    if config_path.exists():
        result = run_command(["niri", "validate", "-c", str(config_path)])
        if result.returncode != 0:
            write_atomic(target, original)
            detail = (result.stderr or result.stdout).strip() or "niri validate failed"
            return False, f"Edit rolled back; niri rejected the combined config:\n{detail}"
    result = run_command(["niri", "msg", "action", "load-config-file"])
    if result.returncode != 0:
        detail = (result.stderr or result.stdout).strip() or "unknown error"
        return False, f"Saved {target.name}, but Niri reload failed: {detail}"
    return True, f"Saved {target.name} and reloaded Niri."


def startup_lists(nodes: list[kdl.Node]) -> dict[str, list[str]]:
    command: list[str] = []
    shell: list[str] = []
    for node in nodes:
        if node.name == "spawn-at-startup":
            args = [str(arg) for arg in node.args if arg is not None]
            if args:
                command.append(shlex.join(args))
        elif node.name == "spawn-sh-at-startup":
            if node.args and node.args[0] is not None:
                text = str(node.args[0]).strip()
                if text:
                    shell.append(text)
    return {"command": command, "shell": shell}


def build_startup_sections(
    commands: Any, shells: Any
) -> tuple[dict[str, str], str | None]:
    if not isinstance(commands, list) or not isinstance(shells, list):
        return {}, "Autostart expects command and shell lists."
    command_lines: list[str] = []
    for item in commands:
        text = str(item).strip()
        if not text:
            continue
        try:
            args = shlex.split(text)
        except ValueError as error:
            return {}, f"Invalid startup command: {error}"
        if not args:
            continue
        command_lines.append(kdl.serialize_node(kdl.Node("spawn-at-startup", args)))
    shell_lines: list[str] = []
    for item in shells:
        text = str(item).strip()
        if not text:
            continue
        shell_lines.append(kdl.serialize_node(kdl.Node("spawn-sh-at-startup", [text])))
    return {
        "spawn-at-startup": "\n".join(command_lines),
        "spawn-sh-at-startup": "\n".join(shell_lines),
    }, None


def apply_managed(
    managed_path: Path,
    values: dict[str, Any],
    raw_sections: dict[str, str] | None,
    reload_niri: bool = True,
) -> tuple[bool, str]:
    content = build_managed_text(values, raw_sections)
    ok, error = validate_kdl(managed_path, content)
    if not ok:
        return False, "Niri rejected the managed settings:\n" + error
    backup_file(managed_path)
    write_atomic(managed_path, content)
    message = "Saved and reloaded Niri."
    if reload_niri:
        result = run_command(["niri", "msg", "action", "load-config-file"])
        if result.returncode != 0:
            message = "Saved (reload failed: " + ((result.stderr or result.stdout).strip() or "unknown error") + ")"
    return True, message


def output_config(path: Path) -> dict[str, dict[str, Any]]:
    """Read per-output settings saved in outputs.kdl (fields Niri IPC omits)."""
    result: dict[str, dict[str, Any]] = {}
    if not path.exists():
        return result
    try:
        nodes = kdl.parse(path.read_text(encoding="utf-8"))
    except Exception:  # noqa: BLE001
        return result
    for node in nodes:
        if node.name != "output" or not node.args:
            continue
        name = str(node.args[0])
        fields: dict[str, Any] = {
            "vrr": "off",
            "backdrop_color": None,
            "background_color": None,
            "hot_corners": "inherit",
        }
        for child in node.children:
            if child.name == "variable-refresh-rate":
                on_demand = child.props.get("on-demand") is True or str(
                    child.props.get("on-demand", "")
                ).lower() == "true"
                fields["vrr"] = "on-demand" if on_demand else "on"
            elif child.name == "backdrop-color" and child.args:
                fields["backdrop_color"] = str(child.args[0])
            elif child.name == "background-color" and child.args:
                fields["background_color"] = str(child.args[0])
            elif child.name == "hot-corners":
                corners = [c.name for c in child.children if c.name in (
                    "off", "top-left", "top-right", "bottom-left", "bottom-right"
                )]
                if "off" in corners:
                    fields["hot_corners"] = "off"
                else:
                    known = [c for c in corners if c != "off"]
                    if len(known) == 4:
                        fields["hot_corners"] = "all"
                    elif len(known) == 1:
                        fields["hot_corners"] = known[0]
                    elif known:
                        fields["hot_corners"] = ", ".join(known)
            elif child.name == "layout":
                for sub in child.children:
                    if sub.name == "background-color" and sub.args:
                        fields["background_color"] = str(sub.args[0])
        result[name] = fields
    return result


HOT_CORNER_NAMES = ("top-left", "top-right", "bottom-left", "bottom-right")


def apply_outputs(
    outputs_path: Path,
    outputs: list[dict[str, Any]],
    reload_niri: bool = True,
) -> tuple[bool, str]:
    nodes: list[kdl.Node] = []
    for output in outputs:
        name = str(output["name"])
        children: list[kdl.Node] = []
        if not bool(output.get("enabled", True)):
            children.append(kdl.Node("off"))
        if output.get("mode"):
            children.append(kdl.Node("mode", [str(output["mode"])]))
        if output.get("scale") is not None:
            children.append(kdl.Node("scale", [float(output["scale"])]))
        if output.get("transform"):
            children.append(kdl.Node("transform", [transform_to_kdl(str(output["transform"]))]))
        if output.get("x") is not None and output.get("y") is not None:
            children.append(
                kdl.Node(
                    "position",
                    props={"x": int(output["x"]), "y": int(output["y"])},
                )
            )
        vrr = str(output.get("vrr") or "off").lower()
        if vrr == "on":
            children.append(kdl.Node("variable-refresh-rate"))
        elif vrr == "on-demand":
            children.append(kdl.Node("variable-refresh-rate", props={"on-demand": True}))
        if output.get("focus_at_startup"):
            children.append(kdl.Node("focus-at-startup"))
        backdrop = str(output.get("backdrop_color") or "").strip()
        if backdrop:
            children.append(kdl.Node("backdrop-color", [backdrop]))
        hot = str(output.get("hot_corners") or "inherit").strip().lower()
        if hot and hot != "inherit":
            corner_children: list[kdl.Node] = []
            if hot == "off":
                corner_children.append(kdl.Node("off"))
            elif hot == "all":
                corner_children.extend(kdl.Node(corner) for corner in HOT_CORNER_NAMES)
            else:
                for corner in hot.replace(";", ",").split(","):
                    corner = corner.strip()
                    if corner in HOT_CORNER_NAMES:
                        corner_children.append(kdl.Node(corner))
            if corner_children:
                children.append(kdl.Node("hot-corners", children=corner_children))
        background = str(output.get("background_color") or "").strip()
        if background:
            children.append(
                kdl.Node(
                    "layout",
                    children=[kdl.Node("background-color", [background])],
                )
            )
        nodes.append(kdl.Node("output", [name], children=children))
    content = kdl.serialize_nodes(nodes)
    if not content:
        content = ""
    ok, error = validate_kdl(outputs_path, content)
    if not ok:
        return False, "Niri rejected the output configuration:\n" + error
    backup_file(outputs_path)
    write_atomic(outputs_path, content)
    message = "Saved output configuration and reloaded Niri."
    if reload_niri:
        result = run_command(["niri", "msg", "action", "load-config-file"])
        if result.returncode != 0:
            message = "Saved outputs (reload failed: " + ((result.stderr or result.stdout).strip() or "unknown error") + ")"
    return True, message


def output_focus_flags(path: Path) -> dict[str, bool]:
    if not path.exists():
        return {}
    try:
        nodes = kdl.parse(path.read_text(encoding="utf-8"))
    except Exception:  # noqa: BLE001
        return {}
    flags: dict[str, bool] = {}
    for node in nodes:
        if node.name != "output" or not node.args:
            continue
        name = str(node.args[0])
        flags[name] = any(child.name == "focus-at-startup" for child in node.children)
    return flags


def query_outputs() -> list[dict[str, Any]]:
    result = run_command(["niri", "msg", "--json", "outputs"])
    if result.returncode != 0:
        return []
    try:
        raw = json.loads(result.stdout)
    except json.JSONDecodeError:
        return []
    outputs: list[dict[str, Any]] = []
    for name, data in raw.items():
        if not isinstance(data, dict):
            continue
        modes = data.get("modes") or []
        current_index = data.get("current_mode")
        current_mode = None
        if isinstance(current_index, int) and 0 <= current_index < len(modes):
            current_mode = modes[current_index]
        logical = data.get("logical") if isinstance(data.get("logical"), dict) else None
        mode_text = ""
        if isinstance(current_mode, dict):
            mode_text = (
                f"{int(current_mode.get('width', 0))}x{int(current_mode.get('height', 0))}"
                f"@{float(current_mode.get('refresh_rate', 0)) / 1000:.3f}"
            )
        outputs.append(
            {
                "name": name,
                "make": str(data.get("make", "") or ""),
                "model": str(data.get("model", "") or ""),
                "serial": str(data.get("serial", "") or ""),
                "description": " ".join(
                    part for part in [data.get("make", ""), data.get("model", ""), name] if part
                ),
                "enabled": logical is not None and current_mode is not None,
                "mode": mode_text,
                "modes": modes,
                "scale": float(logical.get("scale", 1.0)) if logical else 1.0,
                "transform": transform_to_kdl(str(logical.get("transform", "Normal"))) if logical else "normal",
                "x": int(logical.get("x", 0)) if logical else 0,
                "y": int(logical.get("y", 0)) if logical else 0,
                "focus_at_startup": False,
            }
        )
    outputs.sort(key=lambda item: item["name"])
    return outputs


def annotate_outputs(outputs: list[dict[str, Any]], outputs_path: Path) -> None:
    """Merge saved outputs.kdl fields and startup flags into queried outputs."""
    saved = output_config(outputs_path)
    focus_flags = output_focus_flags(outputs_path)
    for output in outputs:
        fields = saved.get(str(output.get("name", "")), {})
        for key, default in (
            ("vrr", "off"),
            ("backdrop_color", None),
            ("background_color", None),
            ("hot_corners", "inherit"),
        ):
            output[key] = fields.get(key, default)
        output["focus_at_startup"] = focus_flags.get(str(output.get("name", "")), False)


def transform_to_kdl(value: str) -> str:
    mapping = {
        "Normal": "normal",
        "90": "90",
        "180": "180",
        "270": "270",
        "Flipped": "flipped",
        "Flipped90": "flipped-90",
        "Flipped180": "flipped-180",
        "Flipped270": "flipped-270",
    }
    return mapping.get(value, value.lower())
