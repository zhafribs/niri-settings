from __future__ import annotations

import argparse
import json
import tempfile
from pathlib import Path

from . import __version__, config
from .schema import SETTINGS


def list_settings(as_json: bool = False) -> None:
    if as_json:
        document = [
            {
                "page": setting.page,
                "section": setting.section,
                "key": setting.key,
                "label": setting.label,
                "kind": setting.kind,
                "form": setting.form,
                "default": setting.default,
                "choices": setting.choices,
                "description": setting.description,
                "kdl_path": list(setting.path),
            }
            for setting in SETTINGS
        ]
        print(json.dumps(document, indent=2))
        return
    current_page = None
    current_section = None
    for setting in SETTINGS:
        if setting.page != current_page:
            print(f"\n# {setting.page}")
            current_page = setting.page
            current_section = None
        if setting.section != current_section:
            print(f"\n## {setting.section}")
            current_section = setting.section
        extra = ""
        if setting.choices:
            extra = f" [{', '.join(setting.choices)}]"
        default = setting.default
        if isinstance(default, (dict, list)):
            default = json.dumps(default)
        print(f"- `{setting.key}` — {setting.label} ({setting.kind}{extra}, default: {default})")


def self_test() -> None:
    from . import kdl

    sample = '''
// comment
input {
    keyboard {
        xkb {
            layout "us"
        }
        numlock
    }
    touchpad {
        tap
        natural-scroll
        accel-speed 0.2
    }
}
layout {
    gaps 8
    focus-ring {
        off
    }
    shadow {
        on
        offset x=0 y=5
    }
    preset-column-widths {
        proportion 0.5
        fixed 1000
    }
}
binds {
    Mod+T { spawn "kitty"; }
}
'''
    default_values, _ = config.resolve_settings([])
    assert default_values["gestures.hot-corners.top-left"] is True
    assert default_values["gestures.hot-corners.off"] is False
    off_nodes = kdl.parse("gestures {\n    hot-corners {\n        off\n    }\n}\n")
    off_values, _ = config.resolve_settings(off_nodes)
    assert off_values["gestures.hot-corners.off"] is True
    assert off_values["gestures.hot-corners.top-left"] is False
    corner_nodes = kdl.parse("gestures {\n    hot-corners {\n        top-right\n    }\n}\n")
    corner_values, _ = config.resolve_settings(corner_nodes)
    assert corner_values["gestures.hot-corners.top-right"] is True
    assert corner_values["gestures.hot-corners.top-left"] is False

    nodes = kdl.parse(sample)
    assert nodes[0].name == "input"
    values, found = config.resolve_settings(nodes)
    assert values["input.keyboard.xkb.layout"] == "us"
    assert values["input.keyboard.numlock"] is True
    assert abs(values["input.touchpad.accel-speed"] - 0.2) < 1e-6
    assert values["layout.gaps"] == 8
    assert values["layout.focus-ring.enabled"] is False
    assert values["layout.shadow.enabled"] is True
    assert values["layout.preset-column-widths"] == ["proportion 0.5", "fixed 1000"]
    assert values["layout.shadow.offset.y"] == 5
    managed = {
        "layout.gaps": 12,
        "layout.shadow.enabled": True,
        "layout.shadow.offset.x": 2,
        "input.keyboard.numlock": True,
        "input.keyboard.xkb.layout": "gb",
        "layout.preset-column-widths": ["proportion 0.33333", "proportion 0.5"],
        "layout.focus-ring.active-color": "#cbbeff",
    }
    text = config.build_managed_text(managed)
    assert "gaps 12" in text
    assert "layout" in text and "focus-ring" in text
    reparsed = kdl.parse(text)
    roundtrip, _ = config.resolve_settings(reparsed, base_values={})
    assert roundtrip["layout.gaps"] == 12
    assert roundtrip["input.keyboard.xkb.layout"] == "gb"
    assert roundtrip["layout.shadow.enabled"] is True
    assert roundtrip["layout.shadow.offset.x"] == 2
    assert roundtrip["layout.preset-column-widths"] == ["proportion 0.33333", "proportion 0.5"]
    # Syntax check via niri validate when niri is installed.
    if command_available("niri"):
        with tempfile.TemporaryDirectory() as directory:
            candidate = Path(directory) / "candidate.kdl"
            ok, error = config.validate_kdl(candidate, text)
            assert ok, error

    import os

    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        state_dir = root / "state"
        config_dir = root / "config" / "niri"
        config_dir.mkdir(parents=True)
        config_path = config_dir / "config.kdl"
        managed_path = config_dir / "niri-settings.kdl"
        outputs_path = config_dir / "outputs.kdl"
        config_path.write_text('include "niri-settings.kdl" optional=true\n', encoding="utf-8")
        managed_original = "// managed\nlayout {\n    gaps 8\n}\n"
        managed_path.write_text(managed_original, encoding="utf-8")
        outputs_original = 'output "DP-1" {\n    scale 1\n}\n'
        outputs_path.write_text(outputs_original, encoding="utf-8")
        old_state = os.environ.get("XDG_STATE_HOME")
        old_path = os.environ.get("PATH")
        os.environ["XDG_STATE_HOME"] = str(state_dir)
        empty_bin = root / "empty-bin"
        empty_bin.mkdir()
        os.environ["PATH"] = str(empty_bin)
        try:
            config.backup_file(managed_path)
            backups = config.list_backups()
            assert len(backups) == 1
            backup = backups[0]
            assert backup["target"] == str(managed_path.resolve())
            managed_path.write_text("layout {\n    gaps 12\n}\n", encoding="utf-8")
            ok, _ = config.restore_backup(Path(backup["path"]))
            assert ok
            assert managed_path.read_text(encoding="utf-8") == managed_original
            assert len(config.list_backups()) == 2
            ok, _ = config.restore_backup(root / "outside.bak")
            assert not ok
            ok, _ = config.delete_backup(Path(backup["path"]))
            assert ok

            real_target = root / "real.kdl"
            real_target.write_text("old\n", encoding="utf-8")
            link_path = root / "linked.kdl"
            link_path.symlink_to(real_target)
            config.write_atomic(link_path, "new\n")
            assert link_path.is_symlink()
            assert real_target.read_text(encoding="utf-8") == "new\n"

            outputs_path.write_text(
                'output "DP-1" {\n    scale 1.0\n    focus-at-startup\n}\n', encoding="utf-8"
            )
            assert config.output_focus_flags(outputs_path) == {"DP-1": True}
            outputs_path.write_text(outputs_original, encoding="utf-8")

            from . import backend, trial

            rejected = backend.backend_trial_apply(
                config_path, managed_path, outputs_path, {"values": {"layout.gaps": 12}}
            )
            assert not rejected["ok"]
            assert "display" in rejected["message"].lower()
            rejected = backend.backend_trial_apply(
                config_path, managed_path, outputs_path, {"values": {"display.DP-1.scale": None}}
            )
            assert not rejected["ok"]

            token = trial.arm(config_path, outputs_path, seconds=2)
            outputs_path.write_text('output "DP-1" {\n    scale 2\n}\n', encoding="utf-8")
            pending = trial.pending(config_path)
            assert pending["active"] and pending["id"] == token["id"]
            assert trial.restore_now(token["id"], config_path)
            assert outputs_path.read_text(encoding="utf-8") == outputs_original
            outcome = trial.outcome(token["id"])
            assert outcome["ended"] and outcome["restored"]
            assert not trial.pending(config_path)["active"]

            token = trial.arm(config_path, outputs_path, seconds=2)
            outputs_path.write_text('output "DP-1" {\n    scale 3\n}\n', encoding="utf-8")
            assert trial.keep(token["id"], config_path) is not None
            outcome = trial.outcome(token["id"])
            assert outcome["ended"] and outcome["kept"] and not outcome["restored"]

            fake_niri = empty_bin / "niri"
            fake_niri.write_text(
                "#!/bin/sh\n"
                'if [ "$1" = "--version" ]; then echo "niri 26.04 (test)"; exit 0; fi\n'
                'if [ "$1" = "validate" ]; then exit 0; fi\n'
                'if [ "$1" = "msg" ] && [ "$2" = "--json" ]; then echo "{}"; exit 0; fi\n'
                'if [ "$1" = "msg" ] && [ "$2" = "action" ]; then exit 0; fi\n'
                "exit 1\n",
                encoding="utf-8",
            )
            fake_niri.chmod(0o755)
            config_path.write_text(
                'include "niri-settings.kdl" optional=true\n'
                "window-rule {\n    match app-id=\"firefox\"\n    opacity 0.95\n}\n"
                "spawn-at-startup \"kitty\"\n",
                encoding="utf-8",
            )
            managed_path.write_text("layout {\n    gaps 8\n}\n", encoding="utf-8")
            binds_path = config_dir / "binds.kdl"
            binds_path.write_text(
                'binds {\n    // #"Apps"\n    Mod+T { spawn "kitty"; }\n}\n', encoding="utf-8"
            )
            applied = backend.backend_apply(
                config_path,
                managed_path,
                outputs_path,
                {
                    "values": {
                        "layout.gaps": 12,
                        "raw.window-rule": "window-rule {\n    match app-id=\"kitty\"\n}",
                        "autostart": {
                            "command": ["rustdesk --tray"],
                            "shell": ["echo hi"],
                        },
                        "keybind.new": {"chord": "Mod+B", "action": 'spawn "firefox"'},
                    }
                },
            )
            assert applied["ok"], applied
            written_managed = managed_path.read_text(encoding="utf-8")
            assert "gaps 12" in written_managed
            assert 'spawn-at-startup "rustdesk" "--tray"' in written_managed
            assert 'spawn-sh-at-startup "echo hi"' in written_managed
            assert 'match app-id="kitty"' in written_managed
            assert 'Mod+B' in binds_path.read_text(encoding="utf-8")

            state = backend.backend_state(config_path, managed_path, outputs_path)
            assert state["pages"][0]["id"] == "Overview"
            assert any(page["group"] == "Session" for page in state["pages"])
            assert state["niri_version"] == "niri 26.04 (test)"
            assert state["managed_exists"] is True
            assert state["autostart"]["managed"]["command"] == ["rustdesk --tray"]
            assert state["autostart"]["managed"]["shell"] == ["echo hi"]
            assert state["autostart"]["inherited"]["command"] == ["kitty"]
            assert len(state["raw_blocks"]["window-rule"]) == 1
            assert state["raw_inherited"]["window-rule"][0]["label"].endswith('app-id="firefox"')
            rejected_auto = backend.backend_apply(
                config_path,
                managed_path,
                outputs_path,
                {"values": {"autostart": {"command": ["'"], "shell": []}}},
            )
            assert not rejected_auto["ok"]
        finally:
            if old_state is None:
                os.environ.pop("XDG_STATE_HOME", None)
            else:
                os.environ["XDG_STATE_HOME"] = old_state
            if old_path is None:
                os.environ.pop("PATH", None)
            else:
                os.environ["PATH"] = old_path


def command_available(name: str) -> bool:
    import shutil

    return shutil.which(name) is not None


def main(argv: list[str] | None = None) -> int:
    default_config, default_managed, default_outputs = config.default_paths()
    parser = argparse.ArgumentParser(prog="niri-settings", description=__doc__)
    parser.add_argument("--version", action="version", version=f"niri-settings {__version__}")
    parser.add_argument("--config", type=Path, default=default_config, help="Niri config.kdl path")
    parser.add_argument("--managed", type=Path, default=default_managed, help="Managed niri-settings.kdl path")
    parser.add_argument("--outputs", type=Path, default=default_outputs, help="Live outputs.kdl path")
    parser.add_argument("--list-settings", action="store_true", help="Print every supported Niri setting and exit")
    parser.add_argument("--json", action="store_true", help="With --list-settings, emit JSON")
    parser.add_argument("--self-test", action="store_true", help="Run built-in checks without opening the GUI")
    parser.add_argument("--backend-state", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-apply", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--backend-trial-apply", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--backend-trial-keep", type=str, help=argparse.SUPPRESS)
    parser.add_argument("--backend-trial-restore", type=str, help=argparse.SUPPRESS)
    parser.add_argument("--backend-trial-pending", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-trial-outcome", type=str, help=argparse.SUPPRESS)
    parser.add_argument("--backend-trial-watch", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--backend-backups", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-backup-restore", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--backend-backup-delete", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args(argv)

    if args.list_settings:
        list_settings(as_json=args.json)
        return 0
    if args.self_test:
        self_test()
        print("niri-settings: self-test passed")
        return 0
    if args.backend_trial_watch is not None:
        from . import trial

        return trial.watch(args.backend_trial_watch)
    if args.backend_trial_pending:
        from . import backend

        print(json.dumps(backend.backend_trial_pending(args.config)))
        return 0
    if args.backend_trial_outcome is not None:
        from . import backend

        print(json.dumps(backend.backend_trial_outcome(args.backend_trial_outcome)))
        return 0
    if args.backend_backups:
        from . import backend

        print(json.dumps(backend.backend_backups()))
        return 0
    if args.backend_backup_restore is not None:
        from . import backend

        result = backend.backend_backup_restore(args.backend_backup_restore)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_backup_delete is not None:
        from . import backend

        result = backend.backend_backup_delete(args.backend_backup_delete)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if (
        args.backend_state
        or args.backend_apply is not None
        or args.backend_trial_apply is not None
        or args.backend_trial_keep is not None
        or args.backend_trial_restore is not None
    ):
        from . import backend

        if args.backend_state:
            print(json.dumps(backend.backend_state(args.config, args.managed, args.outputs)))
            return 0
        if args.backend_trial_keep is not None:
            result = backend.backend_trial_keep(args.config, args.backend_trial_keep)
        elif args.backend_trial_restore is not None:
            result = backend.backend_trial_restore(args.config, args.backend_trial_restore)
        else:
            request_path = args.backend_trial_apply if args.backend_trial_apply is not None else args.backend_apply
            try:
                payload = json.loads(request_path.read_text(encoding="utf-8"))
                if args.backend_trial_apply is not None:
                    result = backend.backend_trial_apply(args.config, args.managed, args.outputs, payload)
                else:
                    result = backend.backend_apply(args.config, args.managed, args.outputs, payload)
            except Exception as error:  # noqa: BLE001
                result = {"ok": False, "message": str(error)}
        print(json.dumps(result))
        return 0 if result.get("ok") else 1

    from .app import run_gui

    return run_gui(args.config, args.managed, args.outputs)


if __name__ == "__main__":
    raise SystemExit(main())
