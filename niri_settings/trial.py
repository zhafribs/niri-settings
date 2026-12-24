"""Display Try mode with a detached automatic rollback."""
from __future__ import annotations

import json
import os
import subprocess
import sys
import time
import uuid
from pathlib import Path
from typing import Any

from . import config


def _dir() -> Path:
    return config.state_home() / "niri-settings"


def token_path() -> Path:
    return _dir() / "trial.json"


def result_path() -> Path:
    return _dir() / "trial.result.json"


def _write_json(path: Path, data: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + f".{os.getpid()}.tmp")
    with tmp.open("w", encoding="utf-8") as handle:
        json.dump(data, handle)
        handle.flush()
        os.fsync(handle.fileno())
    os.chmod(tmp, 0o600)
    os.replace(tmp, path)


def _read_json(path: Path) -> dict[str, Any] | None:
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    return data if isinstance(data, dict) and isinstance(data.get("id"), str) else None


def _result(token: dict[str, Any], restored: bool, reason: str) -> None:
    _write_json(
        result_path(),
        {"id": token.get("id", ""), "restored": restored, "reason": reason, "at_ms": int(time.time() * 1000)},
    )


def _restore_files(token: dict[str, Any]) -> None:
    files = token.get("files")
    if not isinstance(files, list):
        return
    for item in files:
        if not isinstance(item, dict) or not isinstance(item.get("path"), str):
            continue
        path = Path(item["path"])
        if item.get("existed"):
            config.write_atomic(path, str(item.get("content", "")))
        else:
            path.unlink(missing_ok=True)


def _reload_niri() -> None:
    try:
        config.run_command(["niri", "msg", "action", "load-config-file"])
    except Exception:
        pass


def arm(config_path: Path, outputs_path: Path, seconds: int = 30) -> dict[str, Any]:
    existing = _read_json(token_path())
    if existing is not None and time.time() * 1000 < float(existing.get("deadline_ms", 0)):
        raise RuntimeError("Another display trial is still waiting for an answer.")
    snapshot: list[dict[str, Any]] = []
    for path in (outputs_path,):
        existed = path.is_file()
        entry: dict[str, Any] = {"path": str(path), "existed": existed}
        if existed:
            entry["content"] = path.read_text(encoding="utf-8")
        snapshot.append(entry)
    token = {
        "id": uuid.uuid4().hex,
        "config": str(config_path),
        "seconds": int(seconds),
        "deadline_ms": int(time.time() * 1000) + int(seconds) * 1000,
        "files": snapshot,
    }
    path = token_path()
    _write_json(path, token)
    result_path().unlink(missing_ok=True)
    try:
        subprocess.Popen(
            [sys.executable, "-m", "niri_settings", "--backend-trial-watch", str(path)],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            start_new_session=True,
            env=os.environ.copy(),
        )
    except Exception:
        path.unlink(missing_ok=True)
        raise
    return token


def keep(trial_id: str, config_path: Path) -> dict[str, Any] | None:
    path = token_path()
    token = _read_json(path)
    if token is None or token.get("id") != trial_id or token.get("config") != str(config_path):
        return None
    path.unlink(missing_ok=True)
    _result(token, False, "kept")
    return token


def restore_now(trial_id: str, config_path: Path) -> bool:
    path = token_path()
    token = _read_json(path)
    if token is None or token.get("id") != trial_id or token.get("config") != str(config_path):
        return False
    path.unlink(missing_ok=True)
    _restore_files(token)
    _reload_niri()
    _result(token, True, "go-back")
    return True


def discard(trial_id: str) -> None:
    path = token_path()
    token = _read_json(path)
    if token is not None and token.get("id") == trial_id:
        path.unlink(missing_ok=True)


def pending(config_path: Path) -> dict[str, Any]:
    token = _read_json(token_path())
    if token is None or token.get("config") != str(config_path):
        return {"active": False}
    deadline = float(token.get("deadline_ms", 0))
    if time.time() * 1000 >= deadline:
        return {"active": False}
    return {"active": True, "id": token["id"], "deadline_ms": int(deadline)}


def outcome(trial_id: str) -> dict[str, Any]:
    result = _read_json(result_path())
    if result is not None and result.get("id") == trial_id:
        restored = bool(result.get("restored"))
        reason = str(result.get("reason", ""))
        return {"ended": True, "restored": restored, "kept": reason == "kept", "reason": reason}
    if _read_json(token_path()) is None:
        return {"ended": True, "restored": False, "kept": False, "reason": "unknown"}
    return {"ended": False}


def watch(token_file: Path) -> int:
    token = _read_json(token_file)
    if token is None:
        return 0
    trial_id = token["id"]
    deadline = float(token.get("deadline_ms", 0))
    while time.time() * 1000 < deadline:
        time.sleep(min(0.5, max(0.01, (deadline - time.time() * 1000) / 1000)))
    current = _read_json(token_file)
    if current is None or current.get("id") != trial_id:
        return 0
    _restore_files(current)
    _reload_niri()
    _result(current, True, "timeout")
    try:
        token_file.unlink(missing_ok=True)
    except OSError:
        pass
    return 0
