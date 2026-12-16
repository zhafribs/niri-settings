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
