"""Read-only configuration checks and repair hints."""
from __future__ import annotations

import os
import shlex
import shutil
from pathlib import Path
from typing import Any

from . import config, kdl

SHELL_META = set(";|&<>`$()\n")


def included_paths(path: Path, _seen: set[Path] | None = None) -> set[Path]:
    result: set[Path] = set()
    if not path.exists():
        return result
    seen = set() if _seen is None else _seen
    try:
        key = path.resolve()
    except OSError:
        key = path
    if key in seen:
        return result
    seen.add(key)
    try:
        nodes = kdl.parse(path.read_text(encoding="utf-8"))
    except Exception:  # noqa: BLE001
        return result
    for node in nodes:
        if node.name != "include" or not node.args or not isinstance(node.args[0], str):
            continue
        include_path = kdl._expand_path(node.args[0], path.parent)
        try:
            resolved = include_path.resolve()
        except OSError:
            resolved = include_path
        result.add(resolved)
        if include_path.exists():
            result |= included_paths(include_path, seen)
    return result


def _command_exists(command: str) -> bool:
    command = command.strip().strip("\"'")
    if not command:
        return True
    if command.startswith("$") or command.startswith("%"):
        return True
    if "/" in command:
        path = Path(os.path.expanduser(command))
        return path.exists() and os.access(path, os.X_OK)
    return shutil.which(command) is not None


def _shell_command_exists(command: str) -> bool:
    if any(ch in SHELL_META for ch in command):
        return True
    try:
        parts = shlex.split(command)
    except ValueError:
        return True
    while parts and "=" in parts[0] and not parts[0].startswith("="):
        parts = parts[1:]
    if not parts:
        return True
    head = parts[0]
    if head in {"exec", "env"} and len(parts) > 1:
        head = parts[1]
    return _command_exists(head)


def _collect_programs(
    nodes: list[kdl.Node], source: str, found: dict[str, set[str]]
) -> None:
    for node in nodes:
        command = ""
        if node.name == "spawn" and node.args:
            command = str(node.args[0]).strip()
        elif node.name == "spawn-at-startup" and node.args:
            command = str(node.args[0]).strip()
        elif node.name in ("spawn-sh", "spawn-sh-at-startup") and node.args:
            command = str(node.args[0]).strip()
            if command and not _shell_command_exists(command):
                try:
                    tokens = shlex.split(command)
                except ValueError:
                    tokens = []
                while tokens and "=" in tokens[0] and not tokens[0].startswith("="):
                    tokens = tokens[1:]
                if tokens and tokens[0] in {"exec", "env"} and len(tokens) > 1:
                    tokens = tokens[1:]
                if tokens:
                    found.setdefault(tokens[0], set()).add(source)
            command = ""
        if command and not _command_exists(command):
            found.setdefault(command, set()).add(source)
        if node.children:
            _collect_programs(node.children, source, found)


def _bindings_nodes(config_path: Path) -> list[kdl.Node]:
    binds_path = config_path.parent / "binds.kdl"
    if not binds_path.exists():
        return []
    try:
        return kdl.parse(binds_path.read_text(encoding="utf-8"))
    except Exception:  # noqa: BLE001
        return []


def _duplicate_chords(nodes: list[kdl.Node]) -> dict[str, int]:
    counts: dict[str, int] = {}
    for node in nodes:
        if node.name != "binds":
            continue
        for chord in node.children:
            counts[chord.name] = counts.get(chord.name, 0) + 1
    return {chord: count for chord, count in counts.items() if count > 1}


def _item(severity: str, title: str, detail: str, fix: str = "") -> dict[str, str]:
    return {"severity": severity, "title": title, "detail": detail, "fix": fix}


def run_checks(
    config_path: Path, managed_path: Path, outputs_path: Path
) -> list[dict[str, str]]:
    items: list[dict[str, str]] = []
    binds_path = config_path.parent / "binds.kdl"

    if not config_path.exists():
        items.append(
            _item(
                "warning",
                "Base config not found",
                f"{config_path} does not exist.",
                "Start Niri once or create config.kdl before saving settings.",
            )
        )
        return items

    try:
        config_nodes = kdl.load_with_includes(config_path)
    except Exception as error:  # noqa: BLE001
        items.append(
            _item(
                "error",
                "Config include tree could not be read",
                str(error),
            )
        )
        config_nodes = []

    validate = config.run_command(["niri", "validate", "-c", str(config_path)])
    if validate.returncode != 0:
        detail = (validate.stderr or validate.stdout).strip() or "niri validate failed"
        items.append(
            _item(
                "error",
                "niri validate rejects config.kdl",
                detail,
                "Fix the reported syntax or value and run Check again.",
            )
        )

    includes = included_paths(config_path)

    def require_include(path: Path, label: str, required_when_exists: bool = True) -> None:
        if not path.exists() or (not required_when_exists and path == managed_path):
            return
        try:
            resolved = path.resolve()
        except OSError:
            resolved = path
        if resolved in includes:
            return
        try:
            shown = path.relative_to(config_path.parent)
        except ValueError:
            shown = path
        items.append(
            _item(
                "warning",
                f"{label} is not included",
                f"{path} exists but is not loaded by {config_path}.",
                f'Add `include "{shown}" optional=true` to config.kdl, or remove the unused file.',
            )
        )

    if managed_path.exists():
        try:
            managed_resolved = managed_path.resolve()
        except OSError:
            managed_resolved = managed_path
        if managed_resolved not in includes:
            items.append(
                _item(
                    "warning",
                    "Managed overrides are not included",
                    f"{managed_path.name} exists but {config_path.name} does not load it.",
                    f'Add `include "{managed_path.name}" optional=true` near the end of config.kdl.',
                )
            )
    require_include(binds_path, "binds.kdl")
    require_include(outputs_path, "outputs.kdl")

    config_dir = config_path.parent
    if config_dir.is_dir():
        known = {
            config_path.resolve(),
            managed_path.resolve() if managed_path.exists() else None,
            binds_path.resolve() if binds_path.exists() else None,
            outputs_path.resolve() if outputs_path.exists() else None,
        }
        for path in sorted(config_dir.glob("*.kdl")):
            try:
                resolved = path.resolve()
            except OSError:
                continue
            if resolved in known or resolved in includes:
                continue
            if path.is_symlink() or path.stat().st_size == 0:
                continue
            try:
                shown = path.relative_to(config_dir)
            except ValueError:
                shown = path
            items.append(
                _item(
                    "warning",
                    f"{path.name} is not loaded",
                    f"{path} sits beside config.kdl but no include references it.",
                    f'Add `include "{shown}" optional=true` if this file should apply.',
                )
            )

    bind_nodes = _bindings_nodes(config_path)
    duplicate_chords = _duplicate_chords(bind_nodes)
    for chord, count in sorted(duplicate_chords.items()):
        items.append(
            _item(
                "error",
                f"Duplicate keybind chord: {chord}",
                f"{chord} is bound {count} times in binds.kdl; Niri rejects duplicate shortcuts.",
                "Keep one binding for this chord and move the other action to a different chord.",
            )
        )

    programs: dict[str, set[str]] = {}
    _collect_programs(config_nodes, "config.kdl", programs)
    if bind_nodes:
        _collect_programs(bind_nodes, "binds.kdl", programs)
    if managed_path.exists():
        try:
            managed_nodes = kdl.parse(managed_path.read_text(encoding="utf-8"))
            _collect_programs(managed_nodes, managed_path.name, programs)
        except Exception:  # noqa: BLE001
            pass
    for program, sources in sorted(programs.items()):
        if not program or program.startswith("-"):
            continue
        where = ", ".join(sorted(sources))
        if _command_exists(program):
            continue
        items.append(
            _item(
                "warning",
                f"Program not found: {program}",
                f"Referenced by {where}, but `{program}` is not on PATH.",
                "Install the program, set its absolute path, or update the binding.",
            )
        )

    return items


def summary(items: list[dict[str, str]]) -> dict[str, Any]:
    errors = sum(1 for item in items if item.get("severity") == "error")
    warnings = sum(1 for item in items if item.get("severity") == "warning")
    return {"errors": errors, "warnings": warnings, "total": len(items)}
