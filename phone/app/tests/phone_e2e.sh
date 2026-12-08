#!/usr/bin/env bash
# sonora-phone end to end (ADR-0361): the real engine on drivers/fake and the
# helper as separate processes, the helper bound to loopback with a test tone
# instead of JACK. The page, the state, play and stop, the PCM stream; during
# a take play and stop leave it recording; a wrong token is a 404; closing the
# helper's stdin ends it and frees the port. The address survives a restart,
# kept in a 0600 file, until NEW-ADDRESS on stdin replaces it. Waits are bounded by attempts.
#
#   phone_e2e.sh ENGINE PHONE CTL SCRATCH_DIR
set -u
ENGINE="$1"
PHONE="$2"
CTL="$3"
DIR="$4"

# Bash's /dev/tcp is the HTTP client: nothing to install in the image.
[[ "$(uname -s)" == Linux ]] || { echo "sonora-phone is Linux only"; exit 77; }

rm -rf "$DIR"
mkdir -p "$DIR/home" "$DIR/sessions"
RUN="$(mktemp -d "${TMPDIR:-/tmp}/sonora-phone.XXXXXX")"
SOCK="$RUN/engine.sock"
export HOME="$DIR/home" XDG_RUNTIME_DIR="$RUN"
unset XDG_CONFIG_HOME
PORT=$((20000 + $$ % 20000))

"$ENGINE" --backend fake --tracks 2 --headless --no-memlock --rate 48000 \
  --sessions "$DIR/sessions" --control-socket "$SOCK" >"$DIR/engine.log" 2>&1 &
ENGINE_PID=$!
PHONE_PID=""
cleanup() {
  exec 4>&- 2>/dev/null
  [[ -n "$PHONE_PID" ]] && kill -KILL "$PHONE_PID" 2>/dev/null
  kill -TERM "$ENGINE_PID" 2>/dev/null
  for _ in $(seq 1 100); do kill -0 "$ENGINE_PID" 2>/dev/null || break; sleep 0.1; done
  kill -KILL "$ENGINE_PID" 2>/dev/null
  wait 2>/dev/null
  rm -rf "$RUN"
}
trap cleanup EXIT
fail() {
  echo "FAIL: $*"
  echo "--- helper output"; cat "$DIR/phone.out" 2>/dev/null
  echo "--- engine log"; tail -40 "$DIR/engine.log"
  exit 1
}

for _ in $(seq 1 200); do
  "$CTL" --control-socket "$SOCK" state >/dev/null 2>&1 && break
  kill -0 "$ENGINE_PID" 2>/dev/null || fail "the engine left"
  sleep 0.05
done
"$CTL" --control-socket "$SOCK" state >/dev/null 2>&1 || fail "the engine never answered"

# The helper reads its stdin from a FIFO this script holds open on fd 4:
# closing fd 4 is the interface going away.
start_phone() {
  rm -f "$DIR/phone.in" "$DIR/phone.out"
  mkfifo "$DIR/phone.in"
  "$PHONE" --control-socket "$SOCK" --bind 127.0.0.1 --port "$PORT" --test-tone \
    <"$DIR/phone.in" >"$DIR/phone.out" 2>&1 &
  PHONE_PID=$!
  exec 4>"$DIR/phone.in"
  for _ in $(seq 1 200); do
    grep -q '^READY url=' "$DIR/phone.out" 2>/dev/null && return 0
    grep -q '^ERROR' "$DIR/phone.out" 2>/dev/null && return 1
    sleep 0.05
  done
  return 1
}

# METHOD PATH [HEADER_LINE]: the whole response on stdout.
http() {
  local extra=""
  [[ -n "${3:-}" ]] && extra="$3"$'\r\n'
  exec 5<>"/dev/tcp/127.0.0.1/$PORT" || return 1
  printf '%s %s HTTP/1.1\r\nHost: 127.0.0.1:%s\r\n%s\r\n' "$1" "$2" "$PORT" "$extra" >&5
  timeout 5 cat <&5
  exec 5<&-
}
status_of() { head -1 | tr -d '\r' | cut -d' ' -f2; }
body_of() { sed '1,/^\r$/d'; }
state_word() { http GET "$BASE/state" | body_of | cut -d' ' -f1; }
wait_word() {
  for _ in $(seq 1 100); do
    [[ "$(state_word)" == "$1" ]] && return 0
    sleep 0.05
  done
  return 1
}

start_phone || fail "the helper did not say READY"
URL="$(sed -n 's/^READY url=//p' "$DIR/phone.out")"
BASE="/${URL##*/}"
[[ "$URL" == "http://127.0.0.1:$PORT/"* && ${#BASE} -eq 33 ]] || fail "unexpected url $URL"

[[ "$(http GET "$BASE" | status_of)" == 200 ]] || fail "the page was not served"
http GET "$BASE" | grep -q 'SONORA' || fail "the page is not the Sonora page"
http GET "$BASE" | grep -qi '^Cache-Control: no-store' || fail "the page may be cached"
[[ "$(http GET /00000000000000000000000000000000 | status_of)" == 404 ]] || fail "a wrong token was served"
[[ "$(http POST "$BASE/play" | status_of)" == 404 ]] || fail "play without X-Sonora was taken"

wait_word stopped || fail "the state never read stopped: $(http GET "$BASE/state")"
[[ "$(http POST "$BASE/play" 'X-Sonora: 1' | status_of)" == 200 ]] || fail "play was refused"
wait_word rolling || fail "play did not roll"
http POST "$BASE/stop" 'X-Sonora: 1' >/dev/null
wait_word stopped || fail "stop did not stop"

# The stream: past its head, a tone, so most bytes are not zero.
exec 6<>"/dev/tcp/127.0.0.1/$PORT" || fail "no connection for the stream"
printf 'GET %s/pcm HTTP/1.1\r\nHost: 127.0.0.1:%s\r\n\r\n' "$BASE" "$PORT" >&6
timeout 5 head -c 24000 <&6 >"$DIR/pcm.bin"
exec 6<&-
head -1 "$DIR/pcm.bin" | grep -q ' 200 ' || fail "the stream was refused"
grep -aq '^X-Sample-Rate: 48000' "$DIR/pcm.bin" || fail "the stream did not name its rate"
[[ "$(stat -c %s "$DIR/pcm.bin")" -ge 24000 ]] || fail "the stream stopped short"
[[ "$(tr -d '\000' <"$DIR/pcm.bin" | wc -c)" -gt 16000 ]] || fail "the stream is silent"

# During a take the phone can neither stop it nor start another roll.
"$CTL" --control-socket "$SOCK" send track.toggle_arm 1 >/dev/null || fail "arming failed"
"$CTL" --control-socket "$SOCK" send transport.record >/dev/null || fail "record failed"
wait_word recording || fail "the take never showed"
http POST "$BASE/stop" 'X-Sonora: 1' >/dev/null
http POST "$BASE/play" 'X-Sonora: 1' >/dev/null
sleep 0.3   # not a wait for an answer: a window in which a wrong stop would land
[[ "$(state_word)" == recording ]] || fail "the phone's stop or play ended the take"
"$CTL" --control-socket "$SOCK" send transport.stop >/dev/null || fail "the take did not stop"

# Closing stdin ends the helper and frees the port.
exec 4>&-
for _ in $(seq 1 100); do kill -0 "$PHONE_PID" 2>/dev/null || break; sleep 0.05; done
kill -0 "$PHONE_PID" 2>/dev/null && fail "the helper outlived its stdin"
wait "$PHONE_PID" 2>/dev/null
PHONE_PID=""
start_phone || fail "the port was not free after the helper left"
[[ "$(sed -n 's/^READY url=//p' "$DIR/phone.out")" == "$URL" ]] || fail "the address changed on restart"
TOKEN_FILE="$HOME/.config/sonora/phone-token"
[[ "$(stat -c %a "$TOKEN_FILE")" == 600 ]] || fail "the kept secret is not 0600"
echo NEW-ADDRESS >&4
for _ in $(seq 1 100); do [[ "$(grep -c '^READY url=' "$DIR/phone.out")" == 2 ]] && break; sleep 0.05; done
NEW_URL="$(sed -n 's/^READY url=//p' "$DIR/phone.out" | tail -1)"
[[ "$NEW_URL" != "$URL" ]] || fail "no new address"
[[ "$(http GET "$BASE" | status_of)" == 404 ]] || fail "the old address still answers"
[[ "$(http GET "/${NEW_URL##*/}" | status_of)" == 200 ]] || fail "the new address does not answer"
[[ "$(cat "$TOKEN_FILE")" == "${NEW_URL##*/}" ]] || fail "the new address was not kept"
exec 4>&-
for _ in $(seq 1 100); do kill -0 "$PHONE_PID" 2>/dev/null || break; sleep 0.05; done
PHONE_PID=""

echo "phone_e2e: all passed"
