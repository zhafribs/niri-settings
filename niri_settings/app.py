"""GTK4 front-end for Niri Settings."""
from __future__ import annotations

import copy
import sys
from pathlib import Path
from typing import Any, Callable

import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Gdk", "4.0")

from gi.repository import Gdk, Gio, GLib, Gtk, Pango  # noqa: E402

from . import config  # noqa: E402
from .schema import SETTINGS, Setting  # noqa: E402

APP_ID = "dev.noctalia.NiriSettings"

PAGE_ORDER = ["General", "Input", "Layout", "Gestures", "Animations", "System"]
PAGE_ICONS = {
    "General": "preferences-system-symbolic",
    "Input": "input-keyboard-symbolic",
    "Layout": "view-grid-symbolic",
    "Gestures": "input-touchpad-symbolic",
    "Animations": "media-playback-start-symbolic",
    "System": "applications-system-symbolic",
    "Displays": "video-display-symbolic",
    "Autostart": "application-x-executable-symbolic",
    "KDL": "text-x-generic-symbolic",
}

CSS = """
.settings-row { padding: 9px 12px; }
.settings-control { min-width: 210px; }
.sidebar { background-color: rgba(128, 128, 128, 0.08); }
.section-title { font-weight: 600; font-size: 1.05em; }
.page-title { font-weight: 700; font-size: 1.45em; }
.description { font-size: 0.9em; opacity: 0.68; }
.status { padding: 8px 16px; border-top: 1px solid rgba(128, 128, 128, 0.25); }
.error { color: #ff6b6b; }
.mono { font-family: monospace; }
"""

RAW_FIELDS = [
    ("window-rule", "Window rules", "window-rule {\n    match app-id=\"firefox$\"\n    open-floating true\n}"),
    ("layer-rule", "Layer rules", "layer-rule {\n    match namespace=\"^noctalia-bar\"\n    opacity 0.9\n}"),
    ("workspace", "Named workspaces", "workspace \"discord\" {\n    open-on-output \"HDMI-A-1\"\n}"),
    (
        "binds-body",
        "Managed keybinds (inside binds { ... })",
        'Mod+Shift+Z { spawn "niri-settings"; }',
    ),
    (
        "spawn-at-startup",
        "Extra startup commands",
        'spawn-at-startup "noctalia"',
    ),
    (
        "spawn-sh-at-startup",
        "Extra shell commands at startup",
        'spawn-sh-at-startup "sleep 2 && notion-calendar"',
    ),
]


def formatted_entry_value(setting: Setting, value: Any) -> str:
    if value is None:
        return ""
    if isinstance(value, dict):
        return "; ".join(f"{key}={val}" for key, val in value.items())
    if isinstance(value, list):
        if setting.kind == "float_list":
            return " ".join(str(item) for item in value)
        return ", ".join(str(item) for item in value)
    return str(value)


def parse_entry_value(setting: Setting, text: str) -> Any:
    kind = setting.kind
    stripped = text.strip()
    if kind in ("optional_string", "optional_color"):
        return stripped or None
    if kind == "optional_int":
        if not stripped:
            return None
        try:
            return int(stripped)
        except ValueError:
            return None
    if kind == "optional_float":
        if not stripped:
            return None
        try:
            return float(stripped)
        except ValueError:
            return None
    if kind == "float_list":
        result = []
        for token in stripped.replace(",", " ").split():
            try:
                result.append(float(token))
            except ValueError:
                pass
        return result
    if kind in ("string_list", "preset_list"):
        return [item.strip() for item in stripped.split(",") if item.strip()]
    if kind == "map":
        result: dict[str, str] = {}
        for pair in stripped.split(";"):
            if "=" in pair:
                key, value = pair.split("=", 1)
                if key.strip():
                    result[key.strip()] = value.strip()
        return result
    if kind == "screenshot":
        return None if stripped == "" else stripped
    return text


class MainWindow(Gtk.ApplicationWindow):
    def __init__(self, application: Gtk.Application, config_path: Path, managed_path: Path, outputs_path: Path):
        super().__init__(application=application, title="Niri Settings")
        self.set_default_size(1180, 780)
        self.set_size_request(860, 540)

        self.config_path = config_path
        self.managed_path = managed_path
        self.outputs_path = outputs_path
        self.state = config.ConfigState(config_path, managed_path, outputs_path)
        self.pending: dict[str, Any] = {}
        self.raw_texts: dict[str, str] = {}
        self.outputs: list[dict[str, Any]] = []
        self.outputs_dirty = False
        self._building = False

        self._install_css()
        self._build_chrome()
        self.reload()

    def _install_css(self) -> None:
        provider = Gtk.CssProvider()
        provider.load_from_data(CSS.encode("utf-8"), -1)
        display = Gdk.Display.get_default()
        if display is not None:
            Gtk.StyleContext.add_provider_for_display(
                display, provider, Gtk.STYLE_PROVIDER_PRIORITY_APPLICATION
            )

    def _build_chrome(self) -> None:
        header = Gtk.HeaderBar()
        header.set_title_widget(Gtk.Label(label="Niri Settings"))
        self.status_label = Gtk.Label(label="")
        self.status_label.set_hexpand(True)
        self.status_label.set_xalign(0.0)
        self.status_label.set_wrap(True)
        self.status_label.add_css_class("status")

        reload_button = Gtk.Button.new_from_icon_name("view-refresh-symbolic")
        reload_button.set_tooltip_text("Reload configuration")
        reload_button.connect("clicked", lambda *_: self.reload())
        header.pack_start(reload_button)

        self.apply_button = Gtk.Button(label="Apply")
        self.apply_button.add_css_class("suggested-action")
        self.apply_button.connect("clicked", lambda *_: self.apply_all())
        header.pack_end(self.apply_button)

        self.set_titlebar(header)

        root = Gtk.Box(orientation=Gtk.Orientation.VERTICAL)
        self.set_child(root)

        body = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL)
        body.set_vexpand(True)
        root.append(body)

        self.sidebar = Gtk.ListBox()
        self.sidebar.add_css_class("sidebar")
        self.sidebar.set_selection_mode(Gtk.SelectionMode.SINGLE)
        self.sidebar.set_size_request(225, -1)
        self.sidebar.connect("row-activated", self._on_sidebar_row)
        sidebar_scroll = Gtk.ScrolledWindow()
        sidebar_scroll.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        sidebar_scroll.set_child(self.sidebar)
        body.append(sidebar_scroll)

        body.append(Gtk.Separator(orientation=Gtk.Orientation.VERTICAL))

        self.stack = Gtk.Stack()
        self.stack.set_hexpand(True)
        self.stack.set_vexpand(True)
        body.append(self.stack)

        root.append(self.status_label)

    def _on_sidebar_row(self, _listbox: Gtk.ListBox, row: Gtk.ListBoxRow) -> None:
        page_id = getattr(row, "page_id", None)
        if page_id:
            self.stack.set_visible_child_name(page_id)

    def _all_page_ids(self) -> list[str]:
        return PAGE_ORDER + ["Displays", "Autostart", "KDL"]

    def _rebuild_sidebar(self) -> None:
        while (child := self.sidebar.get_first_child()) is not None:
            self.sidebar.remove(child)
        pages = self._all_page_ids()
        current = self.stack.get_visible_child_name() if self.stack.get_child_by_name("General") else "General"
        selected_row = None
        for page_id in pages:
            row = Gtk.ListBoxRow()
            row.page_id = page_id
            box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=10)
            box.set_margin_top(6)
            box.set_margin_bottom(6)
            box.set_margin_start(12)
            box.set_margin_end(10)
            icon = Gtk.Image.new_from_icon_name(PAGE_ICONS.get(page_id, "preferences-system-symbolic"))
            box.append(icon)
            label = Gtk.Label(label=page_id)
            label.set_xalign(0.0)
            box.append(label)
            row.set_child(box)
            self.sidebar.append(row)
            if page_id == current:
                selected_row = row
        if selected_row is not None:
            self.sidebar.select_row(selected_row)
        elif pages:
            self.sidebar.select_row(self.sidebar.get_row_at_index(0))

    def reload(self) -> None:
        self.pending.clear()
        self.raw_texts.clear()
        self.outputs_dirty = False
        self.state.load()
        self._rebuild_pages()
        self._rebuild_sidebar()
        if self.state.warning:
            self.set_status(self.state.warning, error=True)
        else:
            self.set_status(
                f"Loaded {self.config_path} · managed overrides: {len(self.state.managed)}",
                error=False,
            )

    def set_status(self, text: str, error: bool = False) -> None:
        self.status_label.set_text(text)
        self.status_label.remove_css_class("error")
        if error:
            self.status_label.add_css_class("error")

    def _rebuild_pages(self) -> None:
        current = self.stack.get_visible_child_name()
        for page_id in self._all_page_ids():
            old = self.stack.get_child_by_name(page_id)
            if old is not None:
                self.stack.remove(old)
        for page_id in PAGE_ORDER:
            self.stack.add_named(self._build_schema_page(page_id), page_id)
        self.stack.add_named(self._build_displays_page(), "Displays")
        self.stack.add_named(self._build_autostart_page(), "Autostart")
        self.stack.add_named(self._build_kdl_page(), "KDL")
        if current and self.stack.get_child_by_name(current) is not None:
            self.stack.set_visible_child_name(current)

    def _value_for_ui(self, setting: Setting) -> Any:
        if setting.key in self.pending:
            value = self.pending[setting.key]
            if value is config.DELETE:
                return setting.default
            return value
        return self.state.effective.get(setting.key, setting.default)

    def _is_managed(self, setting: Setting) -> bool:
        return setting.key in self.state.managed or setting.key in self.pending

    def _stage(self, key: str, value: Any) -> None:
        if self._building:
            return
        self.pending[key] = value
        self.set_status("Changes staged — press Apply to validate and save.", error=False)

    def _stage_delete(self, setting: Setting) -> None:
        self.pending[setting.key] = config.DELETE
        self._rebuild_pages()
        self.stack.set_visible_child_name(setting.page)
        self.set_status(f"Reset of {setting.label} staged — press Apply.", error=False)

    def _build_schema_page(self, page_id: str) -> Gtk.Widget:
        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        outer.set_margin_top(22)
        outer.set_margin_bottom(24)
        outer.set_margin_start(26)
        outer.set_margin_end(26)

        title = Gtk.Label(label=page_id)
        title.set_xalign(0.0)
        title.add_css_class("page-title")
        outer.append(title)

        sections: list[str] = []
        for setting in SETTINGS:
            if setting.page == page_id and setting.section not in sections:
                sections.append(setting.section)

        self._building = True
        try:
            for section in sections:
                expander = Gtk.Expander()
                expander.set_expanded(True)
                section_label = Gtk.Label(label=section)
                section_label.set_xalign(0.0)
                section_label.add_css_class("section-title")
                expander.set_label_widget(section_label)

                listbox = Gtk.ListBox()
                listbox.set_selection_mode(Gtk.SelectionMode.NONE)
                for setting in SETTINGS:
                    if setting.page != page_id or setting.section != section:
                        continue
                    listbox.append(self._build_setting_row(setting))
                expander.set_child(listbox)
                outer.append(expander)
        finally:
            self._building = False

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_vexpand(True)
        scrolled.set_hexpand(True)
        scrolled.set_child(outer)
        return scrolled

    def _build_setting_row(self, setting: Setting) -> Gtk.ListBoxRow:
        row = Gtk.ListBoxRow()
        row.set_activatable(False)
        row.set_selectable(False)
        row.add_css_class("settings-row")

        box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
        box.set_margin_top(9)
        box.set_margin_bottom(9)
        box.set_margin_start(12)
        box.set_margin_end(12)
        row.set_child(box)

        labels = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=3)
        labels.set_hexpand(True)
        title = Gtk.Label(label=setting.label)
        title.set_xalign(0.0)
        labels.append(title)
        description = setting.description or setting.key
        if setting.kind == "percent" and setting.form == "optional_property":
            description = f"{description} · leave empty to disable"
        desc = Gtk.Label(label=description)
        desc.set_xalign(0.0)
        desc.set_wrap(True)
        desc.add_css_class("description")
        labels.append(desc)
        box.append(labels)

        controls = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=8)
        controls.set_valign(Gtk.Align.CENTER)
        control = self._make_control(setting, self._value_for_ui(setting))
        control.add_css_class("settings-control")
        controls.append(control)
        if self._is_managed(setting):
            reset = Gtk.Button(label="Reset")
            reset.set_tooltip_text("Remove this override from niri-settings.kdl")
            reset.connect("clicked", lambda *_: self._stage_delete(setting))
            controls.append(reset)
        box.append(controls)
        return row

    def _make_control(self, setting: Setting, value: Any) -> Gtk.Widget:
        kind = setting.kind
        if kind == "bool":
            switch = Gtk.Switch()
            switch.set_active(bool(value))
            switch.set_halign(Gtk.Align.END)
            switch.connect("notify::active", lambda widget, _pspec: self._stage(setting.key, widget.get_active()))
            return switch
        if kind in ("enum", "optional_enum"):
            choices = list(setting.choices)
            if kind == "optional_enum":
                choices = ["(default)"] + choices
            dropdown = Gtk.DropDown.new_from_strings(choices)
            current = str(value or "")
            selected = 0
            if kind == "optional_enum":
                if current in setting.choices:
                    selected = setting.choices.index(current) + 1
            elif current in setting.choices:
                selected = setting.choices.index(current)
            dropdown.set_selected(selected)
            dropdown.set_hexpand(True)

            def on_selected(widget: Gtk.DropDown, _pspec: Any) -> None:
                idx = widget.get_selected()
                if idx == Gtk.INVALID_LIST_POSITION:
                    return
                if kind == "optional_enum":
                    self._stage(setting.key, "" if idx == 0 else setting.choices[idx - 1])
                else:
                    self._stage(setting.key, setting.choices[idx])

            dropdown.connect("notify::selected", on_selected)
            return dropdown
        if kind == "int" or kind == "float":
            lower = setting.min if setting.min is not None else (0 if kind == "int" else -100000.0)
            upper = setting.max if setting.max is not None else 65535
            digits = 0 if kind == "int" else 3
            step = 1 if kind == "int" else 0.1
            if setting.key.endswith("proportions") or setting.key.endswith("proportion") or setting.key.endswith("max-scale"):
                step = 0.05
                upper = setting.max if setting.max is not None else 1.0
            adjustment = Gtk.Adjustment(value=float(value if value is not None else lower), lower=float(lower), upper=float(upper), step_increment=float(step), page_increment=float(step) * 10, page_size=0)
            spin = Gtk.SpinButton.new(adjustment, 0.0, digits)
            spin.set_numeric(True)
            spin.set_width_chars(9)
            spin.set_hexpand(True)

            def on_value(widget: Gtk.SpinButton) -> None:
                if kind == "int":
                    self._stage(setting.key, int(round(widget.get_value())))
                else:
                    self._stage(setting.key, float(widget.get_value()))

            spin.connect("value-changed", on_value)
            return spin
        if kind == "repeated_child":
            entry = Gtk.Entry()
            entry.set_hexpand(True)
            entry.set_text(formatted_entry_value(setting, value))
            entry.set_placeholder_text(setting.placeholder or "comma separated")
            entry.connect("changed", lambda widget: self._stage(setting.key, parse_entry_value(setting, widget.get_text())))
            return entry
        entry = Gtk.Entry()
        entry.set_hexpand(True)
        entry.set_text(formatted_entry_value(setting, value))
        entry.set_placeholder_text(setting.placeholder)
        if kind in ("gradient", "kdl_children", "preset_list", "preset"):
            entry.add_css_class("mono")
        entry.connect("changed", lambda widget: self._stage(setting.key, parse_entry_value(setting, widget.get_text())))
        return entry

    def _build_autostart_page(self) -> Gtk.Widget:
        # Autostart commands are stored in managed raw nodes. Show inherited
        # entries read-only for reference and let the user edit managed extras.
        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        outer.set_margin_top(22)
        outer.set_margin_bottom(24)
        outer.set_margin_start(26)
        outer.set_margin_end(26)
        title = Gtk.Label(label="Autostart")
        title.set_xalign(0.0)
        title.add_css_class("page-title")
        outer.append(title)
        note = Gtk.Label(
            label="Managed extras are saved as spawn-at-startup / spawn-sh-at-startup lines. Inherited Niri autostart entries stay untouched."
        )
        note.set_xalign(0.0)
        note.set_wrap(True)
        note.add_css_class("description")
        outer.append(note)
        self._building = True
        try:
            for key, label, placeholder in [
                ("spawn-at-startup", "Spaceship commands (spawn-at-startup)", 'spawn-at-startup "noctalia"'),
                ("spawn-sh-at-startup", "Shell commands (spawn-sh-at-startup)", 'spawn-sh-at-startup "sh -c ..."'),
            ]:
                outer.append(self._build_raw_text_field(key, label, placeholder, 120))
        finally:
            self._building = False
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_vexpand(True)
        scrolled.set_child(outer)
        return scrolled

    def _build_kdl_page(self) -> Gtk.Widget:
        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        outer.set_margin_top(22)
        outer.set_margin_bottom(24)
        outer.set_margin_start(26)
        outer.set_margin_end(26)
        title = Gtk.Label(label="Rules & KDL")
        title.set_xalign(0.0)
        title.add_css_class("page-title")
        outer.append(title)
        note = Gtk.Label(
            label="Niri list-style settings (window rules, layer rules, workspaces, keybinds and autostart) are managed as KDL blocks here and validated with niri validate before saving."
        )
        note.set_xalign(0.0)
        note.set_wrap(True)
        note.add_css_class("description")
        outer.append(note)
        self._building = True
        try:
            for key, label, placeholder in RAW_FIELDS:
                if key in ("spawn-at-startup", "spawn-sh-at-startup"):
                    continue
                outer.append(self._build_raw_text_field(key, label, placeholder, 140))
        finally:
            self._building = False
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_vexpand(True)
        scrolled.set_child(outer)
        return scrolled

    def _build_raw_text_field(self, key: str, label: str, placeholder: str, height: int) -> Gtk.Widget:
        box = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6)
        title = Gtk.Label(label=label)
        title.set_xalign(0.0)
        title.add_css_class("section-title")
        box.append(title)
        text_view = Gtk.TextView()
        text_view.set_wrap_mode(Gtk.WrapMode.WORD_CHAR)
        text_view.set_monospace(True)
        text_view.set_top_margin(8)
        text_view.set_bottom_margin(8)
        text_view.set_left_margin(8)
        text_view.set_right_margin(8)
        buffer = text_view.get_buffer()
        initial = self.raw_texts.get(key, self.state.raw_managed.get(key, ""))
        buffer.set_text(initial)
        buffer.connect("changed", self._on_raw_changed, key, placeholder)
        scrolled = Gtk.ScrolledWindow()
        scrolled.set_policy(Gtk.PolicyType.AUTOMATIC, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_min_content_height(height)
        scrolled.set_child(text_view)
        box.append(scrolled)
        self.raw_texts[key] = initial
        return box

    def _on_raw_changed(self, buffer: Gtk.TextBuffer, key: str, _placeholder: str) -> None:
        if self._building:
            return
        start, end = buffer.get_bounds()
        self.raw_texts[key] = buffer.get_text(start, end, True)

    def _build_displays_page(self) -> Gtk.Widget:
        self.outputs = config.query_outputs()
        self.outputs_dirty = False
        outer = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=14)
        outer.set_margin_top(22)
        outer.set_margin_bottom(24)
        outer.set_margin_start(26)
        outer.set_margin_end(26)
        title = Gtk.Label(label="Displays")
        title.set_xalign(0.0)
        title.add_css_class("page-title")
        outer.append(title)
        note = Gtk.Label(
            label=(
                f"Saved to {self.outputs_path}. Displays are read from `niri msg --json outputs`; "
                "enable/disable, mode, scale, transform, position and focus-at-startup are persisted there."
            )
        )
        note.set_xalign(0.0)
        note.set_wrap(True)
        note.add_css_class("description")
        outer.append(note)

        if not self.outputs:
            empty = Gtk.Label(label="Niri is not running or reported no outputs.")
            empty.set_xalign(0.0)
            outer.append(empty)
        else:
            self._building = True
            try:
                for index, output in enumerate(self.outputs):
                    outer.append(self._build_output_card(index, output))
            finally:
                self._building = False

        scrolled = Gtk.ScrolledWindow()
        scrolled.set_policy(Gtk.PolicyType.NEVER, Gtk.PolicyType.AUTOMATIC)
        scrolled.set_vexpand(True)
        scrolled.set_child(outer)
        return scrolled

    def _build_output_card(self, index: int, output: dict[str, Any]) -> Gtk.Widget:
        expander = Gtk.Expander()
        expander.set_expanded(True)
        label = Gtk.Label(label=output.get("description") or output["name"])
        label.set_xalign(0.0)
        label.add_css_class("section-title")
        expander.set_label_widget(label)
        listbox = Gtk.ListBox()
        listbox.set_selection_mode(Gtk.SelectionMode.NONE)

        def row(title_text: str, control: Gtk.Widget) -> None:
            list_row = Gtk.ListBoxRow()
            list_row.set_activatable(False)
            list_row.set_selectable(False)
            list_row.add_css_class("settings-row")
            box = Gtk.Box(orientation=Gtk.Orientation.HORIZONTAL, spacing=16)
            box.set_margin_top(9)
            box.set_margin_bottom(9)
            box.set_margin_start(12)
            box.set_margin_end(12)
            title = Gtk.Label(label=title_text)
            title.set_xalign(0.0)
            title.set_hexpand(True)
            box.append(title)
            control.set_valign(Gtk.Align.CENTER)
            control.add_css_class("settings-control")
            box.append(control)
            list_row.set_child(box)
            listbox.append(list_row)

        enabled = Gtk.Switch()
        enabled.set_active(bool(output.get("enabled", True)))
        enabled.set_halign(Gtk.Align.END)
        enabled.connect("notify::active", lambda widget, _p: self._update_output(index, "enabled", widget.get_active()))
        row("Enabled", enabled)

        modes = output.get("modes") or []
        mode_labels: list[str] = []
        mode_values: list[str] = []
        for mode in modes:
            if not isinstance(mode, dict):
                continue
            width = int(mode.get("width", 0))
            height = int(mode.get("height", 0))
            refresh = float(mode.get("refresh_rate", 0)) / 1000.0
            value = f"{width}x{height}@{refresh:.3f}"
            mode_values.append(value)
            suffix = " (preferred)" if mode.get("is_preferred") else ""
            mode_labels.append(f"{width}×{height} @ {refresh:.3f} Hz{suffix}")
        if output.get("mode") and output["mode"] not in mode_values:
            mode_values.insert(0, output["mode"])
            mode_labels.insert(0, output["mode"])
        mode_dropdown = Gtk.DropDown.new_from_strings(mode_labels or ["(auto)"])
        if output.get("mode") in mode_values:
            mode_dropdown.set_selected(mode_values.index(output["mode"]))
        mode_dropdown.set_hexpand(True)

        def on_mode(widget: Gtk.DropDown, _p: Any) -> None:
            idx = widget.get_selected()
            if idx != Gtk.INVALID_LIST_POSITION and idx < len(mode_values):
                self._update_output(index, "mode", mode_values[idx])

        mode_dropdown.connect("notify::selected", on_mode)
        row("Mode / refresh rate", mode_dropdown)

        scale_adjustment = Gtk.Adjustment(value=float(output.get("scale", 1.0)), lower=0.25, upper=10.0, step_increment=0.05, page_increment=0.5, page_size=0)
        scale = Gtk.SpinButton.new(scale_adjustment, 0.0, 3)
        scale.set_numeric(True)
        scale.connect("value-changed", lambda widget: self._update_output(index, "scale", float(widget.get_value())))
        row("Scale", scale)

        transforms = ["normal", "90", "180", "270", "flipped", "flipped-90", "flipped-180", "flipped-270"]
        current_transform = config.transform_to_kdl(str(output.get("transform", "normal")))
        transform_dropdown = Gtk.DropDown.new_from_strings(transforms)
        if current_transform in transforms:
            transform_dropdown.set_selected(transforms.index(current_transform))
        transform_dropdown.connect(
            "notify::selected",
            lambda widget, _p: self._update_output(index, "transform", transforms[widget.get_selected()]),
        )
        row("Transform", transform_dropdown)

        x_adjustment = Gtk.Adjustment(value=float(output.get("x", 0)), lower=-100000, upper=100000, step_increment=10, page_increment=100, page_size=0)
        x_spin = Gtk.SpinButton.new(x_adjustment, 0.0, 0)
        x_spin.set_numeric(True)
        x_spin.connect("value-changed", lambda widget: self._update_output(index, "x", int(round(widget.get_value()))))
        row("Position X", x_spin)

        y_adjustment = Gtk.Adjustment(value=float(output.get("y", 0)), lower=-100000, upper=100000, step_increment=10, page_increment=100, page_size=0)
        y_spin = Gtk.SpinButton.new(y_adjustment, 0.0, 0)
        y_spin.set_numeric(True)
        y_spin.connect("value-changed", lambda widget: self._update_output(index, "y", int(round(widget.get_value()))))
        row("Position Y", y_spin)

        focus = Gtk.Switch()
        focus.set_active(bool(output.get("focus_at_startup", False)))
        focus.set_halign(Gtk.Align.END)
        focus.connect("notify::active", lambda widget, _p: self._update_output(index, "focus_at_startup", widget.get_active()))
        row("Focus at startup", focus)

        expander.set_child(listbox)
        return expander

    def _update_output(self, index: int, key: str, value: Any) -> None:
        if self._building or index >= len(self.outputs):
            return
        self.outputs[index][key] = value
        self.outputs_dirty = True
        self.set_status("Display changes staged — press Apply to save and reload.", error=False)

    def apply_all(self) -> None:
        merged = copy.deepcopy(self.state.managed)
        for key, value in self.pending.items():
            if value is config.DELETE:
                merged.pop(key, None)
            else:
                merged[key] = value

        raw_sections = {key: self.raw_texts.get(key, self.state.raw_managed.get(key, "")) for key in self.state.raw_managed}

        content = config.build_managed_text(merged, raw_sections)
        ok, error = config.validate_kdl(self.managed_path, content)
        if not ok:
            self.set_status("Niri rejected the settings:\n" + error, error=True)
            return

        outputs_content = None
        if self.outputs_dirty and self.outputs:
            # Build candidate outputs using the same helper as apply_outputs.
            candidate = []
            for output in self.outputs:
                candidate.append(dict(output))
            outputs_content = self._outputs_text(candidate)
            ok, error = config.validate_kdl(self.outputs_path, outputs_content)
            if not ok:
                self.set_status("Niri rejected the output configuration:\n" + error, error=True)
                return

        config.backup_file(self.managed_path)
        config.write_atomic(self.managed_path, content)
        message = "Saved niri-settings.kdl."
        if outputs_content is not None:
            config.backup_file(self.outputs_path)
            config.write_atomic(self.outputs_path, outputs_content)
            message += " Saved outputs.kdl."
        self.pending.clear()
        self.outputs_dirty = False
        reload_result = config.run_command(["niri", "msg", "action", "load-config-file"])
        if reload_result.returncode != 0:
            detail = (reload_result.stderr or reload_result.stdout).strip() or "unknown error"
            self.state.load()
            self.set_status(f"{message} Reload failed: {detail}", error=True)
        else:
            self.state.load()
            message += " Reloaded Niri."
            self.set_status(message, error=False)
        self._rebuild_pages()
        self._rebuild_sidebar()

    @staticmethod
    def _outputs_text(outputs: list[dict[str, Any]]) -> str:
        from . import kdl

        nodes = []
        for output in outputs:
            children = []
            if not bool(output.get("enabled", True)):
                children.append(kdl.Node("off"))
            if output.get("mode"):
                children.append(kdl.Node("mode", [str(output["mode"])]))
            if output.get("scale") is not None:
                children.append(kdl.Node("scale", [float(output["scale"])]))
            if output.get("transform"):
                children.append(kdl.Node("transform", [str(output["transform"])]))
            if output.get("x") is not None and output.get("y") is not None:
                children.append(
                    kdl.Node(
                        "position",
                        props={"x": int(output["x"]), "y": int(output["y"])},
                    )
                )
            if output.get("focus_at_startup"):
                children.append(kdl.Node("focus-at-startup"))
            nodes.append(kdl.Node("output", [str(output["name"])], children=children))
        return kdl.serialize_nodes(nodes)


class NiriSettingsApplication(Gtk.Application):
    def __init__(self, config_path: Path, managed_path: Path, outputs_path: Path):
        super().__init__(application_id=APP_ID, flags=Gio.ApplicationFlags.FLAGS_NONE)
        self.config_path = config_path
        self.managed_path = managed_path
        self.outputs_path = outputs_path
        self.connect("activate", self._on_activate)

    def _on_activate(self, _app: Gtk.Application) -> None:
        window = MainWindow(self, self.config_path, self.managed_path, self.outputs_path)
        window.present()


def run_gui(config_path: Path, managed_path: Path, outputs_path: Path) -> int:
    app = NiriSettingsApplication(config_path, managed_path, outputs_path)
    return app.run(sys.argv[:1])
