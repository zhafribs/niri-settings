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
        "animations.window-open": "spring damping-ratio=1.0 stiffness=500 epsilon=0.0001",
        "animations.workspace-switch": 'duration-ms 250; curve "cubic-bezier" 0.05 0.7 0.1 1',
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
    assert "spring damping-ratio=" in roundtrip["animations.window-open"]
    assert "stiffness=500" in roundtrip["animations.window-open"]
    assert 'curve "cubic-bezier" 0.05 0.7 0.1 1' in roundtrip["animations.workspace-switch"]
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

            outputs_path.write_text(
                'output "DP-1" {\n'
                '    mode "1920x1080@60.000"\n'
                "    variable-refresh-rate on-demand=true\n"
                '    backdrop-color "#001122"\n'
                "    hot-corners {\n"
                "        top-left\n"
                "        bottom-right\n"
                "    }\n"
                "    layout {\n"
                '        background-color "#003366"\n'
                "    }\n"
                "}\n",
                encoding="utf-8",
            )
            saved_output = config.output_config(outputs_path)["DP-1"]
            assert saved_output["vrr"] == "on-demand"
            assert saved_output["backdrop_color"] == "#001122"
            assert saved_output["background_color"] == "#003366"
            assert saved_output["hot_corners"] == "top-left, bottom-right"
            ok, error = config.apply_outputs(
                outputs_path,
                [
                    {
                        "name": "DP-1",
                        "enabled": True,
                        "mode": "1920x1080@60.000",
                        "scale": 1.0,
                        "transform": "normal",
                        "x": 0,
                        "y": 0,
                        "focus_at_startup": False,
                        "vrr": "on",
                        "backdrop_color": "#001122",
                        "background_color": "#003366",
                        "hot_corners": "all",
                    }
                ],
                reload_niri=False,
            )
            assert ok, error
            output_text = outputs_path.read_text(encoding="utf-8")
            assert "variable-refresh-rate" in output_text
            assert 'backdrop-color "#001122"' in output_text
            assert 'background-color "#003366"' in output_text
            assert "top-left" in output_text and "bottom-right" in output_text

            fake_niri.write_text(
                "#!/bin/sh\n"
                'if [ "$1" = "--version" ]; then echo "niri 26.04 (test)"; exit 0; fi\n'
                'if [ "$1" = "validate" ]; then exit 0; fi\n'
                'if [ "$1" = "msg" ] && [ "$2" = "--json" ] && [ "$3" = "outputs" ]; then\n'
                "  echo '{\"DP-1\":{\"make\":\"Test\",\"model\":\"Panel\",\"serial\":\"ABC\",\"current_mode\":0,"
                "\"modes\":[{\"width\":1920,\"height\":1080,\"refresh_rate\":60000}],"
                "\"logical\":{\"x\":0,\"y\":0,\"scale\":1.0,\"transform\":\"Normal\"}}}'\n"
                "  exit 0\n"
                "fi\n"
                'if [ "$1" = "msg" ] && [ "$2" = "action" ]; then exit 0; fi\n'
                "exit 1\n",
                encoding="utf-8",
            )
            fake_niri.chmod(0o755)
            from . import profiles

            saved_profile = profiles.save_profile(config_path, outputs_path, "Desk")
            assert saved_profile["ok"], saved_profile
            listed_profiles = profiles.list_profiles(config_path, outputs_path)
            assert len(listed_profiles) == 1
            assert listed_profiles[0]["name"] == "Desk"
            assert listed_profiles[0]["matches"] is True
            applied_profile = profiles.apply_profile(config_path, managed_path, outputs_path, "Desk")
            assert applied_profile["ok"], applied_profile
            assert "variable-refresh-rate" in outputs_path.read_text(encoding="utf-8")
            assert profiles.delete_profile("Desk")["ok"]
            assert profiles.list_profiles(config_path, outputs_path) == []

            binds_path.write_text(
                'binds {\n'
                '    Mod+A { spawn "kitty"; }\n'
                '    Mod+A { spawn "missing-program-xyz"; }\n'
                "}\n",
                encoding="utf-8",
            )
            checked = backend.backend_check(config_path, managed_path, outputs_path)
            titles = " | ".join(item["title"] for item in checked["items"])
            assert "Duplicate keybind chord: Mod+A" in titles, titles
            assert "Program not found: missing-program-xyz" in titles, titles

            binds_path.write_text(
                'binds {\n    Mod+T { spawn "kitty"; }\n}\n', encoding="utf-8"
            )
            ok, error = config.save_config_file(
                config_path, managed_path, outputs_path, binds_path, binds_path.read_text(encoding="utf-8")
            )
            assert ok, error
            props_result = backend.backend_apply(
                config_path,
                managed_path,
                outputs_path,
                {
                    "values": {
                        "keybind.0": {
                            "chord": "Mod+T",
                            "action": 'spawn "kitty"',
                            "props": {
                                "hotkey-overlay-title": "Terminal",
                                "repeat": False,
                                "cooldown-ms": 150,
                            },
                        }
                    }
                },
            )
            assert props_result["ok"], props_result
            bind_text = binds_path.read_text(encoding="utf-8")
            assert "cooldown-ms=150" in bind_text and "repeat=false" in bind_text
            assert 'hotkey-overlay-title="Terminal"' in bind_text
            props_state = backend.backend_state(config_path, managed_path, outputs_path)
            keybind_option = next(option for option in props_state["options"] if option.get("form") == "keybind")
            assert keybind_option["props"]["cooldown-ms"] == 150
            binds_backup = next(
                item for item in config.list_backups() if item["target"] == str(binds_path.resolve())
            )
            diff_result = backend.backend_backup_diff(Path(binds_backup["path"]))
            assert diff_result["ok"] and diff_result["diff"]

            from . import transfer

            bundle_path = root / "bundle.json"
            exported = transfer.export_bundle(config_path, managed_path, outputs_path, str(bundle_path))
            assert exported["ok"], exported
            backend.backend_apply(
                config_path, managed_path, outputs_path, {"values": {"layout.gaps": 42}}
            )
            assert "gaps 42" in managed_path.read_text(encoding="utf-8")
            preview = transfer.preview_import(
                config_path, managed_path, outputs_path, str(bundle_path)
            )
            assert preview["ok"] and any(item["changed"] for item in preview["items"])
            imported = transfer.apply_import(
                config_path, managed_path, outputs_path, str(bundle_path)
            )
            assert imported["ok"], imported
            assert "gaps 42" not in managed_path.read_text(encoding="utf-8")

            fresh_managed = root / "fresh-managed.kdl"
            assert backend.should_show_welcome(fresh_managed, [])
            assert backend.backend_dismiss_welcome()["ok"]
            assert not backend.should_show_welcome(fresh_managed, [])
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
    parser.add_argument("--json", action="store_true", help="With --list-settings or --check, emit JSON")
    parser.add_argument("--self-test", action="store_true", help="Run built-in checks without opening the GUI")
    parser.add_argument("--check", action="store_true", help="Check the Niri config, includes, keybinds and programs")
    parser.add_argument("--backend-state", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-check", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-list", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-save", type=str, metavar="NAME", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-auto", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-apply", type=str, metavar="NAME", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-delete", type=str, metavar="NAME", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-watch", action="store_true", help=argparse.SUPPRESS)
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
    parser.add_argument("--backend-backup-diff", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--backend-file-save", type=Path, help=argparse.SUPPRESS)
    parser.add_argument("--backend-welcome-dismiss", action="store_true", help=argparse.SUPPRESS)
    parser.add_argument("--backend-export", type=str, metavar="PATH", help=argparse.SUPPRESS)
    parser.add_argument("--backend-import-preview", type=str, metavar="PATH", help=argparse.SUPPRESS)
    parser.add_argument("--backend-import-apply", type=str, metavar="PATH", help=argparse.SUPPRESS)
    parser.add_argument("--backend-profile-watch-persistent", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args(argv)

    if args.list_settings:
        list_settings(as_json=args.json)
        return 0
    if args.self_test:
        self_test()
        print("niri-settings: self-test passed")
        return 0
    if args.check:
        from . import backend

        result = backend.backend_check(args.config, args.managed, args.outputs)
        if args.json:
            print(json.dumps(result, indent=2))
        elif not result["items"]:
            print("Everything looks good.")
        else:
            for item in result["items"]:
                marker = "ERROR" if item["severity"] == "error" else "WARN"
                print(f"{marker}: {item['title']}")
                if item.get("detail"):
                    print(f"  {item['detail']}")
                if item.get("fix"):
                    print(f"  Fix: {item['fix']}")
            print(f"\n{result['errors']} error(s), {result['warnings']} warning(s).")
        return 1 if result.get("errors", 0) else 0
    if args.backend_check:
        from . import backend

        print(json.dumps(backend.backend_check(args.config, args.managed, args.outputs)))
        return 0
    if args.backend_profile_list:
        from . import profiles

        print(json.dumps(profiles.list_profiles(args.config, args.outputs)))
        return 0
    if args.backend_profile_save is not None:
        from . import profiles

        result = profiles.save_profile(
            args.config, args.outputs, args.backend_profile_save, auto=args.backend_profile_auto
        )
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_profile_apply is not None:
        from . import profiles

        result = profiles.apply_profile(
            args.config, args.managed, args.outputs, args.backend_profile_apply
        )
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_profile_delete is not None:
        from . import profiles

        result = profiles.delete_profile(args.backend_profile_delete)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_profile_watch:
        from . import profiles

        return profiles.watch(args.config, args.managed, args.outputs)
    if args.backend_profile_watch_persistent:
        from . import profiles

        return profiles.watch(args.config, args.managed, args.outputs, persistent=True)
    if args.backend_backup_diff is not None:
        from . import backend

        result = backend.backend_backup_diff(args.backend_backup_diff)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_file_save is not None:
        from . import backend

        try:
            payload = json.loads(args.backend_file_save.read_text(encoding="utf-8"))
            result = backend.backend_save_file(
                args.config,
                args.managed,
                args.outputs,
                Path(str(payload.get("path", ""))),
                str(payload.get("content", "")),
            )
        except Exception as error:  # noqa: BLE001
            result = {"ok": False, "message": str(error)}
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_welcome_dismiss:
        from . import backend

        result = backend.backend_dismiss_welcome()
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_export is not None:
        from . import transfer

        result = transfer.export_bundle(args.config, args.managed, args.outputs, args.backend_export)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_import_preview is not None:
        from . import transfer

        result = transfer.preview_import(args.config, args.managed, args.outputs, args.backend_import_preview)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
    if args.backend_import_apply is not None:
        from . import transfer

        result = transfer.apply_import(args.config, args.managed, args.outputs, args.backend_import_apply)
        print(json.dumps(result))
        return 0 if result.get("ok") else 1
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
