"""Complete catalog of Niri 26.04 configuration settings.

Each Setting maps one UI row to a KDL node/argument/property.  `page` and
`section` drive the sidebar and card grouping; `form` tells the KDL writer how
to serialize a value into the managed fragment.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any


@dataclass
class Setting:
    key: str
    label: str
    page: str
    section: str
    kind: str
    default: Any = None
    form: str = "arg"
    description: str = ""
    choices: list[str] = field(default_factory=list)
    min: float | None = None
    max: float | None = None
    unit: str = ""
    placeholder: str = ""
    # Optional explicit KDL node path (defaults to key.split('.')).
    node_path: tuple[str, ...] | None = None
    prop: str | None = None
    # For repeated-child fields (e.g. debug ignore-drm-device).
    child_name: str | None = None
    optional: bool = False

    @property
    def path(self) -> tuple[str, ...]:
        if self.node_path is not None:
            return self.node_path
        parts = tuple(self.key.split("."))
        if self.form in ("toggle", "property", "optional_property", "repeated_child"):
            return parts[:-1]
        if self.form == "child_flag":
            return parts[:-1]
        return parts

    @property
    def property(self) -> str | None:
        if self.prop is not None:
            return self.prop
        if self.form in ("property", "optional_property"):
            return self.key.split(".")[-1]
        return None


SETTINGS: list[Setting] = []


def add(
    page: str,
    section: str,
    key: str,
    label: str,
    kind: str,
    default: Any = None,
    **kwargs: Any,
) -> None:
    SETTINGS.append(
        Setting(
            key=key,
            label=label,
            page=page,
            section=section,
            kind=kind,
            default=default,
            **kwargs,
        )
    )


def flag(page: str, section: str, key: str, label: str, default: bool = False, description: str = "") -> None:
    add(page, section, key, label, "bool", default, form="flag", description=description)


def toggle(page: str, section: str, key: str, label: str, default: bool = True, description: str = "") -> None:
    add(page, section, key, label, "bool", default, form="toggle", description=description)


def arg(page: str, section: str, key: str, label: str, kind: str, default: Any = None, **kwargs: Any) -> None:
    form = kwargs.pop("form", "arg")
    add(page, section, key, label, kind, default, form=form, **kwargs)


def prop(page: str, section: str, key: str, label: str, kind: str, default: Any = None, **kwargs: Any) -> None:
    add(page, section, key, label, kind, default, form="property", **kwargs)


# ---------------------------------------------------------------------------
# General
# ---------------------------------------------------------------------------
flag("General", "Compositor", "prefer-no-csd", "Prefer no CSD", False,
     "Ask clients to omit client-side decorations where possible.")
arg("General", "Compositor", "screenshot-path", "Screenshot path", "screenshot",
    "~/Pictures/Screenshots/Screenshot from %Y-%m-%d %H-%M-%S.png", form="screenshot",
    description="strftime-formatted path; empty disables saving screenshots to disk.")
flag("General", "Hotkey overlay", "hotkey-overlay.skip-at-startup", "Skip at startup", False,
     "Do not show the Important Hotkeys popup on startup.")
flag("General", "Hotkey overlay", "hotkey-overlay.hide-not-bound", "Hide unbound actions", False,
     "Only list actions that have a keybind.")
flag("General", "Notifications", "config-notification.disable-failed", "Disable failed config notification", False)
flag("General", "Clipboard", "clipboard.disable-primary", "Disable primary selection", False,
     "Disable the middle-click primary selection clipboard.")
arg("General", "Cursor", "cursor.xcursor-theme", "XCursor theme", "string", "default")
arg("General", "Cursor", "cursor.xcursor-size", "XCursor size", "int", 24, min=1, max=255, unit="px")
flag("General", "Cursor", "cursor.hide-when-typing", "Hide cursor while typing", False)
arg("General", "Cursor", "cursor.hide-after-inactive-ms", "Hide after inactive", "optional_int", None,
    min=0, max=600000, unit="ms", placeholder="unset")

toggle("General", "Xwayland", "xwayland-satellite.enabled", "Enable Xwayland satellite", True)
arg("General", "Xwayland", "xwayland-satellite.path", "Xwayland satellite path", "string", "xwayland-satellite")

add("General", "Switch events", "switch-events.lid-open", "Lid open", "kdl_children", "",
    form="children_raw", placeholder='spawn "systemctl" "suspend"')
add("General", "Switch events", "switch-events.lid-close", "Lid close", "kdl_children", "",
    form="children_raw", placeholder='spawn "systemctl" "suspend"')
add("General", "Switch events", "switch-events.tablet-mode-on", "Tablet mode on", "kdl_children", "",
    form="children_raw", placeholder='spawn "on-screen-keyboard"')
add("General", "Switch events", "switch-events.tablet-mode-off", "Tablet mode off", "kdl_children", "",
    form="children_raw", placeholder='spawn "pkill" "on-screen-keyboard"')

# ---------------------------------------------------------------------------
# Input
# ---------------------------------------------------------------------------
arg("Input", "Keyboard · XKB", "input.keyboard.xkb.rules", "Rules", "optional_string", None,
    description="XKB rules file, e.g. evdev.")
arg("Input", "Keyboard · XKB", "input.keyboard.xkb.model", "Model", "optional_string", None,
    description="XKB keyboard model.")
arg("Input", "Keyboard · XKB", "input.keyboard.xkb.layout", "Layout", "string", "", placeholder="us")
arg("Input", "Keyboard · XKB", "input.keyboard.xkb.variant", "Variant", "optional_string", None)
arg("Input", "Keyboard · XKB", "input.keyboard.xkb.options", "Options", "optional_string", None,
    placeholder="grp:win_space_toggle,ctrl:nocaps")
arg("Input", "Keyboard · XKB", "input.keyboard.xkb.file", "Keymap file", "optional_string", None)
arg("Input", "Keyboard", "input.keyboard.repeat-delay", "Repeat delay", "int", 600, min=1, max=65535, unit="ms")
arg("Input", "Keyboard", "input.keyboard.repeat-rate", "Repeat rate", "int", 25, min=1, max=255, unit="Hz")
arg("Input", "Keyboard", "input.keyboard.track-layout", "Track layout", "enum", "global",
    choices=["global", "window"])
flag("Input", "Keyboard", "input.keyboard.numlock", "Numlock on startup", False)

for device in ("touchpad", "mouse", "trackpoint", "trackball"):
    section = device.capitalize()
    flag("Input", section, f"input.{device}.off", "Disable device", False)
    if device == "touchpad":
        flag("Input", section, "input.touchpad.tap", "Tap to click", False)
        flag("Input", section, "input.touchpad.dwt", "Disable while typing", False)
        flag("Input", section, "input.touchpad.dwtp", "Disable while typing (trackpoint)", False)
        arg("Input", section, "input.touchpad.drag", "Drag", "bool", False)
        flag("Input", section, "input.touchpad.drag-lock", "Drag lock", False)
        arg("Input", section, "input.touchpad.click-method", "Click method", "optional_enum", "",
            choices=["clickfinger", "button-areas"])
        arg("Input", section, "input.touchpad.tap-button-map", "Tap button map", "optional_enum", "",
            choices=["left-right-middle", "left-middle-right"])
        flag("Input", section, "input.touchpad.disabled-on-external-mouse", "Disable on external mouse", False)
    flag("Input", section, f"input.{device}.natural-scroll", "Natural scrolling", False)
    arg("Input", section, f"input.{device}.accel-speed", "Acceleration speed", "float", 0.0, min=-1, max=1)
    arg("Input", section, f"input.{device}.accel-profile", "Acceleration profile", "optional_enum", "",
        choices=["adaptive", "flat"])
    arg("Input", section, f"input.{device}.scroll-method", "Scroll method", "optional_enum", "",
        choices=["no-scroll", "two-finger", "edge", "on-button-down"])
    arg("Input", section, f"input.{device}.scroll-button", "Scroll button", "optional_int", None,
        min=0, max=65535)
    flag("Input", section, f"input.{device}.scroll-button-lock", "Scroll button lock", False)
    flag("Input", section, f"input.{device}.left-handed", "Left handed", False)
    flag("Input", section, f"input.{device}.middle-emulation", "Middle emulation", False)
    if device in ("touchpad", "mouse"):
        add("Input", section, f"input.{device}.scroll-factor.base", "Scroll factor", "optional_float", None,
            form="arg", node_path=("input", device, "scroll-factor"), min=0, max=100)
        add("Input", section, f"input.{device}.scroll-factor.horizontal", "Scroll factor horizontal",
            "optional_float", None, form="property", node_path=("input", device, "scroll-factor"),
            prop="horizontal", min=-100, max=100)
        add("Input", section, f"input.{device}.scroll-factor.vertical", "Scroll factor vertical",
            "optional_float", None, form="property", node_path=("input", device, "scroll-factor"),
            prop="vertical", min=-100, max=100)

flag("Input", "Tablet", "input.tablet.off", "Disable tablet", False)
add("Input", "Tablet", "input.tablet.calibration-matrix", "Calibration matrix", "float_list", [],
    form="args_list", placeholder="1 0 0 0 1 0")
arg("Input", "Tablet", "input.tablet.map-to-output", "Map to output", "optional_string", None)
flag("Input", "Tablet", "input.tablet.map-to-focused-output", "Map to focused output", False)
flag("Input", "Tablet", "input.tablet.left-handed", "Left handed", False)

flag("Input", "Touch", "input.touch.off", "Disable touch", False)
add("Input", "Touch", "input.touch.calibration-matrix", "Calibration matrix", "float_list", [],
    form="args_list", placeholder="1 0 0 0 1 0")
arg("Input", "Touch", "input.touch.map-to-output", "Map to output", "optional_string", None)

flag("Input", "Focus", "input.disable-power-key-handling", "Disable power key handling", False)
flag("Input", "Focus", "input.workspace-auto-back-and-forth", "Workspace auto back-and-forth", False)
add("Input", "Focus", "input.warp-mouse-to-focus.mode", "Warp mouse to focus", "optional_enum", "",
    form="optional_property", node_path=("input", "warp-mouse-to-focus"), prop="mode",
    choices=["center-xy", "center-xy-always"])
add("Input", "Focus", "input.focus-follows-mouse.max-scroll-amount", "Focus follows mouse (max scroll)",
    "percent", "", form="optional_property", node_path=("input", "focus-follows-mouse"),
    prop="max-scroll-amount", placeholder="30%")
arg("Input", "Focus", "input.mod-key", "Mod key", "optional_enum", "",
    choices=["ctrl", "shift", "alt", "super", "iso_level3_shift", "iso_level5_shift"])
arg("Input", "Focus", "input.mod-key-nested", "Nested Mod key", "optional_enum", "",
    choices=["ctrl", "shift", "alt", "super", "iso_level3_shift", "iso_level5_shift"])

# ---------------------------------------------------------------------------
# Layout & appearance
# ---------------------------------------------------------------------------
arg("Layout", "Layout", "layout.gaps", "Gaps", "float", 16.0, min=0, max=65535, unit="px")
arg("Layout", "Layout", "layout.center-focused-column", "Center focused column", "enum", "never",
    choices=["never", "always", "on-overflow"])
flag("Layout", "Layout", "layout.always-center-single-column", "Always center single column", False)
flag("Layout", "Layout", "layout.empty-workspace-above-first", "Empty workspace above first", False)
arg("Layout", "Layout", "layout.default-column-display", "Default column display", "enum", "normal",
    choices=["normal", "tabbed"])
add("Layout", "Layout", "layout.preset-column-widths", "Preset column widths", "preset_list",
    ["proportion 0.33333", "proportion 0.5", "proportion 0.66667"], form="preset_list",
    placeholder="proportion 0.33333, proportion 0.5, fixed 1920")
add("Layout", "Layout", "layout.preset-window-heights", "Preset window heights", "preset_list",
    ["proportion 0.33333", "proportion 0.5", "proportion 0.66667"], form="preset_list",
    placeholder="proportion 0.33333, proportion 0.5, fixed 1080")
add("Layout", "Layout", "layout.default-column-width", "Default column width", "preset",
    "proportion 0.5", form="preset", placeholder="proportion 0.5 or fixed 1920 (empty = window decides)")
arg("Layout", "Layout", "layout.background-color", "Background color", "color", "#404040")
arg("Layout", "Struts", "layout.struts.left", "Left strut", "float", 0.0, min=-65535, max=65535, unit="px")
arg("Layout", "Struts", "layout.struts.right", "Right strut", "float", 0.0, min=-65535, max=65535, unit="px")
arg("Layout", "Struts", "layout.struts.top", "Top strut", "float", 0.0, min=-65535, max=65535, unit="px")
arg("Layout", "Struts", "layout.struts.bottom", "Bottom strut", "float", 0.0, min=-65535, max=65535, unit="px")

toggle("Layout", "Focus ring", "layout.focus-ring.enabled", "Enable focus ring", True)
arg("Layout", "Focus ring", "layout.focus-ring.width", "Width", "float", 4.0, min=0, max=65535, unit="px")
arg("Layout", "Focus ring", "layout.focus-ring.active-color", "Active color", "color", "#7fc8ff")
arg("Layout", "Focus ring", "layout.focus-ring.inactive-color", "Inactive color", "color", "#505050")
arg("Layout", "Focus ring", "layout.focus-ring.urgent-color", "Urgent color", "color", "#9b0000")
add("Layout", "Focus ring", "layout.focus-ring.active-gradient", "Active gradient", "gradient", "",
    form="gradient", placeholder='from="#80c8ff" to="#c7ff7f" angle=45')
add("Layout", "Focus ring", "layout.focus-ring.inactive-gradient", "Inactive gradient", "gradient", "",
    form="gradient", placeholder='from="#505050" to="#808080" angle=45')
add("Layout", "Focus ring", "layout.focus-ring.urgent-gradient", "Urgent gradient", "gradient", "",
    form="gradient", placeholder='from="#9b0000" to="#ff0000" angle=45')

toggle("Layout", "Border", "layout.border.enabled", "Enable border", False)
arg("Layout", "Border", "layout.border.width", "Width", "float", 4.0, min=0, max=65535, unit="px")
arg("Layout", "Border", "layout.border.active-color", "Active color", "color", "#ffc87f")
arg("Layout", "Border", "layout.border.inactive-color", "Inactive color", "color", "#505050")
arg("Layout", "Border", "layout.border.urgent-color", "Urgent color", "color", "#9b0000")
add("Layout", "Border", "layout.border.active-gradient", "Active gradient", "gradient", "",
    form="gradient", placeholder='from="#e5989b" to="#ffb4a2" angle=45')
add("Layout", "Border", "layout.border.inactive-gradient", "Inactive gradient", "gradient", "",
    form="gradient", placeholder='from="#505050" to="#808080" angle=45')
add("Layout", "Border", "layout.border.urgent-gradient", "Urgent gradient", "gradient", "",
    form="gradient", placeholder='from="#9b0000" to="#ff0000" angle=45')

toggle("Layout", "Shadow", "layout.shadow.enabled", "Enable shadow", False)
arg("Layout", "Shadow", "layout.shadow.draw-behind-window", "Draw behind window", "bool", False)
arg("Layout", "Shadow", "layout.shadow.softness", "Softness", "float", 30.0, min=0, max=1024, unit="px")
arg("Layout", "Shadow", "layout.shadow.spread", "Spread", "float", 5.0, min=-1024, max=1024, unit="px")
prop("Layout", "Shadow", "layout.shadow.offset.x", "Offset X", "float", 0.0, min=-65535, max=65535, unit="px")
prop("Layout", "Shadow", "layout.shadow.offset.y", "Offset Y", "float", 5.0, min=-65535, max=65535, unit="px")
arg("Layout", "Shadow", "layout.shadow.color", "Color", "color", "#0007")
arg("Layout", "Shadow", "layout.shadow.inactive-color", "Inactive color", "optional_color", None)

toggle("Layout", "Tab indicator", "layout.tab-indicator.enabled", "Enable tab indicator", True)
flag("Layout", "Tab indicator", "layout.tab-indicator.hide-when-single-tab", "Hide when single tab", False)
flag("Layout", "Tab indicator", "layout.tab-indicator.place-within-column", "Place within column", False)
arg("Layout", "Tab indicator", "layout.tab-indicator.gap", "Gap", "float", 5.0, min=-65535, max=65535, unit="px")
arg("Layout", "Tab indicator", "layout.tab-indicator.width", "Width", "float", 4.0, min=0, max=65535, unit="px")
prop("Layout", "Tab indicator", "layout.tab-indicator.length.total-proportion", "Length (total proportion)",
     "float", 0.5, min=0, max=1)
arg("Layout", "Tab indicator", "layout.tab-indicator.position", "Position", "enum", "left",
    choices=["left", "right", "top", "bottom"])
arg("Layout", "Tab indicator", "layout.tab-indicator.gaps-between-tabs", "Gaps between tabs",
    "float", 0.0, min=0, max=65535, unit="px")
arg("Layout", "Tab indicator", "layout.tab-indicator.corner-radius", "Corner radius",
    "float", 0.0, min=0, max=65535, unit="px")
arg("Layout", "Tab indicator", "layout.tab-indicator.active-color", "Active color", "optional_color", None)
arg("Layout", "Tab indicator", "layout.tab-indicator.inactive-color", "Inactive color", "optional_color", None)
arg("Layout", "Tab indicator", "layout.tab-indicator.urgent-color", "Urgent color", "optional_color", None)
add("Layout", "Tab indicator", "layout.tab-indicator.active-gradient", "Active gradient", "gradient", "",
    form="gradient", placeholder='from="#80c8ff" to="#c7ff7f"')
add("Layout", "Tab indicator", "layout.tab-indicator.inactive-gradient", "Inactive gradient", "gradient", "",
    form="gradient", placeholder='from="#505050" to="#808080"')
add("Layout", "Tab indicator", "layout.tab-indicator.urgent-gradient", "Urgent gradient", "gradient", "",
    form="gradient", placeholder='from="#9b0000" to="#ff0000"')

toggle("Layout", "Insert hint", "layout.insert-hint.enabled", "Enable insert hint", True)
arg("Layout", "Insert hint", "layout.insert-hint.color", "Color", "color", "#7fc8ff80")
add("Layout", "Insert hint", "layout.insert-hint.gradient", "Gradient", "gradient", "", form="gradient",
    placeholder='from="#80c8ff" to="#c7ff7f"')

toggle("Layout", "Blur", "blur.enabled", "Enable blur", True)
arg("Layout", "Blur", "blur.passes", "Passes", "int", 3, min=1, max=255)
arg("Layout", "Blur", "blur.offset", "Offset", "float", 3.0, min=0, max=100)
arg("Layout", "Blur", "blur.noise", "Noise", "float", 0.02, min=0, max=1000)
arg("Layout", "Blur", "blur.saturation", "Saturation", "float", 1.5, min=0, max=1000)

arg("Layout", "Overview", "overview.zoom", "Zoom", "float", 0.5, min=0, max=1)
arg("Layout", "Overview", "overview.backdrop-color", "Backdrop color", "color", "#262626")
toggle("Layout", "Overview", "overview.workspace-shadow.enabled", "Workspace shadow", True)
prop("Layout", "Overview", "overview.workspace-shadow.offset.x", "Shadow offset X",
     "float", 0.0, min=-65535, max=65535, unit="px")
prop("Layout", "Overview", "overview.workspace-shadow.offset.y", "Shadow offset Y",
     "float", 10.0, min=-65535, max=65535, unit="px")
arg("Layout", "Overview", "overview.workspace-shadow.softness", "Shadow softness", "float", 40.0,
    min=0, max=1024, unit="px")
arg("Layout", "Overview", "overview.workspace-shadow.spread", "Shadow spread", "float", 10.0,
    min=-1024, max=1024, unit="px")
arg("Layout", "Overview", "overview.workspace-shadow.color", "Shadow color", "color", "#00000050")

# ---------------------------------------------------------------------------
# Gestures & recent windows
# ---------------------------------------------------------------------------
arg("Gestures", "Drag-and-drop edge scroll", "gestures.dnd-edge-view-scroll.trigger-width",
    "Trigger width", "float", 30.0, min=0, max=65535, unit="px")
arg("Gestures", "Drag-and-drop edge scroll", "gestures.dnd-edge-view-scroll.delay-ms",
    "Delay", "int", 100, min=0, max=65535, unit="ms")
arg("Gestures", "Drag-and-drop edge scroll", "gestures.dnd-edge-view-scroll.max-speed",
    "Max speed", "float", 1500.0, min=0, max=1000000, unit="px/s")
arg("Gestures", "Drag-and-drop edge workspace switch", "gestures.dnd-edge-workspace-switch.trigger-height",
    "Trigger height", "float", 50.0, min=0, max=65535, unit="px")
arg("Gestures", "Drag-and-drop edge workspace switch", "gestures.dnd-edge-workspace-switch.delay-ms",
    "Delay", "int", 100, min=0, max=65535, unit="ms")
arg("Gestures", "Drag-and-drop edge workspace switch", "gestures.dnd-edge-workspace-switch.max-speed",
    "Max speed", "float", 1500.0, min=0, max=1000000, unit="px/s")
for corner in ("off", "top-left", "top-right", "bottom-left", "bottom-right"):
    label = "Disable hot corners" if corner == "off" else corner.replace("-", " ").capitalize()
    description = (
        "Disable all hot corners. Niri enables top-left by default when no corner is configured."
        if corner == "off"
        else "Trigger the overview at this monitor corner."
    )
    add(
        "Gestures",
        "Hot corners",
        f"gestures.hot-corners.{corner}",
        label,
        "bool",
        corner == "top-left",
        form="child_flag",
        node_path=("gestures", "hot-corners"),
        child_name=corner,
        description=description,
    )

toggle("Gestures", "Recent windows (MRU)", "recent-windows.enabled", "Enable recent windows", True)
arg("Gestures", "Recent windows (MRU)", "recent-windows.debounce-ms", "Debounce", "int", 750,
    min=0, max=65535, unit="ms")
arg("Gestures", "Recent windows (MRU)", "recent-windows.open-delay-ms", "Open delay", "int", 150,
    min=0, max=65535, unit="ms")
arg("Gestures", "Recent windows (MRU)", "recent-windows.highlight.active-color", "Highlight active color",
    "color", "#999999")
arg("Gestures", "Recent windows (MRU)", "recent-windows.highlight.urgent-color", "Highlight urgent color",
    "color", "#ff9999")
arg("Gestures", "Recent windows (MRU)", "recent-windows.highlight.padding", "Highlight padding",
    "float", 30.0, min=0, max=65535, unit="px")
arg("Gestures", "Recent windows (MRU)", "recent-windows.highlight.corner-radius", "Highlight corner radius",
    "float", 0.0, min=0, max=65535, unit="px")
arg("Gestures", "Recent windows (MRU)", "recent-windows.previews.max-height", "Preview max height",
    "float", 480.0, min=1, max=65535, unit="px")
arg("Gestures", "Recent windows (MRU)", "recent-windows.previews.max-scale", "Preview max scale",
    "float", 0.5, min=0, max=1)

# ---------------------------------------------------------------------------
# Animations
# ---------------------------------------------------------------------------
toggle("Animations", "Animations", "animations.enabled", "Enable animations", True)
arg("Animations", "Animations", "animations.slowdown", "Slowdown", "float", 1.0, min=0)

for anim in [
    "workspace-switch",
    "window-open",
    "window-close",
    "horizontal-view-movement",
    "window-movement",
    "window-resize",
    "config-notification-open-close",
    "exit-confirmation-open-close",
    "screenshot-ui-open",
    "overview-open-close",
    "recent-windows-close",
]:
    add("Animations", "Per-animation KDL", f"animations.{anim}", anim, "kdl_children", "",
        form="children_raw", placeholder='duration-ms 150; curve "ease-out-expo"')

# ---------------------------------------------------------------------------
# Environment & debug
# ---------------------------------------------------------------------------
add("System", "Environment", "environment", "Environment variables", "map", {},
    form="environment", description="Variables exported into the Niri session.")
arg("System", "Debug", "debug.preview-render", "Preview render", "optional_enum", "",
    choices=["screencast", "screen-capture"])
for name in [
    "dbus-interfaces-in-non-session-instances",
    "wait-for-frame-completion-before-queueing",
    "enable-overlay-planes",
    "disable-cursor-plane",
    "disable-direct-scanout",
    "keep-max-bpc-unchanged",
    "restrict-primary-scanout-to-matching-format",
    "force-disable-connectors-on-resume",
    "force-pipewire-invalid-modifier",
    "emulate-zero-presentation-time",
    "disable-resize-throttling",
    "disable-transactions",
    "keep-laptop-panel-on-when-lid-is-closed",
    "disable-monitor-names",
    "strict-new-window-focus-policy",
    "honor-xdg-activation-with-invalid-serial",
    "deactivate-unfocused-windows",
    "skip-cursor-only-updates-during-vrr",
]:
    flag("System", "Debug", f"debug.{name}", name.replace("-", " ").capitalize(), False)
arg("System", "Debug", "debug.render-drm-device", "Render DRM device", "optional_string", None)
add("System", "Debug", "debug.ignore-drm-device", "Ignored DRM devices", "string_list", [],
    form="repeated_child", child_name="ignore-drm-device",
    description="Comma-separated paths; each becomes an ignore-drm-device node.")


# Human-friendly descriptions for settings that only had a label. Keeping them
# here avoids repeating long strings in the catalog declarations above.
_DESCRIPTIONS: dict[str, str] = {
    "config-notification.disable-failed": "Suppress the notification shown when the configuration fails to load.",
    "cursor.xcursor-theme": "XCursor theme name used by Niri and Xwayland clients.",
    "cursor.xcursor-size": "XCursor size in pixels.",
    "cursor.hide-when-typing": "Hide the pointer while typing.",
    "cursor.hide-after-inactive-ms": "Hide the pointer after this many milliseconds without movement; leave unset to disable.",
    "xwayland-satellite.enabled": "Launch Xwayland Satellite automatically to run X11 applications.",
    "xwayland-satellite.path": "Path or command name of the Xwayland Satellite executable.",
    "switch-events.lid-open": "KDL actions to run when the laptop lid opens.",
    "switch-events.lid-close": "KDL actions to run when the laptop lid closes.",
    "switch-events.tablet-mode-on": "KDL actions to run when tablet mode is entered.",
    "switch-events.tablet-mode-off": "KDL actions to run when tablet mode is exited.",
    "input.keyboard.xkb.layout": "XKB keyboard layout, such as us or gb.",
    "input.keyboard.xkb.variant": "XKB layout variant, when the selected layout defines one.",
    "input.keyboard.xkb.options": "Comma-separated XKB options, such as grp:win_space_toggle,ctrl:nocaps.",
    "input.keyboard.xkb.file": "Path to a custom XKB keymap file; overrides the layout settings.",
    "input.keyboard.repeat-delay": "Delay before a held key starts repeating.",
    "input.keyboard.repeat-rate": "Key repeat rate in keys per second.",
    "input.keyboard.track-layout": "Track the active keyboard layout globally or per window.",
    "input.keyboard.numlock": "Enable NumLock when Niri starts.",
    "input.touchpad.tap": "Tap the touchpad to click.",
    "input.touchpad.dwt": "Disable the touchpad while typing.",
    "input.touchpad.dwtp": "Disable the touchpad while typing on a trackpoint.",
    "input.touchpad.drag": "Enable tap-and-drag.",
    "input.touchpad.drag-lock": "Keep dragging after a tap-and-drag gesture.",
    "input.touchpad.click-method": "Click method: clickfinger or button-areas.",
    "input.touchpad.tap-button-map": "Button mapping for two- and three-finger taps.",
    "input.touchpad.disabled-on-external-mouse": "Disable the touchpad while an external mouse is connected.",
    "input.touchpad.scroll-factor.base": "Uniform scroll speed multiplier; leave unset to use the default.",
    "input.touchpad.scroll-factor.horizontal": "Horizontal scroll speed multiplier; leave unset to inherit the uniform value.",
    "input.touchpad.scroll-factor.vertical": "Vertical scroll speed multiplier; leave unset to inherit the uniform value.",
    "input.mouse.scroll-factor.base": "Uniform scroll speed multiplier; leave unset to use the default.",
    "input.mouse.scroll-factor.horizontal": "Horizontal scroll speed multiplier; leave unset to inherit the uniform value.",
    "input.mouse.scroll-factor.vertical": "Vertical scroll speed multiplier; leave unset to inherit the uniform value.",
    "input.tablet.calibration-matrix": "Nine-value calibration matrix as space-separated numbers.",
    "input.tablet.map-to-output": "Map tablet input to a specific output connector.",
    "input.tablet.map-to-focused-output": "Map tablet input to the currently focused output.",
    "input.tablet.left-handed": "Swap pen buttons for left-handed use.",
    "input.touch.calibration-matrix": "Nine-value calibration matrix as space-separated numbers.",
    "input.touch.map-to-output": "Map touch input to a specific output connector.",
    "input.disable-power-key-handling": "Let logind handle the power key instead of Niri.",
    "input.workspace-auto-back-and-forth": "Return to the previous workspace when switching back.",
    "input.warp-mouse-to-focus.mode": "Warp the pointer to focused windows: center-xy or center-xy-always.",
    "input.focus-follows-mouse.max-scroll-amount": "Maximum view scroll when focusing a partially visible window, e.g. 30%.",
    "input.mod-key": "Physical modifier used for Mod in keybinds.",
    "input.mod-key-nested": "Mod key used when Niri runs nested inside another compositor.",
    "layout.gaps": "Space between tiled windows in logical pixels.",
    "layout.center-focused-column": "When to center the focused column: never, always, or on-overflow.",
    "layout.always-center-single-column": "Center a single column even when it fits fully on screen.",
    "layout.empty-workspace-above-first": "Keep an empty workspace above the first occupied one.",
    "layout.default-column-display": "How new columns are displayed: normal or tabbed.",
    "layout.preset-column-widths": "Width presets offered while resizing columns, e.g. proportion 0.5 or fixed 1920.",
    "layout.preset-window-heights": "Height presets offered while resizing windows.",
    "layout.default-column-width": "Initial width for new columns; leave empty to let the window decide.",
    "layout.background-color": "Background color behind windows and workspaces.",
    "layout.struts.left": "Reserve space on the left edge for panels or bars.",
    "layout.struts.right": "Reserve space on the right edge for panels or bars.",
    "layout.struts.top": "Reserve space on the top edge for panels or bars.",
    "layout.struts.bottom": "Reserve space on the bottom edge for panels or bars.",
    "layout.shadow.enabled": "Draw shadows around windows.",
    "layout.shadow.draw-behind-window": "Also draw shadows behind fully opaque windows.",
    "layout.shadow.softness": "Blur softness radius of the window shadow in logical pixels.",
    "layout.shadow.spread": "Expand or shrink the window shadow by this many pixels.",
    "layout.shadow.offset.x": "Horizontal window shadow offset in logical pixels.",
    "layout.shadow.offset.y": "Vertical window shadow offset in logical pixels.",
    "layout.shadow.color": "Color of the window shadow.",
    "layout.shadow.inactive-color": "Optional shadow color for unfocused windows.",
    "layout.tab-indicator.hide-when-single-tab": "Hide the tab indicator when only one tab is open.",
    "layout.tab-indicator.place-within-column": "Place the indicator inside the column instead of above windows.",
    "layout.tab-indicator.gap": "Gap between the tab indicator and windows.",
    "layout.tab-indicator.width": "Thickness of the tab indicator in logical pixels.",
    "layout.tab-indicator.length.total-proportion": "Fraction of the column width covered by the tab indicator.",
    "layout.tab-indicator.position": "Edge of the column where the tab indicator sits.",
    "layout.tab-indicator.gaps-between-tabs": "Space between per-tab indicator segments.",
    "layout.tab-indicator.corner-radius": "Corner radius of the tab indicator.",
    "layout.tab-indicator.active-color": "Tab indicator color for the focused window.",
    "layout.tab-indicator.inactive-color": "Tab indicator color for unfocused windows.",
    "layout.tab-indicator.urgent-color": "Tab indicator color for urgent windows.",
    "layout.insert-hint.color": "Color of the insertion hint shown where a new window will open.",
    "layout.insert-hint.gradient": "Optional KDL gradient for the insertion hint.",
    "blur.enabled": "Enable background blur behind windows and layer surfaces.",
    "blur.passes": "Number of blur passes; higher values are smoother but slower.",
    "blur.offset": "Blur sample spread in logical pixels.",
    "blur.noise": "Amount of noise added to blurred regions.",
    "blur.saturation": "Saturation multiplier for blurred regions.",
    "overview.zoom": "Zoom factor for workspace previews in the overview.",
    "overview.backdrop-color": "Color behind the overview workspace grid.",
    "overview.workspace-shadow.enabled": "Draw shadows behind workspace previews in the overview.",
    "overview.workspace-shadow.offset.x": "Horizontal overview workspace shadow offset.",
    "overview.workspace-shadow.offset.y": "Vertical overview workspace shadow offset.",
    "overview.workspace-shadow.softness": "Overview workspace shadow softness radius.",
    "overview.workspace-shadow.spread": "Expand or shrink the overview workspace shadow.",
    "overview.workspace-shadow.color": "Overview workspace shadow color.",
    "gestures.dnd-edge-view-scroll.trigger-width": "Distance from the view edge that starts edge scrolling.",
    "gestures.dnd-edge-view-scroll.delay-ms": "Delay before drag-and-drop edge scrolling begins.",
    "gestures.dnd-edge-view-scroll.max-speed": "Maximum drag-and-drop edge scroll speed in pixels per second.",
    "gestures.dnd-edge-workspace-switch.trigger-height": "Distance from the workspace edge that starts switching.",
    "gestures.dnd-edge-workspace-switch.delay-ms": "Delay before drag-and-drop edge workspace switching begins.",
    "gestures.dnd-edge-workspace-switch.max-speed": "Maximum drag-and-drop edge workspace switch speed in pixels per second.",
    "recent-windows.enabled": "Enable the recent-windows (MRU) overlay.",
    "recent-windows.debounce-ms": "Ignore rapid focus changes within this time window.",
    "recent-windows.open-delay-ms": "Delay before opening the recent-windows overlay.",
    "recent-windows.highlight.active-color": "Highlight color for the focused window.",
    "recent-windows.highlight.urgent-color": "Highlight color for urgent windows.",
    "recent-windows.highlight.padding": "Padding around the highlighted window.",
    "recent-windows.highlight.corner-radius": "Corner radius of the window highlight.",
    "recent-windows.previews.max-height": "Maximum preview height in logical pixels.",
    "recent-windows.previews.max-scale": "Maximum preview scale relative to the window.",
    "animations.enabled": "Enable compositor animations.",
    "animations.slowdown": "Animation speed multiplier; 1.0 is normal and 0.5 is twice as fast.",
    "debug.preview-render": "Preview render source: screencast or screen-capture.",
    "debug.render-drm-device": "Force rendering on a specific DRM device path.",
}

_DEVICE_SUFFIX_DESCRIPTIONS: dict[str, str] = {
    "off": "Disable this input device.",
    "natural-scroll": "Reverse the scroll direction.",
    "accel-speed": "Pointer acceleration speed from -1 to 1.",
    "accel-profile": "Acceleration profile: adaptive, flat, or a custom curve.",
    "scroll-method": "Scroll method used by this device.",
    "scroll-button": "Mouse button number used for on-button-down scrolling.",
    "scroll-button-lock": "Keep scroll-button mode active until pressed again.",
    "left-handed": "Swap left and right buttons.",
    "middle-emulation": "Emit a middle click when both buttons are pressed.",
}

_PROPERTY_SUFFIX_DESCRIPTIONS: dict[str, str] = {
    "enabled": "Show this visual indicator.",
    "width": "Thickness of this visual indicator in logical pixels.",
    "active-color": "Color used while the window or group is focused.",
    "inactive-color": "Color used while the window is unfocused.",
    "urgent-color": "Color used when the window is urgent.",
    "active-gradient": "Optional KDL gradient for the focused state, e.g. from=\"#80c8ff\" to=\"#c7ff7f\" angle=45.",
    "inactive-gradient": "Optional KDL gradient for the unfocused state.",
    "urgent-gradient": "Optional KDL gradient for the urgent state.",
}


def _apply_descriptions() -> None:
    for setting in SETTINGS:
        if setting.description:
            continue
        if setting.key in _DESCRIPTIONS:
            setting.description = _DESCRIPTIONS[setting.key]
            continue
        if setting.key.startswith("animations."):
            setting.description = f"Timing and curve KDL for the {setting.label} animation (duration-ms, curve, or spring)."
            continue
        if setting.key.startswith("debug."):
            setting.description = f"Enable the Niri diagnostic option {setting.key[6:]}."
            continue
        if setting.page == "Input":
            suffix = setting.key.rsplit(".", 1)[-1]
            if suffix in _DEVICE_SUFFIX_DESCRIPTIONS:
                setting.description = _DEVICE_SUFFIX_DESCRIPTIONS[suffix]
                continue
        if setting.page == "Layout":
            suffix = setting.key.rsplit(".", 1)[-1]
            if suffix in _PROPERTY_SUFFIX_DESCRIPTIONS:
                setting.description = _PROPERTY_SUFFIX_DESCRIPTIONS[suffix]
                continue
        setting.description = f"Configure {setting.label.lower()}."


_apply_descriptions()
