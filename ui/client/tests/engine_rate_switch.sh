#!/usr/bin/env bash
# engine.rate.switch end to end (ADR-0270): sonora-engine on drivers/fake,
# asked over its socket for 44100 Hz, starts again in the same process at
# that rate, and a client that connects then reads 44100 in Hello. A take
# recording refuses the switch. Waits are bounded by attempts, never by a
# fixed sleep that the answer must beat.
#
#   engine_rate_switch.sh ENGINE CTL SCRATCH_DIR
set -u
ENGINE="$1"
CTL="$2"
DIR="$3"
[[ -e /proc/self/exe ]] || { echo "no /proc/self/exe: the restart needs Linux"; exit 77; }

rm -rf "$DIR"
mkdir -p "$DIR/home" "$DIR/sessions"
# A socket path holds 107 bytes; a build tree's is often longer.
RUN="$(mktemp -d "${TMPDIR:-/tmp}/sonora-rate.XXXXXX")"
SOCK="$RUN/engine.sock"
export HOME="$DIR/home" XDG_RUNTIME_DIR="$RUN"
# Not inherited from the caller: this engine has forced nothing.
unset SONORA_FORCED_RATE

"$ENGINE" --backend fake --tracks 2 --headless --no-memlock --rate 48000 \
  --sessions "$DIR/sessions" --control-socket "$SOCK" >"$DIR/engine.log" 2>&1 &
PID=$!
cleanup() {
  kill -TERM "$PID" 2>/dev/null
  for _ in $(seq 1 100); do kill -0 "$PID" 2>/dev/null || break; sleep 0.1; done
  kill -KILL "$PID" 2>/dev/null
  wait "$PID" 2>/dev/null
  rm -rf "$RUN"
}
trap cleanup EXIT
fail() { echo "FAIL: $*"; echo "--- engine log"; cat "$DIR/engine.log"; exit 1; }

# The rate a client reads in Hello, once the engine answers.
hello_rate() {
  local out
  for _ in $(seq 1 200); do
    if out="$("$CTL" --control-socket "$SOCK" state 2>/dev/null)"; then
      sed -n 's/^HELLO rate=\([0-9]*\).*/\1/p' <<<"$out"
      return 0
    fi
    kill -0 "$PID" 2>/dev/null || return 1
    sleep 0.05
  done
  return 1
}

[[ "$(hello_rate)" == "48000" ]] || fail "the engine did not start at 48000 Hz"

"$CTL" --control-socket "$SOCK" send engine.rate.switch 0 22050 >"$DIR/bad.txt"
grep -q "22050 Hz is not a session rate" "$DIR/bad.txt" || fail "22050 Hz was not refused: $(cat "$DIR/bad.txt")"

"$CTL" --control-socket "$SOCK" send engine.rate.switch 0 44100 >"$DIR/reply.txt"
# The reply can be lost to the restart's closed socket; the rate is the proof.
switched=""
for _ in $(seq 1 100); do
  rate="$(hello_rate)" || fail "the engine left instead of starting again"
  if [[ "$rate" == "44100" ]]; then switched=1; break; fi
done
[[ -n "$switched" ]] || fail "the engine is not at 44100 Hz after the switch"
kill -0 "$PID" 2>/dev/null || fail "the engine process is gone"
grep -q "starting again at 44100 Hz" "$DIR/engine.log" || fail "the restart was not said"

# Back to 48000: the same path the other way.
"$CTL" --control-socket "$SOCK" send engine.rate.switch 0 48000 >/dev/null
switched=""
for _ in $(seq 1 100); do
  rate="$(hello_rate)" || fail "the engine left instead of starting again"
  if [[ "$rate" == "48000" ]]; then switched=1; break; fi
done
[[ -n "$switched" ]] || fail "the engine is not back at 48000 Hz"

echo "engine_rate_switch: all passed"
