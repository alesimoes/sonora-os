#!/usr/bin/env bash
# Hardware rerun of the 18 x 4 plugin benchmark (ADR-0218, ADR-0293): the
# bench's real-host paced path, 3 runs, each judged on the whole RESULT line
# and failed at once on the first xrun or overrun read from the hook.
#
#   tools/plugin-bench-hw.sh --buffer N --host H --bundle DIR --chain U1
#        --chain U2 --chain U3 --chain U4 --aligned U5 [--seconds S]
#        [--warmup S] [--runs N] [--out DIR] [--device NAME] [--rate R]
#   tools/plugin-bench-hw.sh --self-test
#
# --device only selects the capture card for the preflight; the bench has no
# card (ADR-0293). On hardware --host, --bundle, four --chain and --aligned
# are required. Run it on the installed system with the RT kernel, never on
# the live stick. Exit status: 0 PASS, 1 FAIL, 2 setup refused (nothing was
# started). --self-test: a stub bench, proves the real CLI, a PASS, a bad
# lag, an injected-xrun FAIL, the refusal and the na column; it skips the
# hardware preflight and says so; it is the only part CI may run.
#
# Test hooks: SONORA_BENCH (bench binary), SONORA_BENCH_ARGS (words replacing
# the bench's host arguments), SONORA_XRUN_CMD (prints the xrun and overrun
# count of the control state as one line "<xruns> <overruns>"; unset means
# the column reads na; a failing or malformed hook fails the run),
# SONORA_CAPTURE_CHANNELS (channel count override).
set -uo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BENCH="${SONORA_BENCH:-sonora-graph-bench}"
BUFFER=""
SECONDS_TOTAL=600
WARMUP=60
RUNS=3
OUT_DIR="$ROOT/brain/research"
DEVICE=""
RATE=48000
TRACKS=18
HOST=""
ALIGNED=""
BUNDLES=()
CHAINS=()
SELF_TEST=0
PREFLIGHT_HW=1

usage() { sed -n '2,22p' "$0"; }
refuse() { echo "REFUSED: $*" >&2; exit 2; }

while [ $# -gt 0 ]; do
  case "$1" in
    --buffer) BUFFER="${2:-}"; shift 2 ;;
    --seconds) SECONDS_TOTAL="${2:-}"; shift 2 ;;
    --warmup) WARMUP="${2:-}"; shift 2 ;;
    --runs) RUNS="${2:-}"; shift 2 ;;
    --out) OUT_DIR="${2:-}"; shift 2 ;;
    --device) DEVICE="${2:-}"; shift 2 ;;
    --rate) RATE="${2:-}"; shift 2 ;;
    --host) HOST="${2:-}"; shift 2 ;;
    --bundle) BUNDLES+=("${2:-}"); shift 2 ;;
    --chain) CHAINS+=("${2:-}"); shift 2 ;;
    --aligned) ALIGNED="${2:-}"; shift 2 ;;
    --self-test) SELF_TEST=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done

# ---- self-test ------------------------------------------------------------
if [ "$SELF_TEST" = 1 ]; then
  T="$(mktemp -d)"
  trap 'rm -rf "$T"' EXIT
  fails=0
  # A stub bench keeps the self-test about the script's own logic (the CLI it
  # builds, verdicts, early abort). It rejects the options the real bench
  # rejects and prints a full RESULT line; STUB_LAG changes the lag.
  cat >"$T/stub-bench" <<'STUB'
#!/bin/sh
echo "$*" >"$STUB_ARGS_FILE"
for a in "$@"; do
  case "$a" in --backend|--alsa-period|--device) echo "unknown option $a" >&2; exit 2 ;; esac
done
sleep 2
tail=" xruns=na overruns=na"; [ -z "$STUB_NOXR" ] || tail=""
echo "RESULT callbacks=${STUB_CB:-750} p50_us=10.0 p99_us=20.0 max_us=30.0 budget_us=2666.7 misses=0 host_miss=0 drops=0 allocs=0 lag=${STUB_LAG:-0} align_err=0 comp=2048 verdict=PASS reasons=none$tail"
STUB
  chmod +x "$T/stub-bench"
  export SONORA_BENCH="$T/stub-bench" STUB_ARGS_FILE="$T/args"
  common=(--buffer 128 --seconds 2 --warmup 0 --runs 1 --out "$T/out")
  real=(--host /h/host --bundle /b --chain u1 --chain u2 --chain u3 --chain u4 --aligned u5)
  expect_rc() { # name want rc logfile
    if [ "$3" != "$2" ]; then echo "FAIL: $1 exited $3, want $2" >&2; tail -15 "$4" >&2; fails=1; fi
  }
  echo "self-test 1/6: the real CLI reaches the bench and a clean run PASSes"
  SONORA_BENCH_NO_PREFLIGHT=1 "$0" "${common[@]}" --device UMC "${real[@]}" >"$T/pass.log" 2>&1
  expect_rc "clean run" 0 $? "$T/pass.log"
  for w in '--host /h/host' '--bundle /b' '--chain u1 --chain u2 --chain u3 --chain u4' '--aligned u5' '--strict-time' '--quantum 128'; do
    grep -q -e "$w" "$T/args" || { echo "FAIL: bench call lacks '$w': $(cat "$T/args")" >&2; fails=1; }
  done
  if grep -q -e '--device' "$T/args"; then echo "FAIL: --device reached the bench" >&2; fails=1; fi
  echo "self-test 2/6: the xrun column reads na with no hook"
  grep -q '^| 1 | 20.0 | 30.0 | 0 / 0 | 0 / 0 / 2048 | na | PASS |' "$T/out/plugin-benchmark-selftest.md" ||
    { echo "FAIL: report row is not PASS with xruns na:" >&2; grep '^| 1 ' "$T/out/plugin-benchmark-selftest.md" >&2; fails=1; }
  echo "self-test 3/6: lag=5 must FAIL"
  STUB_LAG=5 SONORA_BENCH_NO_PREFLIGHT=1 "$0" "${common[@]}" "${real[@]}" >"$T/lag.log" 2>&1
  expect_rc "lag=5" 1 $? "$T/lag.log"
  echo "self-test 4/6: an injected xrun must FAIL at once"
  printf '#!/bin/sh\necho 1 0\n' >"$T/xr"; chmod +x "$T/xr"
  SONORA_BENCH_NO_PREFLIGHT=1 SONORA_XRUN_CMD="$T/xr" "$0" "${common[@]}" "${real[@]}" >"$T/fail.log" 2>&1
  expect_rc "injected xrun" 1 $? "$T/fail.log"
  grep -q 'first xrun' "$T/fail.log" || { echo "FAIL: no early-abort line in the FAIL run" >&2; fails=1; }
  echo "self-test 4b/6: a failing, malformed or one-field hook must FAIL; 0 0 passes"
  for h in 'exit 3' 'echo abc' 'echo "0 3x"' 'echo 0' 'echo' 'echo 0 0'; do
    printf '#!/bin/sh\n%s\n' "$h" >"$T/hk"; chmod +x "$T/hk"
    SONORA_BENCH_NO_PREFLIGHT=1 SONORA_XRUN_CMD="$T/hk" "$0" "${common[@]}" "${real[@]}" >"$T/hk.log" 2>&1
    want=1; [ "$h" = 'echo 0 0' ] && want=0
    expect_rc "hook '$h'" "$want" $? "$T/hk.log"
  done
  echo "self-test 4c/6: a RESULT without xruns= or with the wrong callbacks must FAIL"
  STUB_NOXR=1 SONORA_BENCH_NO_PREFLIGHT=1 "$0" "${common[@]}" "${real[@]}" >"$T/nx.log" 2>&1
  expect_rc "RESULT without xruns" 1 $? "$T/nx.log"
  STUB_CB=1 SONORA_BENCH_NO_PREFLIGHT=1 "$0" "${common[@]}" "${real[@]}" >"$T/cb.log" 2>&1
  expect_rc "RESULT with wrong callbacks" 1 $? "$T/cb.log"
  echo "self-test 5/6: a missing --chain must be refused (exit 2)"
  SONORA_BENCH_NO_PREFLIGHT=1 "$0" "${common[@]}" --host /h/host --bundle /b --chain u1 --chain u2 --chain u3 --aligned u5 >"$T/chain.log" 2>&1
  expect_rc "missing --chain" 2 $? "$T/chain.log"
  grep -q '^REFUSED:' "$T/chain.log" || { echo "FAIL: no REFUSED line for the missing chain" >&2; fails=1; }
  echo "self-test 6/6: the fake path (no --host) still PASSes"
  SONORA_BENCH_NO_PREFLIGHT=1 "$0" "${common[@]}" >"$T/fake.log" 2>&1
  expect_rc "fake path" 0 $? "$T/fake.log"
  grep -q -e '--fake' "$T/args" || { echo "FAIL: fake path did not pass --fake" >&2; fails=1; }
  if [ "$fails" = 0 ]; then echo "self-test: ok (hardware preflight skipped)"; else echo "self-test: FAILED" >&2; fi
  exit "$fails"
fi

[ -n "$BUFFER" ] || refuse "--buffer N is required (the quantum is chosen explicitly)"
case "$BUFFER$SECONDS_TOTAL$WARMUP$RUNS$RATE" in ""|*[!0-9]*) refuse "--buffer, --seconds, --warmup, --runs, --rate must be whole numbers" ;; esac
[ "$BUFFER" -gt 0 ] && [ "$RUNS" -gt 0 ] || refuse "--buffer and --runs must be positive"
[ -n "${SONORA_BENCH_NO_PREFLIGHT:-}" ] && PREFLIGHT_HW=0
# The real-host path is used on hardware and whenever --host is given; only
# the fake path (self-test) may leave these out.
REAL_CLI=0
{ [ "$PREFLIGHT_HW" = 1 ] || [ -n "$HOST" ]; } && REAL_CLI=1
if [ "$REAL_CLI" = 1 ]; then
  [ -n "$HOST" ] || refuse "--host (path to sonora-plugin-host) is required"
  [ "${#BUNDLES[@]}" -ge 1 ] || refuse "--bundle DIR is required"
  [ "${#CHAINS[@]}" = 4 ] || refuse "exactly four --chain URIs are required, got ${#CHAINS[@]}"
  [ -n "$ALIGNED" ] || refuse "--aligned URI (the 2048-frame look-ahead processor) is required"
fi

# ---- preflight: refuse before starting --------------------------------------
KERNEL="$(uname -r) $(uname -v)"
GOVERNOR="not checked"
LIMITS="not checked"
CHANNELS="not checked"
if [ "$PREFLIGHT_HW" = 1 ]; then
  case "$(uname -v)" in
    *PREEMPT_RT*) ;;
    *) [ -e /sys/kernel/realtime ] || refuse "no RT kernel (uname -v has no PREEMPT_RT, no /sys/kernel/realtime)" ;;
  esac
  GOVS="$(cat /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor 2>/dev/null | sort -u)"
  [ "$GOVS" = performance ] || refuse "CPU governor is '${GOVS:-unavailable}', want performance on every CPU"
  GOVERNOR=performance
  [ "$(ulimit -l)" = unlimited ] || refuse "memlock limit is $(ulimit -l), want unlimited"
  RTP="$(ulimit -r)"
  { [ "$RTP" = unlimited ] || [ "$RTP" -ge 50 ]; } || refuse "RT priority limit is $RTP, want >= 50"
  LIMITS="memlock unlimited, rtprio $RTP"
  if [ -n "${SONORA_CAPTURE_CHANNELS:-}" ]; then CH="$SONORA_CAPTURE_CHANNELS"
  else
    CARD_NO="$(arecord -l 2>/dev/null | grep -i -E "${DEVICE:-UMC|behringer}" | sed -n 's/^card \([0-9]*\):.*/\1/p' | head -1)"
    [ -n "$CARD_NO" ] || refuse "no capture card found in arecord -l"
    CH="$(arecord -D "hw:$CARD_NO,0" --dump-hw-params -d 1 /dev/null 2>&1 </dev/null | grep -E '^CHANNELS:' | grep -o '[0-9]\+' | sort -n | tail -1)"
  fi
  [ "${CH:-0}" -ge "$TRACKS" ] || refuse "card reports ${CH:-0} capture channels, want $TRACKS"
  CHANNELS="$CH"
fi
command -v "$BENCH" >/dev/null || [ -x "$BENCH" ] || refuse "bench '$BENCH' not found (set SONORA_BENCH)"
mkdir -p "$OUT_DIR" || refuse "cannot create $OUT_DIR"

# ---- runs ------------------------------------------------------------------
if [ "$REAL_CLI" = 1 ]; then
  BACKEND_ARGS=(--host "$HOST")
  for b in "${BUNDLES[@]}"; do BACKEND_ARGS+=(--bundle "$b"); done
  for c in "${CHAINS[@]}"; do BACKEND_ARGS+=(--chain "$c"); done
  BACKEND_ARGS+=(--aligned "$ALIGNED")
else
  BACKEND_ARGS=(--fake)
fi
# shellcheck disable=SC2206
[ -z "${SONORA_BENCH_ARGS:-}" ] || BACKEND_ARGS=(${SONORA_BENCH_ARGS})
CALLBACKS=$(((SECONDS_TOTAL + WARMUP) * RATE / BUFFER))
REPORT="$OUT_DIR/plugin-benchmark-umc1820.md"
[ "$PREFLIGHT_HW" = 1 ] || REPORT="$OUT_DIR/plugin-benchmark-selftest.md"
ROWS=()
FAILED=0
ABORT=""
LIMIT_US=$((BUFFER * 1000000 / RATE))

field() { sed -n "s/.* $1=\\([^ ]*\\).*/\\1/p" <<<"$2"; }
# The hook prints one line "<xruns> <overruns>" (two whole numbers). Unset: XR
# is na. Set: a failing hook, empty output, or anything but that format fails
# the run closed (ADR-0293 decision 4); it is never read as zero. Sets XR for
# the report and HOOK_PROBLEM, and returns 0 only when both counters were
# read and are zero.
read_hook() {
  HOOK_PROBLEM=""
  if [ -z "${SONORA_XRUN_CMD:-}" ]; then XR=na; return 0; fi
  local out rc
  # shellcheck disable=SC2086
  out="$($SONORA_XRUN_CMD 2>/dev/null)"; rc=$?
  out="${out%%$'\n'*}"
  XR="${out:-?}"
  if [ "$rc" != 0 ]; then HOOK_PROBLEM="xrun hook failed (exit $rc)"; return 1; fi
  if ! [[ "$out" =~ ^[0-9]+\ [0-9]+$ ]]; then
    HOOK_PROBLEM="xrun hook printed '$out', want '<xruns> <overruns>'"
    return 1
  fi
  [ "$out" = "0 0" ] || { HOOK_PROBLEM="first xrun/overrun in the control state: xruns overruns = $out"; return 1; }
  return 0
}
nonzero() { case "${1:-0}" in 0|"") return 1 ;; *[!0-9]*) return 1 ;; *) return 0 ;; esac; }

for run in $(seq 1 "$RUNS"); do
  OUTF="$OUT_DIR/.plugin-bench-run$run.out"
  "$BENCH" "${BACKEND_ARGS[@]}" --quantum "$BUFFER" --rate "$RATE" --callbacks "$CALLBACKS" --strict-time >"$OUTF" 2>&1 &
  BPID=$!
  trap 'kill "$BPID" 2>/dev/null' EXIT
  echo "run $run/$RUNS: pid $BPID, quantum $BUFFER, $CALLBACKS callbacks"
  XR=""
  while kill -0 "$BPID" 2>/dev/null; do
    if ! read_hook; then
      ABORT="$HOOK_PROBLEM (during run $run)"
      echo "FAIL: $ABORT; stopping the bench"
      kill "$BPID" 2>/dev/null
      break
    fi
    sleep 1
  done
  wait "$BPID" 2>/dev/null
  RC=$?
  trap - EXIT
  if [ -n "$ABORT" ]; then ROWS+=("| $run | - | - | - | - | $XR | aborted |"); FAILED=1; break; fi
  read_hook || ABORT="$HOOK_PROBLEM (after run $run)"
  RES="$(grep '^RESULT' "$OUTF" | tail -1)"
  MAX="$(field max_us "$RES")"; P99="$(field p99_us "$RES")"; MISS="$(field misses "$RES")"
  DROPS="$(field drops "$RES")"; LAG="$(field lag "$RES")"; COMP="$(field comp "$RES")"
  AERR="$(field align_err "$RES")"; ALLOCS="$(field allocs "$RES")"; HMISS="$(field host_miss "$RES")"
  OK=1
  { [ -n "$RES" ] && [ "$RC" = 0 ]; } || OK=0
  # ADR-0293 decision 4: every counter, not only misses and drops.
  [ "$(field verdict "$RES")" = PASS ] || OK=0
  { [ "${MISS:-x}" = 0 ] && [ "${DROPS:-x}" = 0 ] && [ "${ALLOCS:-x}" = 0 ] && [ "${HMISS:-x}" = 0 ]; } || OK=0
  [ "${LAG:-x}" = 0 ] || OK=0
  nonzero "$COMP" || OK=0
  # Fail closed on a RESULT that is not the full contract or not the run asked for.
  [ "$(field callbacks "$RES")" = "$CALLBACKS" ] || OK=0
  { [ "$(field xruns "$RES")" = na ] && [ "$(field overruns "$RES")" = na ]; } || OK=0
  case "$(field reasons "$RES")" in *align_err*|*no_alignment_window*) OK=0 ;; esac
  case "${AERR:-x}" in x|*[!0-9.e+-]*) OK=0 ;; esac
  [ -z "$ABORT" ] || OK=0
  awk -v m="${MAX:-0}" -v l="$LIMIT_US" 'BEGIN {exit !(m < l)}' || OK=0
  if [ "$OK" = 1 ]; then V=PASS; else V="FAIL (exit $RC)"; fi
  ROWS+=("| $run | ${P99:-?} | ${MAX:-?} | ${MISS:-?} / ${DROPS:-?} | ${LAG:-?} / ${AERR:-?} / ${COMP:-?} | ${XR:-na} | $V |")
  [ "$OK" = 1 ] || FAILED=1
  if [ -n "$ABORT" ]; then echo "FAIL: $ABORT"; break; fi
done

# ---- report ----------------------------------------------------------------
if [ "$FAILED" = 0 ]; then VERDICT=PASS; RC=0; else VERDICT=FAIL; RC=1; fi
{
  echo "# Plugin benchmark 18 x 4: $VERDICT"
  echo
  echo "- host: $(hostname 2>/dev/null || echo unknown), kernel \`$KERNEL\`"
  echo "- date: $(date -u +%Y-%m-%dT%H:%M:%SZ), quantum $BUFFER ($LIMIT_US us), $RATE Hz, warm-up ${WARMUP} s, measured ${SECONDS_TOTAL} s, $RUNS run(s)"
  echo "- preflight: governor $GOVERNOR; limits $LIMITS; capture channels $CHANNELS"
  echo "- criterion (ADR-0293 decision 4): on every run drops, allocs, host_miss and misses 0, lag 0, align_err in tolerance, comp non-zero, worst process() under $LIMIT_US us, and no xrun or overrun read from the control state"
  echo
  echo "| run | p99 us | max us | misses / drops | aligned lag / align_err / comp | xruns | verdict |"
  echo "|---|---|---|---|---|---|---|"
  printf '%s\n' "${ROWS[@]}"
  echo
  echo "## Not measured"
  echo
  [ "$PREFLIGHT_HW" = 1 ] || echo "- hardware preflight skipped and fake backend used (self-test): not hardware evidence"
  [ -n "${SONORA_XRUN_CMD:-}" ] || echo "- no control-state xrun hook (SONORA_XRUN_CMD): the xruns column reads na (the bench has no card)"
} >"$REPORT"
rm -f "$OUT_DIR"/.plugin-bench-run*.out
echo "$VERDICT; report: $REPORT"
exit "$RC"
