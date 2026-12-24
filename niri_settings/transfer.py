"""Export/import a portable Niri Settings bundle with import preview."""
from __future__ import annotations

import json
import os
import time
from pathlib import Path
from typing import Any

from . import config, profiles

BUNDLE_VERSION = 1


def _components(
    config_path: Path, managed_path: Path, outputs_path: Path
) -> list[tuple[str, str, Path]]:
    return [
        ("managed", "Managed overrides", managed_path),
        ("binds", "Keybinds", config_path.parent / "binds.kdl"),
        ("outputs", "Outputs", outputs_path),
    ]


def _read_optional(path: Path) -> str | None:
    try:
        return path.read_text(encoding="utf-8") if path.is_file() else None
    except OSError:
        return None


def export_bundle(
    config_path: Path, managed_path: Path, outputs_path: Path, dest: str
) -> dict[str, Any]:
    text = str(dest).strip()
    if not text:
        return {"ok": False, "message": "Enter a destination path first."}
    destination = Path(text).expanduser()
    if destination.exists() and destination.is_dir():
        return {"ok": False, "message": "Destination is a directory; choose a file path."}
    profile_data: list[dict[str, Any]] = []
    profile_path = profiles.profiles_path()
    if profile_path.is_file():
        try:
            decoded = json.loads(profile_path.read_text(encoding="utf-8"))
            if isinstance(decoded, dict) and isinstance(decoded.get("profiles"), list):
                profile_data = [item for item in decoded["profiles"] if isinstance(item, dict)]
        except (OSError, ValueError):
            profile_data = []
    bundle = {
        "version": BUNDLE_VERSION,
        "app": "niri-settings",
        "created_ms": int(time.time() * 1000),
        "managed": _read_optional(managed_path),
        "binds": _read_optional(config_path.parent / "binds.kdl"),
        "outputs": _read_optional(outputs_path),
        "display_profiles": profile_data,
    }
    try:
        destination.parent.mkdir(parents=True, exist_ok=True)
        config.write_atomic(destination, json.dumps(bundle, indent=2) + "\n")
        try:
            os.chmod(destination, 0o600)
        except OSError:
            pass
    except OSError as error:
        return {"ok": False, "message": f"Could not export bundle: {error}"}
    files = sum(1 for key in ("managed", "binds", "outputs") if bundle.get(key) is not None)
    return {
        "ok": True,
        "message": f"Exported {files} file(s) and {len(profile_data)} display profile(s) to {destination}.",
        "path": str(destination),
    }


def _load_bundle(source: str) -> tuple[Path | None, dict[str, Any] | None, str]:
    text = str(source).strip()
    if not text:
        return None, None, "Enter a bundle path first."
    path = Path(text).expanduser()
    if not path.is_file():
        return None, None, f"Bundle not found: {path}"
    try:
        decoded = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        return None, None, f"Could not read bundle: {error}"
    if not isinstance(decoded, dict) or decoded.get("version") != BUNDLE_VERSION:
        return None, None, "Not a Niri Settings bundle (version 1 expected)."
    return path, decoded, ""


def preview_import(
    config_path: Path, managed_path: Path, outputs_path: Path, source: str
) -> dict[str, Any]:
    path, bundle, error = _load_bundle(source)
    if error or path is None or bundle is None:
        return {"ok": False, "message": error}
    items: list[dict[str, Any]] = []
    for key, label, target in _components(config_path, managed_path, outputs_path):
        content = bundle.get(key)
        if content is None:
            continue
        if not isinstance(content, str):
            return {"ok": False, "message": f"Bundle entry '{key}' is not text."}
        try:
            current = target.read_text(encoding="utf-8") if target.is_file() else ""
        except OSError:
            current = ""
        items.append(
            {
                "key": key,
                "label": label,
                "path": str(target),
                "changed": content != current,
                "exists": target.is_file(),
                "bytes": len(content.encode("utf-8")),
            }
        )
    raw_profiles = bundle.get("display_profiles")
    if raw_profiles is not None and not isinstance(raw_profiles, list):
        return {"ok": False, "message": "Bundle display_profiles entry is not a list."}
    profile_count = 0
    if isinstance(raw_profiles, list):
        profile_count = sum(
            1 for item in raw_profiles
            if isinstance(item, dict) and isinstance(item.get("name"), str) and item.get("name", "").strip()
        )
    return {
        "ok": True,
        "path": str(path),
        "items": items,
        "profiles": profile_count,
        "message": f"Preview: {len([i for i in items if i['changed']])} changed file(s), {profile_count} display profile(s).",
    }


def _rollback_profiles(path: Path, old_text: str | None) -> None:
    try:
        if old_text is None:
            path.unlink(missing_ok=True)
        else:
            config.write_atomic(path, old_text)
    except OSError:
        pass


def apply_import(
    config_path: Path, managed_path: Path, outputs_path: Path, source: str
) -> dict[str, Any]:
    path, bundle, error = _load_bundle(source)
    if error or path is None or bundle is None:
        return {"ok": False, "message": error}
    pending_writes: list[tuple[str, str, Path, str, bool, str | None]] = []
    for key, label, target in _components(config_path, managed_path, outputs_path):
        content = bundle.get(key)
        if content is None:
            continue
        if not isinstance(content, str):
            return {"ok": False, "message": f"Bundle entry '{key}' is not text."}
        try:
            current = target.read_text(encoding="utf-8") if target.is_file() else None
        except OSError:
            current = None
        if current == content:
            continue
        ok, validate_error = config.validate_kdl(target, content)
        if not ok:
            return {
                "ok": False,
                "message": f"Niri rejected imported {label.lower()}:\n{validate_error}",
            }
        pending_writes.append((key, label, target, content, current is not None, current))

    profile_records = bundle.get("display_profiles")
    if profile_records is not None and not isinstance(profile_records, list):
        return {"ok": False, "message": "Bundle display_profiles entry is not a list."}

    written: list[tuple[Path, bool, str | None]] = []
    profiles_path = profiles.profiles_path()
    old_profiles_text: str | None = None
    try:
        old_profiles_text = profiles_path.read_text(encoding="utf-8") if profiles_path.is_file() else None
    except OSError:
        old_profiles_text = None

    try:
        for _key, _label, target, content, existed, old_content in pending_writes:
            if existed:
                config.backup_file(target)
            config.write_atomic(target, content)
            written.append((target, existed, old_content))
        imported_profiles = 0
        if isinstance(profile_records, list):
            cleaned = profiles.replace_profiles(profile_records)
            imported_profiles = len(cleaned)
        if config_path.exists():
            result = config.run_command(["niri", "validate", "-c", str(config_path)])
            if result.returncode != 0:
                detail = (result.stderr or result.stdout).strip() or "niri validate failed"
                for target, existed, old_content in reversed(written):
                    try:
                        if existed and old_content is not None:
                            config.write_atomic(target, old_content)
                        elif not existed:
                            target.unlink(missing_ok=True)
                    except OSError:
                        pass
                if isinstance(profile_records, list):
                    _rollback_profiles(profiles_path, old_profiles_text)
                return {
                    "ok": False,
                    "message": f"Import rolled back; niri rejected the combined config:\n{detail}",
                }
    except OSError as error:
        return {"ok": False, "message": f"Could not import bundle: {error}"}

    reload_error = ""
    try:
        reload_result = config.run_command(["niri", "msg", "action", "load-config-file"])
        if reload_result.returncode != 0:
            reload_error = (reload_result.stderr or reload_result.stdout).strip() or "unknown error"
    except Exception as error:  # noqa: BLE001
        reload_error = str(error)
    outputs_changed = any(key == "outputs" for key, *_ in pending_writes)
    if outputs_changed and not reload_error:
        try:
            from . import backend

            backend._run_output_save()  # noqa: SLF001
        except Exception:  # noqa: BLE001
            pass
    message = f"Imported {len(written)} file(s) and {imported_profiles} display profile(s)."
    if reload_error:
        return {"ok": True, "message": message + f" Niri reload failed: {reload_error}"}
    return {"ok": True, "message": message + " Reloaded Niri."}
