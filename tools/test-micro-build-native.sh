#!/usr/bin/env bash
# Stub run of tools/micro-build.sh's native mode (no container, no real
# build): the entrypoint is replaced by a stub that records its environment,
# the heavy lock lives in a temporary directory. Checks that the native run
# goes through the lock, gets the per-checkout build tree and the plan paths,
# and that a failing entrypoint fails the micro build. Also checks
# tools/lib/build-mode.sh's choice.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
export SONORA_HEAVY_HANDOFF=0   # foreground runs, also under an agent's tool call
fail=0
check() { if (($1 == 0)); then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi; }  # RC NAME

# --- build_mode ------------------------------------------------------------------
# shellcheck source=tools/lib/build-mode.sh
. "$ROOT/tools/lib/build-mode.sh"
mkdir -p "$tmp/withdocker" "$tmp/nodocker"
printf '#!/bin/sh\nexit 0\n' >"$tmp/withdocker/docker"; chmod +x "$tmp/withdocker/docker"
base_path="/usr/bin:/bin"
mode_on_path() { PATH="$1" build_mode; }  # PATH-dependent choice, PATH restored after
r=0; { [[ "$(SONORA_BUILD_MODE=native build_mode)" == native ]]; } || r=1; check $r "forced native"
r=0; { [[ "$(SONORA_BUILD_MODE=docker build_mode)" == docker ]]; } || r=1; check $r "forced docker"
r=0; { [[ -x /usr/bin/docker || -x /bin/docker ]] || [[ "$(unset GITHUB_ACTIONS SONORA_BUILD_MODE; mode_on_path "$tmp/nodocker:$base_path")" == native ]]; } || r=1; check $r "linux, no docker CLI -> native"
r=0; { [[ "$(unset GITHUB_ACTIONS SONORA_BUILD_MODE; mode_on_path "$tmp/withdocker:$base_path")" == docker ]]; } || r=1; check $r "docker CLI on PATH -> docker"
r=0; { [[ "$(unset SONORA_BUILD_MODE; export GITHUB_ACTIONS=true; mode_on_path "$tmp/nodocker:$base_path")" == docker ]]; } || r=1; check $r "GitHub runner -> docker"

# --- native micro build, stub entrypoint ----------------------------------------------
cat >"$tmp/entry.sh" <<'EOF'
#!/usr/bin/env bash
env | grep -E '^(SONORA_|CCACHE_)' | sort >"$STUB_OUT"
pwd >>"$STUB_OUT"
exit "${STUB_RC:-0}"
EOF
chmod +x "$tmp/entry.sh"
printf 'engine/src/session.cpp\n' >"$tmp/files"
run() {
  SONORA_BUILD_MODE=native SONORA_HEAVY_DIR="$tmp/lock" SONORA_MICRO_ENTRYPOINT="$tmp/entry.sh" \
    SONORA_CCACHE_DIR="$tmp/ccache" STUB_OUT="$tmp/env" GITHUB_STEP_SUMMARY="" \
    "$ROOT/tools/micro-build.sh" --files-from "$tmp/files" --no-rtsan >"$tmp/log" 2>&1
}
run; rc=$?
r=0; { ((rc == 0)); } || r=1; check $r "native run passes"
r=0; { grep -q "this host (native" "$tmp/log"; } || r=1; check $r "says it runs on the host"
r=0; { grep -q "^SONORA_HEAVY_HELD=" "$tmp/env"; } || r=1; check $r "ran inside the heavy lock"
r=0; { grep -qx "SONORA_BUILD_DIR=build-micro-native" "$tmp/env"; } || r=1; check $r "per-checkout build tree"
r=0; { grep -qx "SONORA_MICRO_FILES=$ROOT/.micro-build/files" "$tmp/env"; } || r=1; check $r "changed paths file"
r=0; { grep -qx "SONORA_MICRO_PLAN=$ROOT/.micro-build/plan.json" "$tmp/env"; } || r=1; check $r "plan path"
r=0; { grep -qx "SONORA_DSP_QUICK=1" "$tmp/env"; } || r=1; check $r "DSP quick as in CI"
r=0; { grep -qx "CCACHE_DIR=$tmp/ccache" "$tmp/env"; } || r=1; check $r "host ccache"
r=0; { tail -1 "$tmp/env" | grep -qx "$ROOT"; } || r=1; check $r "runs from the checkout"
STUB_RC=3 run; rc=$?
r=0; { ((rc == 1)) && grep -q "FAIL build" "$tmp/log"; } || r=1; check $r "a failing entrypoint fails the micro build"
r=0; { held=0; for d in "$tmp/lock"/*; do [[ ! -e "$d" || "${d##*/}" == wait ]] || held=1; done; ((held == 0)); } || r=1; check $r "lock released (no holder left)"

# --- busy lock under a tool call: the whole micro build is queued detached --------------
# Exit 75 at once (a tool time limit used to kill the wait), then build-wait.sh
# returns the micro build's own status once the lock frees.
mkdir -p "$tmp/lock/slot-0"
printf 'pid=%s\nkind=%s\nstart=%s\n' "$$" "$(case "$(uname -s)" in MINGW* | MSYS* | CYGWIN*) echo win ;; *) echo linux ;; esac)" "$(date +%s)" >"$tmp/lock/slot-0/owner"
export SONORA_BUILD_JOBS_DIR="$tmp/jobs" SONORA_HEAVY_POLL=0.2 SONORA_BUILD_WAIT_POLL=0.2
CLAUDECODE=1 SONORA_HEAVY_HANDOFF="" run; rc=$?
r=0; { ((rc == 75)) && grep -q "tools/build-wait.sh" "$tmp/log"; } || r=1; check $r "busy lock under a tool call exits 75 and names build-wait.sh"
r=0; { ! grep -q "phase volumes" "$tmp/log"; } || r=1; check $r "nothing ran in the foreground"
r=0; { tr '\0' ' ' <"$tmp/jobs"/*/cmd | grep -q "micro-build.sh --files-from $ROOT/.micro-build/files.queued"; } || r=1
check $r "the queued job is the whole micro build over the frozen path list"
rm -rf "$tmp/lock/slot-0"
r=0; "$ROOT/tools/build-wait.sh" --max 60 >"$tmp/wait.log" 2>&1 || r=$?
check $r "the queued micro build passes once the lock frees"
r=0; { grep -q "micro-build: all passed" "$tmp/wait.log"; } || r=1; check $r "its log is the micro build's"
SONORA_HEAVY_HANDOFF=1 run; rc=$?
r=0; { ((rc == 0)); } || r=1; check $r "a free lock under a tool call runs in the foreground"
unset SONORA_BUILD_JOBS_DIR

# --- docker mode keeps its container run (Windows and GitHub) -------------------------
mkdir -p "$tmp/fakedocker"
cat >"$tmp/fakedocker/docker" <<EOF
#!/bin/sh
echo "\$*" >>"$tmp/docker.log"
case "\$1" in inspect) echo false ;; esac
exit 0
EOF
chmod +x "$tmp/fakedocker/docker"
SONORA_BUILD_MODE=docker SONORA_HEAVY_DIR="$tmp/lock" SONORA_CCACHE_DIR="$tmp/ccache" \
  PATH="$tmp/fakedocker:$PATH" GITHUB_STEP_SUMMARY="" \
  "$ROOT/tools/micro-build.sh" --files-from "$tmp/files" --no-rtsan >"$tmp/log" 2>&1; rc=$?
r=0; { ((rc == 0)); } || r=1; check $r "docker mode passes against a fake docker"
r=0; { grep -q "^run .*sonora-build:trixie tools/micro-build-entrypoint.sh$" "$tmp/docker.log"; } || r=1
check $r "docker mode runs the entrypoint in the image"

# --- the RTSan stage follows the mode, not what the host happens to have ---------------
# A host with clang-22 used to run the stage natively in docker mode, without
# the image's third-party plugins. Fake toolchain: a native run would call cmake.
for t in clang++-22 pkg-config; do printf '#!/bin/sh\nexit 0\n' >"$tmp/fakedocker/$t"; chmod +x "$tmp/fakedocker/$t"; done
printf '#!/bin/sh\necho "cmake $*" >>"%s"\nexit 1\n' "$tmp/cmake.log" >"$tmp/fakedocker/cmake"; chmod +x "$tmp/fakedocker/cmake"
: >"$tmp/docker.log"
SONORA_BUILD_MODE=docker SONORA_HEAVY_DIR="$tmp/lock" SONORA_RTSAN_IMAGE_BUILT=1 SONORA_RTSAN_LIVE=0 \
  SONORA_RTSAN_TARGETS="t_a t_b" PATH="$tmp/fakedocker:$PATH" \
  "$ROOT/tools/build-rtsan.sh" -R '^x$' >"$tmp/log" 2>&1; rc=$?
r=0; { ((rc == 0)) && [[ ! -e "$tmp/cmake.log" ]]; } || r=1; check $r "rtsan in docker mode does not build on the host"
r=0; { grep -q "^run .*-e SONORA_RTSAN_TARGETS .*sonora-rtsan:trixie bash /src/tools/build-rtsan.sh --native -R \^x\$\$" "$tmp/docker.log"; } || r=1
check $r "rtsan in docker mode runs in the sonora-rtsan image, same tests"
r=0; { grep -q "^run .*-e LANG=C.UTF-8 .*sonora-rtsan:trixie" "$tmp/docker.log"; } || r=1
check $r "the rtsan container has a UTF-8 locale"
# The script's own text: the stage is handed the mode, not left to look at the host.
r=0; { grep -q "SONORA_BUILD_MODE=\"\\\$MODE\" .*build-rtsan.sh" "$ROOT/tools/micro-build.sh"; } || r=1
check $r "the micro build hands its mode to the rtsan stage"
((fail)) && { cat "$tmp/log" >&2; exit 1; }
echo "test-micro-build-native: all passed"
