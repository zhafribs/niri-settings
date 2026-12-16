#!/usr/bin/env bash
# Build niri-settings and install it into the user's Nix profile.
set -euo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

PROFILE_ARGS=()
if [[ -n "${NIRI_SETTINGS_PROFILE:-}" ]]; then
  PROFILE_ARGS=(--profile "$NIRI_SETTINGS_PROFILE")
fi

if git -C "$ROOT" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
  git -C "$ROOT" add -A
fi

echo "==> building niri-settings"
nix build --print-build-logs "path:$ROOT#niri-settings" "$@"

echo "==> installing into the Nix profile"
if nix profile list "${PROFILE_ARGS[@]}" 2>/dev/null | grep -q 'niri-settings'; then
  nix profile remove "${PROFILE_ARGS[@]}" niri-settings
fi
if nix profile add --help >/dev/null 2>&1; then
  nix profile add "${PROFILE_ARGS[@]}" "path:$ROOT#niri-settings"
else
  nix profile install "${PROFILE_ARGS[@]}" "path:$ROOT#niri-settings"
fi

echo
echo "Installed. Run: niri-settings"
