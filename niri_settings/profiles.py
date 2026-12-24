"""Saved display profiles keyed by the connected monitor set."""
from __future__ import annotations

import json
import os
import stat
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

from . import config

PROFILE_KEYS = (
    "enabled",
    "mode",
    "scale",
    "transform",
    "x",
    "y",
    "focus_at_startup",
    "vrr",
    "backdrop_color",
    "background_color",
    "hot_corners",
)


def profiles_path() -> Path:
    return config.state_home() / "niri-settings" / "display-profiles.json"


def replace_profiles(profiles: list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Validate and store imported profile records; returns accepted records."""
    cleaned: list[dict[str, Any]] = []
    for profile in profiles:
        if not isinstance(profile, dict):
            continue
        name = profile.get("name")
        monitors = profile.get("monitors")
        if not isinstance(name, str) or not name.strip() or not isinstance(monitors, list):
            continue
        kept = []
        for monitor in monitors:
            if not isinstance(monitor, dict):
                continue
            identity = monitor.get("identity")
            settings = monitor.get("settings")
            if not isinstance(identity, str) or not isinstance(settings, dict):
                continue
            filtered = {key: settings.get(key) for key in PROFILE_KEYS if key in settings}
            kept.append(
                {
                    "name": str(monitor.get("name", "") or ""),
                    "identity": identity,
                    "description": str(monitor.get("description", "") or ""),
                    "settings": filtered,
                }
            )
        if kept:
            cleaned.append({"name": name.strip(), "auto": bool(profile.get("auto", False)), "monitors": kept})
    _store(cleaned)
    return cleaned


def _load() -> list[dict[str, Any]]:
    path = profiles_path()
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return []
    profiles = data.get("profiles") if isinstance(data, dict) else None
    if not isinstance(profiles, list):
        return []
    result = []
    for item in profiles:
        if isinstance(item, dict) and isinstance(item.get("name"), str):
            monitors = item.get("monitors")
            if isinstance(monitors, list):
                result.append(item)
    return result


def _store(profiles: list[dict[str, Any]]) -> None:
    path = profiles_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    text = json.dumps({"version": 1, "profiles": profiles}, indent=2) + "\n"
    config.write_atomic(path, text)
    try:
        os.chmod(path, 0o600)
    except OSError:
        pass


def output_identity(output: dict[str, Any]) -> str:
    name = str(output.get("name", "") or "")
    make = str(output.get("make", "") or "").strip()
    model = str(output.get("model", "") or "").strip()
    serial = str(output.get("serial", "") or "").strip()
    if make or model:
        if serial:
            return f"hw:{make}|{model}|{serial}"
        return f"hw:{make}|{model}|{name}"
    return f"name:{name}"


def _current_outputs(outputs_path: Path) -> list[dict[str, Any]]:
    outputs = config.query_outputs()
    config.annotate_outputs(outputs, outputs_path)
    return outputs


def _monitor_label(output: dict[str, Any]) -> str:
    return str(output.get("description") or output.get("name") or "")


def _profile_identities(profile: dict[str, Any]) -> list[str]:
    monitors = profile.get("monitors")
    if not isinstance(monitors, list):
        return []
    identities = []
    for monitor in monitors:
        if isinstance(monitor, dict) and isinstance(monitor.get("identity"), str):
            identities.append(monitor["identity"])
    return identities


def _profile_monitors(profile: dict[str, Any]) -> list[dict[str, Any]]:
    monitors = profile.get("monitors")
    if not isinstance(monitors, list):
        return []
    return [monitor for monitor in monitors if isinstance(monitor, dict)]


def list_profiles(
    config_path: Path, outputs_path: Path, outputs: list[dict[str, Any]] | None = None
) -> list[dict[str, Any]]:
    del config_path  # part of the CLI contract; profiles are state-global
    current = _current_outputs(outputs_path) if outputs is None else outputs
    current_ids = {output_identity(output) for output in current}
    result: list[dict[str, Any]] = []
    for profile in _load():
        monitors = _profile_monitors(profile)
        identities = _profile_identities(profile)
        names = [str(monitor.get("description") or monitor.get("name") or "") for monitor in monitors]
        joins = ", ".join(name for name in names if name)
        output_count = len(monitors)
        summary = f"{output_count} display{'s' if output_count != 1 else ''}"
        if joins:
            summary += f" · {joins}"
        result.append(
            {
                "name": str(profile.get("name", "")),
                "summary": summary,
                "outputs": output_count,
                "matches": bool(identities) and set(identities) == current_ids and len(identities) == len(current_ids),
                "auto": bool(profile.get("auto", False)),
            }
        )
    return result


def save_profile(
    config_path: Path, outputs_path: Path, name: str, auto: bool = False
) -> dict[str, Any]:
    del config_path
    clean = str(name).strip()
    if not clean:
        return {"ok": False, "message": "Enter a profile name first."}
    if len(clean) > 80:
        return {"ok": False, "message": "Profile name is too long (80 characters max)."}
    outputs = _current_outputs(outputs_path)
    if not outputs:
        return {"ok": False, "message": "No connected outputs to save."}
    monitors = []
    for output in outputs:
        settings = {key: output.get(key) for key in PROFILE_KEYS}
        monitors.append(
            {
                "name": str(output.get("name", "")),
                "identity": output_identity(output),
                "description": _monitor_label(output),
                "settings": settings,
            }
        )
    profiles = _load()
    record = {"name": clean, "auto": bool(auto), "monitors": monitors}
    replaced = False
    for index, existing in enumerate(profiles):
        if existing.get("name") == clean:
            profiles[index] = record
            replaced = True
            break
    if not replaced:
        profiles.append(record)
    _store(profiles)
    return {"ok": True, "message": f"{'Updated' if replaced else 'Saved'} display profile \"{clean}\"."}


def delete_profile(name: str) -> dict[str, Any]:
    clean = str(name).strip()
    profiles = _load()
    remaining = [profile for profile in profiles if profile.get("name") != clean]
    if len(remaining) == len(profiles):
        return {"ok": False, "message": f"Display profile \"{clean}\" was not found."}
    _store(remaining)
    return {"ok": True, "message": f"Deleted display profile \"{clean}\"."}


def _watch_pid_path() -> Path:
    return config.state_home() / "niri-settings" / "display-profiles-watch.pid"


def _watch_state_path() -> Path:
    return config.state_home() / "niri-settings" / "display-profiles-watch.json"


def _pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    try:
        os.kill(pid, 0)
    except OSError:
        return False
    return True


def ensure_watcher(config_path: Path, managed_path: Path, outputs_path: Path) -> None:
    if not any(profile.get("auto") for profile in _load()):
        return
    pid_path = _watch_pid_path()
    try:
        pid = int(pid_path.read_text(encoding="utf-8").strip())
    except (OSError, ValueError):
        pid = 0
    if _pid_alive(pid):
        return
    try:
        subprocess.Popen(
            [
                sys.executable,
                "-m",
                "niri_settings",
                "--backend-profile-watch",
                "--config",
                str(config_path),
                "--managed",
                str(managed_path),
                "--outputs",
                str(outputs_path),
            ],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            start_new_session=True,
            env=os.environ.copy(),
        )
    except Exception:  # noqa: BLE001
        pass


def _watch_signature(outputs: list[dict[str, Any]]) -> str:
    return "|".join(sorted(output_identity(output) for output in outputs))


def _profile_already_applied(profile: dict[str, Any], outputs: list[dict[str, Any]]) -> bool:
    by_identity = {output_identity(output): output for output in outputs}
    monitors = _profile_monitors(profile)
    if not monitors:
        return True
    for monitor in monitors:
        output = by_identity.get(str(monitor.get("identity", "")))
        settings = monitor.get("settings")
        if output is None or not isinstance(settings, dict):
            return False
        for field in PROFILE_KEYS:
            if field not in settings:
                continue
            current = output.get(field)
            expected = settings.get(field)
            if field in ("backdrop_color", "background_color"):
                current = current or None
                expected = expected or None
            elif field in ("scale",):
                try:
                    current = float(current)
                    expected = float(expected)
                except (TypeError, ValueError):
                    pass
            elif field in ("x", "y", "enabled", "focus_at_startup"):
                try:
                    current = int(bool(current)) if field in ("enabled", "focus_at_startup") else int(current)
                    expected = int(bool(expected)) if field in ("enabled", "focus_at_startup") else int(expected)
                except (TypeError, ValueError):
                    pass
            if current != expected:
                return False
    return True


def _refresh_niri_socket() -> None:
    """Find niri's socket for services started before the session exported it."""
    current = os.environ.get("NIRI_SOCKET", "")
    if current and Path(current).exists():
        return
    runtime = Path(os.environ.get("XDG_RUNTIME_DIR") or f"/run/user/{os.getuid()}")
    candidates: list[tuple[float, Path]] = []
    try:
        for path in runtime.glob("niri.*.sock"):
            try:
                mode = path.stat().st_mode
            except OSError:
                continue
            if stat.S_ISSOCK(mode):
                candidates.append((path.stat().st_mtime, path))
    except OSError:
        return
    if candidates:
        candidates.sort(key=lambda item: item[0], reverse=True)
        os.environ["NIRI_SOCKET"] = str(candidates[0][1])


def watch(
    config_path: Path, managed_path: Path, outputs_path: Path, persistent: bool = False
) -> int:
    pid_path = _watch_pid_path()
    pid_path.parent.mkdir(parents=True, exist_ok=True)
    try:
        existing = int(pid_path.read_text(encoding="utf-8").strip())
    except (OSError, ValueError):
        existing = 0
    if existing != os.getpid() and _pid_alive(existing):
        return 0
    pid_path.write_text(str(os.getpid()), encoding="utf-8")
    try:
        last_signature = ""
        try:
            state = json.loads(_watch_state_path().read_text(encoding="utf-8"))
            if isinstance(state, dict) and isinstance(state.get("signature"), str):
                last_signature = state["signature"]
        except (OSError, ValueError):
            pass
        while True:
            _refresh_niri_socket()
            auto_profiles = [profile for profile in _load() if profile.get("auto")]
            if not auto_profiles:
                if not persistent:
                    return 0
                time.sleep(1.5)
                continue
            outputs = _current_outputs(outputs_path)
            signature = _watch_signature(outputs)
            if signature != last_signature:
                identity_set = {output_identity(output) for output in outputs}
                match = None
                for profile in auto_profiles:
                    identities = _profile_identities(profile)
                    if identities and set(identities) == identity_set and len(identities) == len(identity_set):
                        match = profile
                        break
                if match is not None and not _profile_already_applied(match, outputs):
                    apply_profile(config_path, managed_path, outputs_path, str(match.get("name", "")))
                try:
                    config.write_atomic(
                        _watch_state_path(),
                        json.dumps({"signature": signature}) + "\n",
                    )
                except OSError:
                    pass
                last_signature = signature
            time.sleep(1.5)
    finally:
        try:
            if pid_path.read_text(encoding="utf-8").strip() == str(os.getpid()):
                pid_path.unlink(missing_ok=True)
        except OSError:
            pass


def apply_profile(
    config_path: Path, managed_path: Path, outputs_path: Path, name: str
) -> dict[str, Any]:
    clean = str(name).strip()
    profiles = _load()
    profile = next((item for item in profiles if item.get("name") == clean), None)
    if profile is None:
        return {"ok": False, "message": f"Display profile \"{clean}\" was not found."}
    monitors = _profile_monitors(profile)
    if not monitors:
        return {"ok": False, "message": f"Display profile \"{clean}\" is empty."}
    current = _current_outputs(outputs_path)
    by_identity = {output_identity(output): output for output in current}
    expected = {str(monitor.get("identity", "")) for monitor in monitors}
    actual = set(by_identity)
    if expected != actual:
        needed = ", ".join(
            str(monitor.get("name") or monitor.get("description") or "") for monitor in monitors
        )
        return {
            "ok": False,
            "message": f"Connected displays do not match profile \"{clean}\" (needs {needed}).",
        }
    values: dict[str, Any] = {}
    for monitor in monitors:
        identity = str(monitor.get("identity", ""))
        output = by_identity.get(identity)
        settings = monitor.get("settings")
        if output is None or not isinstance(settings, dict):
            continue
        output_name = str(output.get("name", ""))
        for field in PROFILE_KEYS:
            if field not in settings:
                continue
            value = settings[field]
            if field in ("backdrop_color", "background_color"):
                value = value or None
            values[f"display.{output_name}.{field}"] = value
    if not values:
        return {"ok": False, "message": f"Display profile \"{clean}\" has no settings to apply."}
    from . import backend

    result = backend.backend_apply(config_path, managed_path, outputs_path, {"values": values})
    if result.get("ok"):
        result["message"] = f"Applied display profile \"{clean}\" and reloaded Niri."
    return result
