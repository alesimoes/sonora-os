#!/usr/bin/env bash
# Sourced by tools/build-slot.sh and tools/micro-build.sh. Makes every build,
# test or script they run headless: Qt on the offscreen platform and no host
# display, so a test that forgets its own platform cannot open a window on
# the developer's desktop (owner, 2026-11-21).
#
# A script that renders on purpose (tools/build-ui-entrypoint.sh: Xvfb on
# :99, cage) sets DISPLAY / QT_QPA_PLATFORM itself, after this runs.
# Deliberate screenshot runs on the real desktop opt out with
# SONORA_ALLOW_REAL_DISPLAY=1.
sonora_headless_env() {
  [[ "${SONORA_ALLOW_REAL_DISPLAY:-0}" != 1 ]] || return 0
  export QT_QPA_PLATFORM=offscreen
  unset DISPLAY WAYLAND_DISPLAY
}
