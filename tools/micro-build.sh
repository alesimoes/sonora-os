#!/usr/bin/env bash
# The micro build (ADR-0061): compile what the change touches, test what
# runs it, nothing else. The per-PR gate on GitHub's runners (ci.yml "Micro
# build"); the same run on a developer's machine, through the lock.
#
#   tools/micro-build.sh [--base REF] [--image build|ui|plugins] [--rtsan|--no-rtsan]
#                        [--dry-run] [--files-from F]
#
# The changed paths are the diff from the merge base with REF (default
# origin/main); --files-from reads them from a file instead. In the image
# (sonora-build, or sonora-ui when ui/ is touched, so Qt is there) the tree
# is configured once, tools/micro_targets.py maps the paths to targets and
# tests, and only those are built and run (tools/micro-build-entrypoint.sh).
# A change in the real-time call graph (engine/, drivers/, common/ but dsp,
# plugins/native, plugins/client) then runs the same targets' tests under
# RealtimeSanitizer (tools/build-rtsan.sh, affected targets only); --rtsan
# forces that stage, --no-rtsan skips it. Each stage takes the machine lock
# (tools/build-slot.sh) for itself. The plan is kept in .micro-build/.
# On a Linux host without Docker (or SONORA_BUILD_MODE=native) the same
# entrypoint runs on the host itself, tree build-micro-native
# (tools/lib/build-mode.sh, tools/lib/micro-native.sh); GitHub runs the image.
# Exit: 0 passed, 1 failed, 2 usage; 75 queued detached because the lock was
# busy under an agent's tool call (collect with tools/build-wait.sh).
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=tools/lib/python.sh
. "$ROOT/tools/lib/python.sh"
# shellcheck source=tools/lib/build-mode.sh
. "$ROOT/tools/lib/build-mode.sh"
# shellcheck source=tools/lib/micro-docker.sh
. "$ROOT/tools/lib/micro-docker.sh"
# shellcheck source=tools/lib/micro-native.sh
. "$ROOT/tools/lib/micro-native.sh"
# shellcheck source=tools/lib/headless-env.sh
. "$ROOT/tools/lib/headless-env.sh"
# Native mode runs the tests on the host: no windows (SONORA_ALLOW_REAL_DISPLAY=1 opts out).
sonora_headless_env
cd "$ROOT" || exit 2
BASE=origin/main IMAGE="" DRY=0 RTSAN=auto FILES_FROM="" PLAN_ONLY=0
while (($#)); do
  case "$1" in
    --base) BASE="$2"; shift ;;
    --image) IMAGE="$2"; shift ;;
    --rtsan) RTSAN=1 ;;
    --no-rtsan) RTSAN=0 ;;
    # ci.yml's RTSan job: stage 1 only writes the plan (configure, no
    # build), stage 2 runs; the "Micro build" job did the Release build.
    --rtsan-only) RTSAN=1 PLAN_ONLY=1 ;;
    --dry-run) DRY=1 ;;
    --files-from) FILES_FROM="$2"; shift ;;
    *) echo "usage: $0 [--base REF] [--image build|ui|plugins] [--rtsan|--no-rtsan|--rtsan-only] [--dry-run] [--files-from F]" >&2; exit 2 ;;
  esac
  shift
done
OUT="$ROOT/.micro-build"
mkdir -p "$OUT"

host_path() {
  if [[ "$(uname -s)" == MINGW* || "$(uname -s)" == MSYS* ]]; then
    (cd "$1" && pwd -W)
  else
    printf '%s' "$1"
  fi
}
[[ "$(uname -s)" != MINGW* && "$(uname -s)" != MSYS* ]] || export MSYS2_ARG_CONV_EXCL='*'

# --- the changed paths ------------------------------------------------------------
if [[ -n "$FILES_FROM" ]]; then
  grep -v '^$' "$FILES_FROM" >"$OUT/files" || true
else
  mb="$(git merge-base "$BASE" HEAD)" || { echo "error: no merge base with $BASE" >&2; exit 2; }
  git diff --no-renames --name-only "$mb" HEAD >"$OUT/files"
fi
if [[ ! -s "$OUT/files" ]]; then
  echo "micro-build: no changed files; nothing to build"
  exit 0
fi

# Which image, and whether the real-time stage applies. The table of RT
# paths is ci.yml's `rt` output: engine, drivers, common
# but dsp, the native processors and the plugin client.
ui=0 rt=0 build=0 host=0
while IFS= read -r f; do
  case "$f" in
    ui/*|keymaps/*) ui=1 build=1 ;;
    engine/*|drivers/*|plugins/client/*|plugins/native/*|plugins/sdk/*) rt=1 build=1 ;;
    common/dsp/*) build=1 ;;
    common/*|contracts/*) rt=1 build=1 ;;
    plugins/host/*) host=1 build=1 ;;
    # assistant/ is a CMake module off the real-time path: built and tested, no RTSan.
    assistant/*) build=1 ;;
    # tools/agent (sonora-agent-tools, the MCP server; ADR-0337): a CMake module
    # added unconditionally by the root CMakeLists, off the real-time path.
    tools/agent/*) build=1 ;;
    # phone/ (sonora-phone, ADR-0361): a helper process off the real-time path;
    # its JACK tap lives in drivers/jack, which the line above marks for RTSan.
    phone/*) build=1 ;;
    plugins/*|interchange/*|CMakeLists.txt|cmake/*|tools/*.cmake) build=1 ;;
    # Script tests only (tools/micro_targets.py SCRIPT_TESTS): configure, run them.
    packaging/linux/*|tools/lib-packaging-fakes.sh|tools/test-install-script.sh|tools/test-launcher-limits.sh|tools/run-sonora.sh) build=1 ;;
    *) ;;
  esac
done <"$OUT/files"
# plugins/host links lilv and tests against real LV2/VST3 plugins: only the
# plugins image has them, so a PR touching it must build there or the host is
# skipped and the gate passes it untested (PR #812). Qt wins when both change.
if [[ -z "$IMAGE" ]]; then
  if [[ $ui == 1 ]]; then IMAGE=ui; elif [[ $host == 1 ]]; then IMAGE=plugins; else IMAGE=build; fi
fi
[[ "$RTSAN" != auto ]] || RTSAN=$rt

echo "micro-build: $(wc -l <"$OUT/files" | tr -d ' ') changed paths, image sonora-$IMAGE, rtsan=$RTSAN"
if ((!build)); then
  echo "micro-build: no path under a CMake module; nothing to build"
  exit 0
fi
((DRY)) && { cat "$OUT/files"; exit 0; }

# Under an agent's tool call a busy lock is not waited for here: the call's
# time limit killed the wait before the build began (2026-11-17). The whole
# micro build, both stages, is queued detached instead; exit 75, collect it
# with tools/build-wait.sh. Past this point every lock call waits (a slot lost
# between the look and the claim waits in the foreground, as before).
handoff_wanted() {
  local h="${SONORA_HEAVY_HANDOFF:-}"
  if [[ -z "$h" ]]; then h=0; [[ -z "${CLAUDECODE:-}" ]] || h=1; fi
  [[ "$h" != 0 && -z "${SONORA_HEAVY_HELD:-}" ]]
}
queue_detached() {
  local args=(--files-from "$OUT/files.queued" --image "$IMAGE") rc=0
  cp "$OUT/files" "$OUT/files.queued"
  if ((PLAN_ONLY)); then args+=(--rtsan-only); elif [[ "$RTSAN" == 1 ]]; then args+=(--rtsan); else args+=(--no-rtsan); fi
  "$ROOT/tools/build-slot.sh" --detach "$ROOT/tools/micro-build.sh" "${args[@]}" || rc=$?
  ((rc == 0)) || exit "$rc"
  echo "micro-build: the heavy lock is busy; queued detached. Exit 75: collect it with tools/build-wait.sh (75 again = call again)."
  exit 75
}
if handoff_wanted && ! "$ROOT/tools/build-slot.sh" --free; then queue_detached; fi
export SONORA_HEAVY_HANDOFF=0

# --- stage 1: build and test the affected targets -------------------------------------
# Each phase's wall time, so a slow run says where its minutes went (the lock
# queue, the image, the volume ownership, the build itself).
phase_t=$SECONDS
phase() { echo "micro-build: phase $1 $((SECONDS - phase_t)) s"; phase_t=$SECONDS; }
JOBS="${SONORA_OWNER_JOBS:-$("$ROOT/tools/build-slot.sh" --jobs)}"
# Docker (the sonora-* images) or straight on this host: tools/lib/build-mode.sh.
MODE="$(build_mode)"
RUN=() RUN_WHERE=""
if [[ "$MODE" == native ]]; then micro_native_setup; else micro_docker_setup; fi
# The table in the job's summary page (changed files, targets, tests, times),
# also when a stage fails.
SUMMARY_TITLE="Build + test"
if [[ "$RTSAN" == 1 && "$PLAN_ONLY" == 1 ]]; then SUMMARY_TITLE="RTSan"; fi
summary() {
  [[ -n "${GITHUB_STEP_SUMMARY:-}" ]] || return 0
  local py
  py="$(find_python)" || return 0
  "$py" "$ROOT/tools/micro_summary.py" "$OUT" "$SUMMARY_TITLE" >>"$GITHUB_STEP_SUMMARY" || true
}
trap summary EXIT
phase volumes
echo "micro-build: $RUN_WHERE, phases: configure, build, test"
start=$SECONDS
rm -f "$OUT/lock-wait"
if ! SONORA_HEAVY_WAIT_FILE="$OUT/lock-wait" "$ROOT/tools/build-slot.sh" "${RUN[@]}"; then
  echo "micro-build: FAIL build ($((SECONDS - start)) s, of which $(cat "$OUT/lock-wait" 2>/dev/null || echo 0) s waiting for the lock)"
  exit 1
fi
lock_wait="$(cat "$OUT/lock-wait" 2>/dev/null || echo 0)"
echo "micro-build: phase lock-queue $lock_wait s"
((PLAN_ONLY)) || echo "micro-build: ok build ($((SECONDS - start)) s, of which $lock_wait s waiting for the lock)"

# --- stage 2: the same targets under RealtimeSanitizer ---------------------------------
if [[ "$RTSAN" == 1 ]]; then
  # A plan that cannot be read is an error: a skipped RTSan must never look like a pass.
  [[ -f "$OUT/plan.json" ]] || { echo "micro-build: FAIL rtsan: no plan at $OUT/plan.json" >&2; exit 1; }
  scope=$(plan_field "$OUT/plan.json" 'd["scope"]') ||
    { echo "micro-build: FAIL rtsan: cannot read the plan scope" >&2; exit 1; }
  if [[ "$scope" == none ]]; then
    echo "micro-build: rtsan skipped (nothing built)"
  else
    targets=$(plan_field "$OUT/plan.json" '" ".join(d["targets"])') || exit 1
    # The PR gate leaves out the proof-of-concept checks by label, in this
    # stage as in the Build+test one (micro-build-entrypoint.sh GATE_LE; ADR-0353
    # amendment): they still build, and the nightly's full run reports them.
    args=(-LE '^poc$')
    if [[ "$scope" != all ]]; then
      export SONORA_RTSAN_TARGETS="$targets"
      # The plan's tests by name, run in chunks (tools/lib/ctest-names.sh):
      # one -R of them all did not compile and RTSan ran nothing. The path
      # is relative to the checkout, which the container mounts at /src.
      plan_field "$OUT/plan.json" '"\n".join(d.get("tests") or [])' >"$OUT/rtsan-names.txt" || exit 1
      export SONORA_RTSAN_TESTS=.micro-build/rtsan-names.txt
    fi
    echo "micro-build: rtsan: building and running the tests of: $targets"
    start=$SECONDS
    # The RTSan image has no stock LV2 bundles; a root build file change runs every
    # test there (plugins/host/CMakeLists.txt: optional in the PR micro build only).
    # In this run's mode: a host that has clang-22 does not have the image's plugins.
    if ! SONORA_BUILD_MODE="$MODE" SONORA_STOCK_OPTIONAL=1 SONORA_RTSAN_LIVE=0 "$ROOT/tools/build-rtsan.sh" "${args[@]}"; then
      echo "micro-build: FAIL rtsan ($((SECONDS - start)) s)"
      exit 1
    fi
    echo "micro-build: ok rtsan ($((SECONDS - start)) s)"
  fi
fi
echo "micro-build: all passed"
