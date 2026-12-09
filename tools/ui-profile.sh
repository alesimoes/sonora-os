#!/usr/bin/env bash
# Profile the Qt interface's render cost on the synthetic session (plan
# ui.render_performance, P2). Reports numbers; it is not a CI gate.
#
#   tools/ui-profile.sh [options] SCENARIO...
#
# SCENARIO is one of idle, play-edit, play-mix, drag, scroll, zoom, or `all`.
# Each runs `sonora-ui --synthetic-session N --profile SCENARIO --measure S`
# on a 1920x1080 screen with QSG_RENDER_TIMING=1 and prints, per scenario,
# frame-to-frame and render ms (p50 / p99), the frames rendered in the
# interval (idle acceptance: 5 or fewer in 20 s) and process CPU as a
# percentage of one core, plus the scene-item rebuild counts.
#
#   --seconds S      measured interval, default 20
#   --tracks N       synthetic session size, default 40
#   --out DIR        CSV, raw output and perf data go here
#                    (default $TMPDIR/sonora-ui-profile)
#   --build          build sonora-ui first (container mode only), queued
#                    behind the machine's build lock
#   --native BIN     run BIN on the current display instead of the
#                    container: the way to measure a GPU. The container
#                    renders with llvmpipe, a CPU rasteriser, and its
#                    numbers are reported apart, never as the target.
#   --perf           with --native: `perf record -g` each scenario
#   --summary        only print the table from the CSVs already in --out
#                    (what to run after build-wait.sh reported a queued run)
#   --dry-run        print what would run and stop
#
# Everything is synthetic audio and data; nothing is written outside --out.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE=sonora-ui:trixie
ALL=(idle play-edit play-mix drag scroll zoom)

SECONDS_EACH=20
TRACKS=40
OUT="${TMPDIR:-/tmp}/sonora-ui-profile"
BUILD=0
NATIVE=""
PERF=0
DRY=0
SUMMARY=0
SCENARIOS=()

usage() { awk 'NR > 1 && !/^#/ { exit } NR > 1 { sub(/^# ?/, ""); print }' "${BASH_SOURCE[0]}"; }

while [[ $# -gt 0 ]]; do
  case "$1" in
    --seconds) SECONDS_EACH="${2:?--seconds needs a number}"; shift 2 ;;
    --tracks) TRACKS="${2:?--tracks needs a number}"; shift 2 ;;
    --out) OUT="${2:?--out needs a folder}"; shift 2 ;;
    --build) BUILD=1; shift ;;
    --native) NATIVE="${2:?--native needs the sonora-ui path}"; shift 2 ;;
    --perf) PERF=1; shift ;;
    --dry-run) DRY=1; shift ;;
    --summary) SUMMARY=1; shift ;;
    -h | --help) usage; exit 0 ;;
    all) SCENARIOS+=("${ALL[@]}"); shift ;;
    idle | play-edit | play-mix | drag | scroll | zoom) SCENARIOS+=("$1"); shift ;;
    *) echo "error: unknown argument $1 (see --help)" >&2; exit 2 ;;
  esac
done
[[ ${#SCENARIOS[@]} -gt 0 ]] || { echo "error: name a scenario or all (see --help)" >&2; exit 2; }
[[ "$SECONDS_EACH" =~ ^[0-9]+$ && "$TRACKS" =~ ^[0-9]+$ ]] || { echo "error: --seconds and --tracks are whole numbers" >&2; exit 2; }
if [[ $PERF == 1 && -z "$NATIVE" ]]; then echo "error: --perf needs --native" >&2; exit 2; fi

# The sonora-ui arguments of one scenario; the CSV path differs per mode.
ui_args() {  # scenario csv
  printf '%s\n' --synthetic-session "$TRACKS" --profile "$1" --meter-hz 60 \
    --measure "$SECONDS_EACH" --measure-label "$1" --measure-csv "$2"
}

run_native() {  # scenario
  local s="$1" csv="$OUT/$1.csv"
  local -a args cmd=()
  mapfile -t args < <(ui_args "$s" "$csv")
  if [[ $PERF == 1 ]]; then cmd+=(perf record -g -o "$OUT/$s.perf.data" --); fi
  cmd+=("$NATIVE" "${args[@]}")
  if [[ $DRY == 1 ]]; then
    echo "QSG_RENDER_TIMING=1 ${cmd[*]}"
    return 0
  fi
  QSG_RENDER_TIMING=1 "${cmd[@]}" >"$OUT/$s.out" 2>"$OUT/$s.err"
}

run_container() {  # scenario
  local s="$1"
  local -a args
  mapfile -t args < <(ui_args "$s" "/out/$s.csv")
  local -a as_caller=()
  if [[ "$(uname -s)" == Linux ]]; then as_caller=(--user "$(id -u):$(id -g)" -e HOME=/tmp); fi
  # Xvfb inside the container, as the entrypoint's --measure does; killed
  # with the shell that started it when the container exits.
  local inner='Xvfb :99 -screen 0 1920x1080x24 -nolisten tcp >/dev/null 2>&1 &
sleep 1
DISPLAY=:99 QT_QPA_PLATFORM=xcb QSG_RENDER_TIMING=1 "$@"'
  local -a cmd=(docker run --rm "${as_caller[@]}" -e LANG=C.UTF-8 -v "$ROOT:/src" -v "$OUT:/out" -w /src
    --entrypoint sh "$IMAGE" -c "$inner" sh build-ui-container/sonora-ui "${args[@]}")
  if [[ $DRY == 1 ]]; then
    echo "${cmd[*]}"
    return 0
  fi
  local rc=0
  "$ROOT/tools/build-slot.sh" "${cmd[@]}" >"$OUT/$s.out" 2>"$OUT/$s.err" || rc=$?
  # 75: the machine lock was busy under a tool call and the run was queued
  # detached; its output is in the job log, the CSV appears when it ends.
  if [[ $rc == 75 ]]; then
    echo "queued: $(grep -h 'collect the result' "$OUT/$s.out" "$OUT/$s.err" | head -1)" >&2
    echo "then: tools/ui-profile.sh --summary --out $OUT $s" >&2
    exit 75
  fi
  return "$rc"
}

build_container() {
  local -a as_caller=()
  if [[ "$(uname -s)" == Linux ]]; then as_caller=(--user "$(id -u):$(id -g)" -e HOME=/tmp); fi
  # shellcheck disable=SC2016 # expands inside the container, not here
  local inner='cmake -S . -B build-ui-container -DCMAKE_BUILD_TYPE=Release && cmake --build build-ui-container -j"$(nproc)" --target sonora-ui'
  local -a cmd=(docker run --rm "${as_caller[@]}" -e LANG=C.UTF-8 -v "$ROOT:/src" -w /src
    --entrypoint sh "$IMAGE" -c "$inner")
  if [[ $DRY == 1 ]]; then
    echo "${cmd[*]}"
    return 0
  fi
  "$ROOT/tools/build-slot.sh" "${cmd[@]}"
}

# One CSV scalar or percentile cell. Percentile rows: metric,n,p50,p99,max;
# scalar rows: name,value.
cell() {  # csv key column(2-based; 2 for scalars)
  awk -F, -v k="$2" -v c="$3" '$1 == k { print $c; exit }' "$1"
}

summarise() {  # scenario
  local csv="$OUT/$1.csv"
  if [[ ! -s "$csv" ]]; then
    printf '%-10s no CSV: see %s/%s.err\n' "$1" "$OUT" "$1"
    return 0
  fi
  printf '%-10s frame %7s / %7s ms (p50/p99)   render %7s / %7s ms   frames %5s in %ss   CPU %5s %%   rebuilds content %s overlay %s\n' \
    "$1" "$(cell "$csv" frame_interval 3)" "$(cell "$csv" frame_interval 4)" \
    "$(cell "$csv" render 3)" "$(cell "$csv" render 4)" \
    "$(cell "$csv" frames 2)" "$SECONDS_EACH" "$(cell "$csv" cpu_pct_one_core 2)" \
    "$(cell "$csv" content_rebuilds 2)" "$(cell "$csv" overlay_rebuilds 2)"
}

if [[ $DRY == 0 ]]; then mkdir -p "$OUT"; fi
if [[ $SUMMARY == 1 ]]; then
  for s in "${SCENARIOS[@]}"; do summarise "$s"; done
  exit 0
fi
if [[ $BUILD == 1 ]]; then
  if [[ -n "$NATIVE" ]]; then echo "error: --build builds the container binary; drop --native" >&2; exit 2; fi
  build_container
fi
if [[ -z "$NATIVE" && $DRY == 0 && ! -x "$ROOT/build-ui-container/sonora-ui" ]]; then
  echo "error: build-ui-container/sonora-ui is missing; run with --build (or tools/build-ui.sh --stage)" >&2
  exit 1
fi

if [[ -n "$NATIVE" ]]; then
  echo "mode: native ($NATIVE) on DISPLAY=${DISPLAY:-} WAYLAND_DISPLAY=${WAYLAND_DISPLAY:-}; GPU time is not measured, only CPU-side sync/render"
else
  echo "mode: container, llvmpipe (CPU rasteriser): not the target; report apart from GPU runs"
fi
echo "session: synthetic, $TRACKS tracks; interval $SECONDS_EACH s; out $OUT"
for s in "${SCENARIOS[@]}"; do
  if [[ -n "$NATIVE" ]]; then run_native "$s"; else run_container "$s"; fi
  if [[ $DRY == 0 ]]; then summarise "$s"; fi
done
