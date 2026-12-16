# Niri settings catalog

All settings tracked by `niri_settings/schema.py` (Niri 26.04).


## General


### Compositor

- **Prefer no CSD** — `prefer-no-csd` (bool; default: `False`)
- **Screenshot path** — `screenshot-path` (screenshot; default: `~/Pictures/Screenshots/Screenshot from %Y-%m-%d %H-%M-%S.png`)

### Hotkey overlay

- **Skip at startup** — `hotkey-overlay.skip-at-startup` (bool; default: `False`)
- **Hide unbound actions** — `hotkey-overlay.hide-not-bound` (bool; default: `False`)

### Notifications

- **Disable failed config notification** — `config-notification.disable-failed` (bool; default: `False`)

### Clipboard

- **Disable primary selection** — `clipboard.disable-primary` (bool; default: `False`)

### Cursor

- **XCursor theme** — `cursor.xcursor-theme` (string; default: `default`)
- **XCursor size** — `cursor.xcursor-size` (int; default: `24`)
- **Hide cursor while typing** — `cursor.hide-when-typing` (bool; default: `False`)
- **Hide after inactive** — `cursor.hide-after-inactive-ms` (optional_int; default: `None`)

### Xwayland

- **Enable Xwayland satellite** — `xwayland-satellite.enabled` (bool; default: `True`)
- **Xwayland satellite path** — `xwayland-satellite.path` (string; default: `xwayland-satellite`)

### Switch events

- **Lid open** — `switch-events.lid-open` (kdl_children; default: ``)
- **Lid close** — `switch-events.lid-close` (kdl_children; default: ``)
- **Tablet mode on** — `switch-events.tablet-mode-on` (kdl_children; default: ``)
- **Tablet mode off** — `switch-events.tablet-mode-off` (kdl_children; default: ``)

## Input


### Keyboard · XKB

- **Rules** — `input.keyboard.xkb.rules` (optional_string; default: `None`)
- **Model** — `input.keyboard.xkb.model` (optional_string; default: `None`)
- **Layout** — `input.keyboard.xkb.layout` (string; default: ``)
- **Variant** — `input.keyboard.xkb.variant` (optional_string; default: `None`)
- **Options** — `input.keyboard.xkb.options` (optional_string; default: `None`)
- **Keymap file** — `input.keyboard.xkb.file` (optional_string; default: `None`)

### Keyboard

- **Repeat delay** — `input.keyboard.repeat-delay` (int; default: `600`)
- **Repeat rate** — `input.keyboard.repeat-rate` (int; default: `25`)
- **Track layout** — `input.keyboard.track-layout` (enum — choices: `global`, `window`; default: `global`)
- **Numlock on startup** — `input.keyboard.numlock` (bool; default: `False`)

### Touchpad

- **Disable device** — `input.touchpad.off` (bool; default: `False`)
- **Tap to click** — `input.touchpad.tap` (bool; default: `False`)
- **Disable while typing** — `input.touchpad.dwt` (bool; default: `False`)
- **Disable while typing (trackpoint)** — `input.touchpad.dwtp` (bool; default: `False`)
- **Drag** — `input.touchpad.drag` (bool; default: `False`)
- **Drag lock** — `input.touchpad.drag-lock` (bool; default: `False`)
- **Click method** — `input.touchpad.click-method` (optional_enum — choices: `clickfinger`, `button-areas`; default: ``)
- **Tap button map** — `input.touchpad.tap-button-map` (optional_enum — choices: `left-right-middle`, `left-middle-right`; default: ``)
- **Disable on external mouse** — `input.touchpad.disabled-on-external-mouse` (bool; default: `False`)
- **Natural scrolling** — `input.touchpad.natural-scroll` (bool; default: `False`)
- **Acceleration speed** — `input.touchpad.accel-speed` (float; default: `0.0`)
- **Acceleration profile** — `input.touchpad.accel-profile` (optional_enum — choices: `adaptive`, `flat`; default: ``)
- **Scroll method** — `input.touchpad.scroll-method` (optional_enum — choices: `no-scroll`, `two-finger`, `edge`, `on-button-down`; default: ``)
- **Scroll button** — `input.touchpad.scroll-button` (optional_int; default: `None`)
- **Scroll button lock** — `input.touchpad.scroll-button-lock` (bool; default: `False`)
- **Left handed** — `input.touchpad.left-handed` (bool; default: `False`)
- **Middle emulation** — `input.touchpad.middle-emulation` (bool; default: `False`)
- **Scroll factor** — `input.touchpad.scroll-factor.base` (optional_float; default: `None`)
- **Scroll factor horizontal** — `input.touchpad.scroll-factor.horizontal` (optional_float; default: `None`)
- **Scroll factor vertical** — `input.touchpad.scroll-factor.vertical` (optional_float; default: `None`)

### Mouse

- **Disable device** — `input.mouse.off` (bool; default: `False`)
- **Natural scrolling** — `input.mouse.natural-scroll` (bool; default: `False`)
- **Acceleration speed** — `input.mouse.accel-speed` (float; default: `0.0`)
- **Acceleration profile** — `input.mouse.accel-profile` (optional_enum — choices: `adaptive`, `flat`; default: ``)
- **Scroll method** — `input.mouse.scroll-method` (optional_enum — choices: `no-scroll`, `two-finger`, `edge`, `on-button-down`; default: ``)
- **Scroll button** — `input.mouse.scroll-button` (optional_int; default: `None`)
- **Scroll button lock** — `input.mouse.scroll-button-lock` (bool; default: `False`)
- **Left handed** — `input.mouse.left-handed` (bool; default: `False`)
- **Middle emulation** — `input.mouse.middle-emulation` (bool; default: `False`)
- **Scroll factor** — `input.mouse.scroll-factor.base` (optional_float; default: `None`)
- **Scroll factor horizontal** — `input.mouse.scroll-factor.horizontal` (optional_float; default: `None`)
- **Scroll factor vertical** — `input.mouse.scroll-factor.vertical` (optional_float; default: `None`)

### Trackpoint

- **Disable device** — `input.trackpoint.off` (bool; default: `False`)
- **Natural scrolling** — `input.trackpoint.natural-scroll` (bool; default: `False`)
- **Acceleration speed** — `input.trackpoint.accel-speed` (float; default: `0.0`)
- **Acceleration profile** — `input.trackpoint.accel-profile` (optional_enum — choices: `adaptive`, `flat`; default: ``)
- **Scroll method** — `input.trackpoint.scroll-method` (optional_enum — choices: `no-scroll`, `two-finger`, `edge`, `on-button-down`; default: ``)
- **Scroll button** — `input.trackpoint.scroll-button` (optional_int; default: `None`)
- **Scroll button lock** — `input.trackpoint.scroll-button-lock` (bool; default: `False`)
- **Left handed** — `input.trackpoint.left-handed` (bool; default: `False`)
- **Middle emulation** — `input.trackpoint.middle-emulation` (bool; default: `False`)
- **Scroll factor** — `input.trackpoint.scroll-factor.base` (optional_float; default: `None`)
- **Scroll factor horizontal** — `input.trackpoint.scroll-factor.horizontal` (optional_float; default: `None`)
- **Scroll factor vertical** — `input.trackpoint.scroll-factor.vertical` (optional_float; default: `None`)

### Trackball

- **Disable device** — `input.trackball.off` (bool; default: `False`)
- **Natural scrolling** — `input.trackball.natural-scroll` (bool; default: `False`)
- **Acceleration speed** — `input.trackball.accel-speed` (float; default: `0.0`)
- **Acceleration profile** — `input.trackball.accel-profile` (optional_enum — choices: `adaptive`, `flat`; default: ``)
- **Scroll method** — `input.trackball.scroll-method` (optional_enum — choices: `no-scroll`, `two-finger`, `edge`, `on-button-down`; default: ``)
- **Scroll button** — `input.trackball.scroll-button` (optional_int; default: `None`)
- **Scroll button lock** — `input.trackball.scroll-button-lock` (bool; default: `False`)
- **Left handed** — `input.trackball.left-handed` (bool; default: `False`)
- **Middle emulation** — `input.trackball.middle-emulation` (bool; default: `False`)
- **Scroll factor** — `input.trackball.scroll-factor.base` (optional_float; default: `None`)
- **Scroll factor horizontal** — `input.trackball.scroll-factor.horizontal` (optional_float; default: `None`)
- **Scroll factor vertical** — `input.trackball.scroll-factor.vertical` (optional_float; default: `None`)

### Tablet

- **Disable tablet** — `input.tablet.off` (bool; default: `False`)
- **Calibration matrix** — `input.tablet.calibration-matrix` (float_list; default: `[]`)
- **Map to output** — `input.tablet.map-to-output` (optional_string; default: `None`)
- **Map to focused output** — `input.tablet.map-to-focused-output` (bool; default: `False`)
- **Left handed** — `input.tablet.left-handed` (bool; default: `False`)

### Touch

- **Disable touch** — `input.touch.off` (bool; default: `False`)
- **Calibration matrix** — `input.touch.calibration-matrix` (float_list; default: `[]`)
- **Map to output** — `input.touch.map-to-output` (optional_string; default: `None`)

### Focus

- **Disable power key handling** — `input.disable-power-key-handling` (bool; default: `False`)
- **Workspace auto back-and-forth** — `input.workspace-auto-back-and-forth` (bool; default: `False`)
- **Warp mouse to focus** — `input.warp-mouse-to-focus.mode` (optional_enum — choices: `center-xy`, `center-xy-always`; default: ``)
- **Focus follows mouse (max scroll)** — `input.focus-follows-mouse.max-scroll-amount` (percent; default: ``)
- **Mod key** — `input.mod-key` (optional_enum — choices: `ctrl`, `shift`, `alt`, `super`, `iso_level3_shift`, `iso_level5_shift`; default: ``)
- **Nested Mod key** — `input.mod-key-nested` (optional_enum — choices: `ctrl`, `shift`, `alt`, `super`, `iso_level3_shift`, `iso_level5_shift`; default: ``)

## Layout


### Layout

- **Gaps** — `layout.gaps` (float; default: `16.0`)
- **Center focused column** — `layout.center-focused-column` (enum — choices: `never`, `always`, `on-overflow`; default: `never`)
- **Always center single column** — `layout.always-center-single-column` (bool; default: `False`)
- **Empty workspace above first** — `layout.empty-workspace-above-first` (bool; default: `False`)
- **Default column display** — `layout.default-column-display` (enum — choices: `normal`, `tabbed`; default: `normal`)
- **Preset column widths** — `layout.preset-column-widths` (preset_list; default: `["proportion 0.33333", "proportion 0.5", "proportion 0.66667"]`)
- **Preset window heights** — `layout.preset-window-heights` (preset_list; default: `["proportion 0.33333", "proportion 0.5", "proportion 0.66667"]`)
- **Default column width** — `layout.default-column-width` (preset; default: `proportion 0.5`)
- **Background color** — `layout.background-color` (color; default: `#404040`)

### Struts

- **Left strut** — `layout.struts.left` (float; default: `0.0`)
- **Right strut** — `layout.struts.right` (float; default: `0.0`)
- **Top strut** — `layout.struts.top` (float; default: `0.0`)
- **Bottom strut** — `layout.struts.bottom` (float; default: `0.0`)

### Focus ring

- **Enable focus ring** — `layout.focus-ring.enabled` (bool; default: `True`)
- **Width** — `layout.focus-ring.width` (float; default: `4.0`)
- **Active color** — `layout.focus-ring.active-color` (color; default: `#7fc8ff`)
- **Inactive color** — `layout.focus-ring.inactive-color` (color; default: `#505050`)
- **Urgent color** — `layout.focus-ring.urgent-color` (color; default: `#9b0000`)
- **Active gradient** — `layout.focus-ring.active-gradient` (gradient; default: ``)
- **Inactive gradient** — `layout.focus-ring.inactive-gradient` (gradient; default: ``)
- **Urgent gradient** — `layout.focus-ring.urgent-gradient` (gradient; default: ``)

### Border

- **Enable border** — `layout.border.enabled` (bool; default: `False`)
- **Width** — `layout.border.width` (float; default: `4.0`)
- **Active color** — `layout.border.active-color` (color; default: `#ffc87f`)
- **Inactive color** — `layout.border.inactive-color` (color; default: `#505050`)
- **Urgent color** — `layout.border.urgent-color` (color; default: `#9b0000`)
- **Active gradient** — `layout.border.active-gradient` (gradient; default: ``)
- **Inactive gradient** — `layout.border.inactive-gradient` (gradient; default: ``)
- **Urgent gradient** — `layout.border.urgent-gradient` (gradient; default: ``)

### Shadow

- **Enable shadow** — `layout.shadow.enabled` (bool; default: `False`)
- **Draw behind window** — `layout.shadow.draw-behind-window` (bool; default: `False`)
- **Softness** — `layout.shadow.softness` (float; default: `30.0`)
- **Spread** — `layout.shadow.spread` (float; default: `5.0`)
- **Offset X** — `layout.shadow.offset.x` (float; default: `0.0`)
- **Offset Y** — `layout.shadow.offset.y` (float; default: `5.0`)
- **Color** — `layout.shadow.color` (color; default: `#0007`)
- **Inactive color** — `layout.shadow.inactive-color` (optional_color; default: `None`)

### Tab indicator

- **Enable tab indicator** — `layout.tab-indicator.enabled` (bool; default: `True`)
- **Hide when single tab** — `layout.tab-indicator.hide-when-single-tab` (bool; default: `False`)
- **Place within column** — `layout.tab-indicator.place-within-column` (bool; default: `False`)
- **Gap** — `layout.tab-indicator.gap` (float; default: `5.0`)
- **Width** — `layout.tab-indicator.width` (float; default: `4.0`)
- **Length (total proportion)** — `layout.tab-indicator.length.total-proportion` (float; default: `0.5`)
- **Position** — `layout.tab-indicator.position` (enum — choices: `left`, `right`, `top`, `bottom`; default: `left`)
- **Gaps between tabs** — `layout.tab-indicator.gaps-between-tabs` (float; default: `0.0`)
- **Corner radius** — `layout.tab-indicator.corner-radius` (float; default: `0.0`)
- **Active color** — `layout.tab-indicator.active-color` (optional_color; default: `None`)
- **Inactive color** — `layout.tab-indicator.inactive-color` (optional_color; default: `None`)
- **Urgent color** — `layout.tab-indicator.urgent-color` (optional_color; default: `None`)
- **Active gradient** — `layout.tab-indicator.active-gradient` (gradient; default: ``)
- **Inactive gradient** — `layout.tab-indicator.inactive-gradient` (gradient; default: ``)
- **Urgent gradient** — `layout.tab-indicator.urgent-gradient` (gradient; default: ``)

### Insert hint

- **Enable insert hint** — `layout.insert-hint.enabled` (bool; default: `True`)
- **Color** — `layout.insert-hint.color` (color; default: `#7fc8ff80`)
- **Gradient** — `layout.insert-hint.gradient` (gradient; default: ``)

### Blur

- **Enable blur** — `blur.enabled` (bool; default: `True`)
- **Passes** — `blur.passes` (int; default: `3`)
- **Offset** — `blur.offset` (float; default: `3.0`)
- **Noise** — `blur.noise` (float; default: `0.02`)
- **Saturation** — `blur.saturation` (float; default: `1.5`)

### Overview

- **Zoom** — `overview.zoom` (float; default: `0.5`)
- **Backdrop color** — `overview.backdrop-color` (color; default: `#262626`)
- **Workspace shadow** — `overview.workspace-shadow.enabled` (bool; default: `True`)
- **Shadow offset X** — `overview.workspace-shadow.offset.x` (float; default: `0.0`)
- **Shadow offset Y** — `overview.workspace-shadow.offset.y` (float; default: `10.0`)
- **Shadow softness** — `overview.workspace-shadow.softness` (float; default: `40.0`)
- **Shadow spread** — `overview.workspace-shadow.spread` (float; default: `10.0`)
- **Shadow color** — `overview.workspace-shadow.color` (color; default: `#00000080`)

## Gestures


### Drag-and-drop edge scroll

- **Trigger width** — `gestures.dnd-edge-view-scroll.trigger-width` (float; default: `30.0`)
- **Delay** — `gestures.dnd-edge-view-scroll.delay-ms` (int; default: `100`)
- **Max speed** — `gestures.dnd-edge-view-scroll.max-speed` (float; default: `1500.0`)

### Drag-and-drop edge workspace switch

- **Trigger height** — `gestures.dnd-edge-workspace-switch.trigger-height` (float; default: `50.0`)
- **Delay** — `gestures.dnd-edge-workspace-switch.delay-ms` (int; default: `100`)
- **Max speed** — `gestures.dnd-edge-workspace-switch.max-speed` (float; default: `1500.0`)

### Hot corners

- **Disable hot corners** — `gestures.hot-corners.off` (bool; default: `False`)
- **Top left** — `gestures.hot-corners.top-left` (bool; default: `True` — Niri enables it when no corner is configured)
- **Top right** — `gestures.hot-corners.top-right` (bool; default: `False`)
- **Bottom left** — `gestures.hot-corners.bottom-left` (bool; default: `False`)
- **Bottom right** — `gestures.hot-corners.bottom-right` (bool; default: `False`)

### Recent windows (MRU)

- **Enable recent windows** — `recent-windows.enabled` (bool; default: `True`)
- **Debounce** — `recent-windows.debounce-ms` (int; default: `750`)
- **Open delay** — `recent-windows.open-delay-ms` (int; default: `150`)
- **Highlight active color** — `recent-windows.highlight.active-color` (color; default: `#999999`)
- **Highlight urgent color** — `recent-windows.highlight.urgent-color` (color; default: `#ff9999`)
- **Highlight padding** — `recent-windows.highlight.padding` (float; default: `30.0`)
- **Highlight corner radius** — `recent-windows.highlight.corner-radius` (float; default: `0.0`)
- **Preview max height** — `recent-windows.previews.max-height` (float; default: `480.0`)
- **Preview max scale** — `recent-windows.previews.max-scale` (float; default: `0.5`)

## Animations


### Animations

- **Enable animations** — `animations.enabled` (bool; default: `True`)
- **Slowdown** — `animations.slowdown` (float; default: `1.0`)

### Per-animation KDL

- **workspace-switch** — `animations.workspace-switch` (kdl_children; default: ``)
- **window-open** — `animations.window-open` (kdl_children; default: ``)
- **window-close** — `animations.window-close` (kdl_children; default: ``)
- **horizontal-view-movement** — `animations.horizontal-view-movement` (kdl_children; default: ``)
- **window-movement** — `animations.window-movement` (kdl_children; default: ``)
- **window-resize** — `animations.window-resize` (kdl_children; default: ``)
- **config-notification-open-close** — `animations.config-notification-open-close` (kdl_children; default: ``)
- **exit-confirmation-open-close** — `animations.exit-confirmation-open-close` (kdl_children; default: ``)
- **screenshot-ui-open** — `animations.screenshot-ui-open` (kdl_children; default: ``)
- **overview-open-close** — `animations.overview-open-close` (kdl_children; default: ``)
- **recent-windows-close** — `animations.recent-windows-close` (kdl_children; default: ``)

## System


### Environment

- **Environment variables** — `environment` (map; default: `{}`)

### Debug

- **Preview render** — `debug.preview-render` (optional_enum — choices: `screencast`, `screen-capture`; default: ``)
- **Dbus interfaces in non session instances** — `debug.dbus-interfaces-in-non-session-instances` (bool; default: `False`)
- **Wait for frame completion before queueing** — `debug.wait-for-frame-completion-before-queueing` (bool; default: `False`)
- **Enable overlay planes** — `debug.enable-overlay-planes` (bool; default: `False`)
- **Disable cursor plane** — `debug.disable-cursor-plane` (bool; default: `False`)
- **Disable direct scanout** — `debug.disable-direct-scanout` (bool; default: `False`)
- **Keep max bpc unchanged** — `debug.keep-max-bpc-unchanged` (bool; default: `False`)
- **Restrict primary scanout to matching format** — `debug.restrict-primary-scanout-to-matching-format` (bool; default: `False`)
- **Force disable connectors on resume** — `debug.force-disable-connectors-on-resume` (bool; default: `False`)
- **Force pipewire invalid modifier** — `debug.force-pipewire-invalid-modifier` (bool; default: `False`)
- **Emulate zero presentation time** — `debug.emulate-zero-presentation-time` (bool; default: `False`)
- **Disable resize throttling** — `debug.disable-resize-throttling` (bool; default: `False`)
- **Disable transactions** — `debug.disable-transactions` (bool; default: `False`)
- **Keep laptop panel on when lid is closed** — `debug.keep-laptop-panel-on-when-lid-is-closed` (bool; default: `False`)
- **Disable monitor names** — `debug.disable-monitor-names` (bool; default: `False`)
- **Strict new window focus policy** — `debug.strict-new-window-focus-policy` (bool; default: `False`)
- **Honor xdg activation with invalid serial** — `debug.honor-xdg-activation-with-invalid-serial` (bool; default: `False`)
- **Deactivate unfocused windows** — `debug.deactivate-unfocused-windows` (bool; default: `False`)
- **Skip cursor only updates during vrr** — `debug.skip-cursor-only-updates-during-vrr` (bool; default: `False`)
- **Render DRM device** — `debug.render-drm-device` (optional_string; default: `None`)
- **Ignored DRM devices** — `debug.ignore-drm-device` (string_list; default: `[]`)
