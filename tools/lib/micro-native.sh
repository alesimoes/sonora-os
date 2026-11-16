#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Source me (tools/micro-build.sh). micro_native_setup sets RUN to
# tools/micro-build-entrypoint.sh run straight on this host (no container):
# the same configure, plan, build and ctest steps as the image, in one build
# tree per checkout (build-micro-native, incremental) and the host's ccache.
# The host must carry what the images carry (cmake, ctest, python3; Qt for
# ui/, lilv and the stock LV2 bundles for plugins/host): a missing one fails
# the configure or a test, it is never skipped. Uses the caller's ROOT, OUT,
# JOBS and PLAN_ONLY.
micro_native_setup() {
  local tool
  for tool in cmake ctest python3; do
    command -v "$tool" >/dev/null || {
      echo "error: $tool is required for a native micro build (SONORA_BUILD_MODE=native)." >&2
      exit 1
    }
  done
  local cache="${SONORA_CCACHE_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/sonora-ccache}"
  mkdir -p "$cache"
  # SONORA_MICRO_ENTRYPOINT is for tools/test-micro-build-native.sh only.
  # shellcheck disable=SC2034  # RUN and RUN_WHERE are read by tools/micro-build.sh
  RUN=(env LANG=C.UTF-8 SONORA_JOBS="$JOBS"
    SONORA_MICRO_FILES="$OUT/files" SONORA_MICRO_PLAN="$OUT/plan.json"
    SONORA_MICRO_DIRECT="${SONORA_MICRO_DIRECT:-0}" SONORA_MICRO_BUILD_ONLY="${SONORA_MICRO_BUILD_ONLY:-0}"
    SONORA_MICRO_PLAN_ONLY="$PLAN_ONLY" SONORA_DSP_QUICK=1
    SONORA_BUILD_DIR=build-micro-native
    CCACHE_DIR="$cache" CCACHE_BASEDIR="$ROOT" CCACHE_MAXSIZE="${CCACHE_MAXSIZE:-10G}" CCACHE_COMPRESS=1
    "${SONORA_MICRO_ENTRYPOINT:-$ROOT/tools/micro-build-entrypoint.sh}")
  # shellcheck disable=SC2034
  RUN_WHERE="this host (native, build-micro-native)"
}
