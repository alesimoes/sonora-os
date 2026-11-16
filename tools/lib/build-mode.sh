#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Source me. build_mode prints where heavy builds run: "docker" (the
# sonora-* images) or "native" (cmake/ninja/ctest on the host). Same rule as
# tools/harness/build_mode.py: SONORA_BUILD_MODE=native|docker forces it;
# otherwise docker on Windows shells and on GitHub's runners, and on Linux
# only when the docker CLI is installed.
build_mode() {
  case "${SONORA_BUILD_MODE:-auto}" in
    native | docker) echo "$SONORA_BUILD_MODE"; return 0 ;;
  esac
  case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*) echo docker; return 0 ;;
  esac
  if [[ -n "${GITHUB_ACTIONS:-}" ]] || command -v docker >/dev/null 2>&1; then
    echo docker
  else
    echo native
  fi
}
