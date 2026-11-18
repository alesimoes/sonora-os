#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Source me (tools/micro-build.sh). micro_docker_setup makes sure the
# sonora-$IMAGE image is there, prepares the build and ccache volumes, and
# sets RUN to the `docker run` of tools/micro-build-entrypoint.sh. Uses the
# caller's ROOT, OUT, IMAGE, JOBS, PLAN_ONLY, host_path and phase.
micro_docker_setup() {
  command -v docker >/dev/null || { echo "error: docker is required (SONORA_BUILD_MODE=docker)." >&2; exit 1; }
  docker image inspect "sonora-$IMAGE:trixie" >/dev/null 2>&1 || {
    # On GitHub the image comes from GHCR (the sonora-image action, which
    # builds only when the change edits the image's inputs); building it here
    # would put minutes of apt into every PR.
    if [[ -n "${GITHUB_ACTIONS:-}" ]]; then
      echo "error: sonora-$IMAGE:trixie is not loaded; the job must pull it with ./.github/actions/sonora-image" >&2
      exit 1
    fi
    if [[ "$IMAGE" == ui ]]; then
      local ctx
      ctx="$(mktemp -d)"; mkdir -p "$ctx/audio-stack"
      cp tools/Dockerfile.ui "$ctx/Dockerfile"; cp audio-stack/pipewire-sonora.conf "$ctx/audio-stack/"
      docker build -q -t sonora-ui:trixie --label org.sonora=1 "$(host_path "$ctx")" >/dev/null || exit 1
      rm -rf "$ctx"
    elif [[ "$IMAGE" == plugins ]]; then
      docker build -q -t sonora-plugins:trixie --label org.sonora=1 \
        -f "$(host_path "$ROOT/tools")/Dockerfile.plugins" "$(host_path "$ROOT/tools")" >/dev/null || exit 1
    else
      docker build -q -t sonora-build:trixie --label org.sonora=1 \
        -f "$(host_path "$ROOT/tools")/Dockerfile.build" "$(host_path "$ROOT/tools")" >/dev/null || exit 1
    fi
  }
  phase image
  local id
  id="$(printf %s "${ROOT##*/}" | tr -c 'A-Za-z0-9_.-' '_')"
  # Off Linux the tree lives on a volume per checkout (NTFS bind mounts are
  # slow); one directory per image, as the Qt one differs. The ccache is the
  # volume every worktree shares, or SONORA_CCACHE_DIR (a host directory the
  # GitHub job restores from its cache).
  local vol=() as_caller=() ccache=()
  if [[ "$(uname -s)" != Linux ]]; then
    vol=(-v "sonora-build-$id:/build" -e "SONORA_BUILD_DIR=/build/micro-$IMAGE")
    own_volume "sonora-build-$id:/build" 1000:1000
  else
    vol=(-e "SONORA_BUILD_DIR=build-micro-$IMAGE")
    as_caller=(--user "$(id -u):$(id -g)" -e HOME=/tmp)
  fi
  if [[ -n "${SONORA_CCACHE_DIR:-}" ]]; then
    mkdir -p "$SONORA_CCACHE_DIR"
    ccache=(-v "$(host_path "$SONORA_CCACHE_DIR"):/ccache")
  elif [[ "$(uname -s)" == Linux ]]; then
    # A host directory, not a named volume: a fresh volume is root's, and the
    # container runs as the caller (ccache: Permission denied broke the RTSan
    # job's configure on PRs #478 and #479, 2026-11-07).
    SONORA_CCACHE_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/sonora-ccache"
    mkdir -p "$SONORA_CCACHE_DIR"
    ccache=(-v "$SONORA_CCACHE_DIR:/ccache")
  else
    ccache=(-v sonora-ccache:/ccache)
    # The shared volume is root-owned when another script (build-engine.sh,
    # as root) created it; the container's user (the caller on Linux, uid 1000
    # off Linux) then gets "ccache: Permission denied" on every compile, which
    # CMake's Threads try_compile reports as "Could NOT find Threads"
    # (sonora-ui, 2026-11-07). Hand it to that user, whichever way it was made.
    local owner="1000:1000"
    if ((${#as_caller[@]})); then owner="$(id -u):$(id -g)"; fi
    own_volume sonora-ccache:/ccache "$owner"
  fi
  # shellcheck disable=SC2034  # RUN and RUN_WHERE are read by tools/micro-build.sh
  # memlock unlimited as build-plugins.sh and build-engine.sh give it: the
  # plugin driver calls mlockall(MCL_FUTURE), and under docker's default
  # 8 MiB limit every allocation past it throws bad_alloc (PR #939, the
  # first plugins-image micro build to reach ctest).
  RUN=(docker run --rm --ulimit memlock=-1:-1 "${as_caller[@]}" -e LANG=C.UTF-8 -e SONORA_JOBS="$JOBS"
    -e SONORA_MICRO_FILES=/src/.micro-build/files -e SONORA_MICRO_PLAN=/src/.micro-build/plan.json
    -e SONORA_MICRO_DIRECT="${SONORA_MICRO_DIRECT:-0}" -e SONORA_MICRO_BUILD_ONLY="${SONORA_MICRO_BUILD_ONLY:-0}"
    -e SONORA_MICRO_PLAN_ONLY="$PLAN_ONLY" -e SONORA_DSP_QUICK=1
    -e CCACHE_DIR=/ccache -e CCACHE_BASEDIR=/src -e CCACHE_MAXSIZE="${CCACHE_MAXSIZE:-10G}" -e CCACHE_COMPRESS=1
    "${vol[@]}" "${ccache[@]}" -v "$(host_path "$ROOT"):/src" -w /src
    "sonora-$IMAGE:trixie" tools/micro-build-entrypoint.sh)
  # shellcheck disable=SC2034
  RUN_WHERE="image sonora-$IMAGE:trixie"
}

# Hands a volume to the container's user: only what someone else owns (a
# root build-engine.sh run), found by a walk that only reads. A recursive
# chown rewrote the metadata of every file of the shared ccache (24k files) on
# every run: 76 s of a cold UI micro build on this host's USB disk, outside
# the lock, beside the build holding it (2026-11-13).
own_volume() {  # VOLUME:MOUNT OWNER
  local mount="${1#*:}" uid="${2%:*}" gid="${2#*:}"
  docker run --rm --user 0 -v "$1" --entrypoint find "sonora-$IMAGE:trixie" \
    "$mount" \( ! -user "$uid" -o ! -group "$gid" \) -exec chown "$2" {} + >/dev/null 2>&1 || true
}
