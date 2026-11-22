#!/usr/bin/env bash
# tools/build-slot.sh, the machine-wide heavy lock: capacity one, the lowest
# priority number goes first (FIFO within one), a dead owner is reaped, a live
# one is respected until the wait cap, a nested call does not deadlock.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SLOT="$ROOT/tools/build-slot.sh"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
# SONORA_HEAVY_HANDOFF=0: these runs wait in the foreground even when the
# test itself runs under an agent's tool call (tools/test-build-job.sh covers
# the hand-off).
export SONORA_HEAVY_DIR="$T/lock" SONORA_HEAVY_POLL=0.2 SONORA_HEAVY_HANDOFF=0
unset SONORA_HEAVY_HELD SONORA_HEAVY_PRIORITY
fail=0
bad() { echo "FAIL: $*" >&2; fail=1; }

job() {  # name [priority]: log start and end, holding the lock in between
  # shellcheck disable=SC2016  # expanded by the inner shell
  SONORA_HEAVY_PRIORITY="${2:-2}" "$SLOT" bash -c 'echo "start $1" >>"$2"; sleep "${HOLD:-1}"; echo "end $1" >>"$2"' _ "$1" "$T/log"
}

# Capacity one: the second run waits for the first.
job a 2>"$T/err-a" & pa=$!
sleep 0.5
job b 2>"$T/err-b" & pb=$!
wait "$pa" "$pb"
[[ "$(tr '\n' ' ' <"$T/log")" == "start a end a start b end b " ]] || bad "runs overlapped: $(tr '\n' ' ' <"$T/log")"
grep -q 'waiting for the heavy lock' "$T/err-b" || bad "second run did not queue"
[[ ! -d "$T/lock/slot-0" ]] || bad "lock not released"

# Priority: while a holds it, c (2) arrives before d (1) and e (0); the order
# is a, e, d, c; two of equal priority keep their arrival order.
: >"$T/log"
HOLD=3 job a 2>/dev/null & pa=$!
until grep -q "^start a" "$T/log"; do sleep 0.1; done
job c 2 2>/dev/null & pc=$!
sleep 0.3
job d 1 2>/dev/null & pd=$!
sleep 0.3
job e 0 2>/dev/null & pe=$!
sleep 0.3
job f 0 2>/dev/null & pf=$!
wait "$pa" "$pc" "$pd" "$pe" "$pf"
order="$(grep '^start' "$T/log" | cut -d' ' -f2 | tr -d '\n')"
[[ "$order" == aefdc ]] || bad "priority order $order, want aefdc"

# The holder's owner, command and start time are recorded.
# shellcheck disable=SC2016  # expanded by the inner shell
"$SLOT" bash -c 'cat "$1"/slot-0/owner' _ "$T/lock" >"$T/owner"
for k in pid= start= cmd=; do grep -q "^$k" "$T/owner" || bad "owner file lacks $k"; done

# A dead owner's lock is taken over.
mkdir -p "$T/lock/slot-0"
printf 'pid=%s\nkind=%s\n' "$(bash -c 'echo $$')" "$(case "$(uname -s)" in MINGW* | MSYS* | CYGWIN*) echo win ;; *) echo linux ;; esac)" >"$T/lock/slot-0/owner"
out="$("$SLOT" echo ran 2>&1)"
[[ "$out" == ran ]] || bad "stale lock not reaped: $out"

# A live owner is respected; at the wait cap the command does not run
# without the lock (it used to run anyway, breaking mutual exclusion): exit
# 75, try again, and no ticket is left behind.
mkdir -p "$T/lock/slot-0"
printf 'pid=%s\nkind=%s\nstart=%s\n' "$$" "$(case "$(uname -s)" in MINGW* | MSYS* | CYGWIN*) echo win ;; *) echo linux ;; esac)" "$(date +%s)" >"$T/lock/slot-0/owner"
rc=0
out="$(SONORA_HEAVY_WAIT=1 "$SLOT" echo ran 2>&1)" || rc=$?
[[ "$rc" -eq 75 ]] || bad "wait cap: rc $rc, want 75: $out"
grep -q '^ran$' <<<"$out" && bad "wait cap ran the command without the lock: $out"
grep -q 'not running without it' <<<"$out" || bad "wait cap message: $out"
[[ -z "$(ls -A "$T/lock/wait" 2>/dev/null)" ]] || bad "wait cap left a ticket"
[[ -f "$T/lock/slot-0/owner" ]] || bad "wait cap touched the live holder"

# --free: busy while a slot is held, free once it is not.
"$SLOT" --free && bad "--free said free while the slot is held"
rm -rf "$T/lock/slot-0"
"$SLOT" --free || bad "--free said busy with no holder"

# A recycled pid (Linux): the owner's pid is alive but that process was
# created after the owner file was written, so the holder is dead and reaped.
if [[ "$(uname -s)" == Linux ]]; then
  mkdir -p "$T/lock/slot-0"
  printf 'pid=%s\nkind=linux\nstart=1000\n' "$$" >"$T/lock/slot-0/owner"
  out="$(SONORA_HEAVY_WAIT=5 "$SLOT" echo ran 2>&1)"
  [[ "$out" == ran ]] || bad "recycled pid kept a dead slot: $out"
  rm -rf "$T/lock/slot-0"
fi

# A script that wraps itself and calls another wrapped script does not wait
# for itself.
out="$(SONORA_HEAVY_WAIT=5 "$SLOT" "$SLOT" echo nested 2>&1)"
[[ "$out" == nested ]] || bad "nested call: $out"

# The capacity is the machine's: heavy.conf, not the caller's environment.
echo 'SONORA_HEAVY_SLOTS=2' >"$T/lock/heavy.conf"
j2="$(SONORA_HEAVY_SLOTS=64 "$SLOT" --jobs)"
echo 'SONORA_HEAVY_SLOTS=1' >"$T/lock/heavy.conf"
j1="$("$SLOT" --jobs)"
[[ "$j1" -ge 2 && "$j1" -ge "$j2" ]] || bad "--jobs gave $j1 with one slot, $j2 with two"
rm -f "$T/lock/heavy.conf"

# The wait for the lock is written to SONORA_HEAVY_WAIT_FILE, apart from
# the command's own time; the command and its nested calls never see it.
: >"$T/log"
HOLD=2 job a 2>/dev/null & pa=$!
until grep -q "^start a" "$T/log"; do sleep 0.1; done
# shellcheck disable=SC2016  # expanded by the inner shell
seen="$(SONORA_HEAVY_WAIT_FILE="$T/waited" "$SLOT" "$SLOT" bash -c 'echo "${SONORA_HEAVY_WAIT_FILE:-unset}"' 2>/dev/null)"
wait "$pa"
[[ "$seen" == unset ]] || bad "the command saw SONORA_HEAVY_WAIT_FILE=$seen"
w="$(cat "$T/waited" 2>/dev/null || echo none)"
[[ "$w" =~ ^[0-9]+$ && "$w" -ge 1 ]] || bad "lock wait file says '$w', want >= 1 s"

# The command's exit status passes through.
rc=0
"$SLOT" bash -c 'exit 7' || rc=$?
[[ "$rc" -eq 7 ]] || bad "exit status $rc, want 7"

# An unknown flag is refused, not queued as a command (--status once sat in
# the queue as a job).
rc=0
out="$("$SLOT" --status 2>&1)" || rc=$?
[[ "$rc" -eq 2 && "$out" == *"unknown flag --status"* ]] || bad "--status: rc $rc, $out"
[[ -z "$(ls -A "$T/lock/wait" 2>/dev/null)" ]] || bad "--status left a ticket"

# A docker run outlives its client when the client is killed (an agent's tool
# call cut at its time limit): the container keeps building, so its slot is
# held until the container ends, not freed with the dead pid. Otherwise every
# killed call left a build running outside the lock and the next ones timed
# out too (2026-11-09: ten containers at once, ui.mixer.sidechain stalled).
mkdir -p "$T/bin"
cat >"$T/bin/docker" <<'FAKE'
#!/usr/bin/env bash
# A fake docker: a running container is a file named after it.
echo "$*" >>"$FAKE_DIR/docker.log"
case "$1" in
  inspect) [[ -f "$FAKE_DIR/running-${*: -1}" ]] && echo true || { echo "Error: No such object" >&2; exit 1; } ;;
  kill) rm -f "$FAKE_DIR/running-$2" ;;
  run)
    name=""; prev=""
    for a in "$@"; do [[ "$prev" == --name ]] && name="$a"; prev="$a"; done
    touch "$FAKE_DIR/running-$name"
    echo "$$" >"$FAKE_DIR/client"
    sleep "${FAKE_RUN:-0}"
    rm -f "$FAKE_DIR/running-$name" ;;
esac
FAKE
chmod +x "$T/bin/docker"
export FAKE_DIR="$T"
kind="$(case "$(uname -s)" in MINGW* | MSYS* | CYGWIN*) echo win ;; *) echo linux ;; esac)"
dead="$(bash -c 'echo $$')"

mkdir -p "$T/lock/slot-0"
printf 'pid=%s\nkind=%s\ncontainer=orphan1\n' "$dead" "$kind" >"$T/lock/slot-0/owner"
touch "$T/running-orphan1"
rc=0
out="$(PATH="$T/bin:$PATH" SONORA_HEAVY_WAIT=1 "$SLOT" echo ran 2>&1)" || rc=$?
[[ "$rc" -eq 75 ]] || bad "a dead client's running container lost its slot: rc $rc, $out"
# The same with a recycled pid: the container still holds the slot.
if [[ "$kind" == linux ]]; then
  printf 'pid=%s\nkind=linux\nstart=1000\ncontainer=orphan1\n' "$$" >"$T/lock/slot-0/owner"
  rc=0
  out="$(PATH="$T/bin:$PATH" SONORA_HEAVY_WAIT=1 "$SLOT" echo ran 2>&1)" || rc=$?
  [[ "$rc" -eq 75 ]] || bad "a recycled pid's running container lost its slot: rc $rc, $out"
fi
rm -f "$T/running-orphan1"
out="$(PATH="$T/bin:$PATH" "$SLOT" echo ran 2>&1)"
[[ "$out" == ran ]] || bad "slot of an ended container not reaped: $out"
[[ ! -d "$T/lock/slot-0" ]] || bad "lock not released after the ended container"

# A slot that changes owner while its old owner is being probed is not
# reaped: the probe (a docker inspect) is slow, and the slot may be handed to
# a new holder meanwhile. The fake docker rewrites the owner file mid-probe.
mkdir -p "$T/bin2"
cat >"$T/bin2/docker" <<'FAKE'
#!/usr/bin/env bash
printf 'pid=%s\nkind=%s\nstart=%s\n' "$FAKE_PID" "$FAKE_KIND" "$(date +%s)" >"$FAKE_DIR/lock/slot-0/owner"
echo false
FAKE
chmod +x "$T/bin2/docker"
mkdir -p "$T/lock/slot-0"
printf 'pid=%s\nkind=%s\ncontainer=gone1\n' "$dead" "$kind" >"$T/lock/slot-0/owner"
rc=0
out="$(FAKE_PID="$$" FAKE_KIND="$kind" PATH="$T/bin2:$PATH" SONORA_HEAVY_WAIT=1 "$SLOT" echo ran 2>&1)" || rc=$?
grep -q '^ran$' <<<"$out" && bad "a slot claimed during the probe was reaped and the command ran: $out"
grep -q '^container=' "$T/lock/slot-0/owner" && bad "the old owner file survived the rewrite"
[[ -f "$T/lock/slot-0/owner" ]] || bad "a slot claimed during the probe was removed"
rm -rf "$T/lock/slot-0"

# The holder finishes (its slot is removed) between the reaper's -f check and
# its read of the owner file: the waiter must still run its command, not
# exit 1 under set -e. A fake cat removes the owner file once, then fails.
mkdir -p "$T/bin3" "$T/lock/slot-0"
real_cat="$(command -v cat)"
cat >"$T/bin3/cat" <<FAKE
#!/usr/bin/env bash
if [[ "\${1:-}" == */slot-0/owner && ! -f "$T/cat-hit" ]]; then
  : >"$T/cat-hit"; rm -rf "$T/lock/slot-0"; exit 1
fi
exec "$real_cat" "\$@"
FAKE
chmod +x "$T/bin3/cat"
printf 'pid=%s\nkind=%s\n' "$dead" "$kind" >"$T/lock/slot-0/owner"
rc=0
out="$(PATH="$T/bin3:$PATH" SONORA_HEAVY_WAIT=5 "$SLOT" echo ran 2>&1)" || rc=$?
[[ -f "$T/cat-hit" ]] || bad "the vanishing-owner hook never fired"
[[ "$rc" -eq 0 && "$out" == ran ]] || bad "a slot released mid-reap lost the command: rc $rc, $out"
rm -rf "$T/lock/slot-0"

# A docker run through the lock gets a name, recorded in the owner file.
: >"$T/docker.log"
PATH="$T/bin:$PATH" FAKE_RUN=1 "$SLOT" docker run --rm img true 2>/dev/null & pr=$!
until ls "$T"/running-* >/dev/null 2>&1; do sleep 0.1; done
name="$(sed -n 's/^container=//p' "$T/lock/slot-0/owner" 2>/dev/null)"
wait "$pr"
[[ "$name" == sonora-heavy-* ]] || bad "owner file records container '$name'"
grep -q "^run --name $name " "$T/docker.log" || bad "docker run not named: $(cat "$T/docker.log")"
grep -q '^kill ' "$T/docker.log" && bad "a run that ended was killed"

# A holder stopped by a signal stops its container (no orphan). The signal
# goes to the holder and its docker client together, as timeout(1) sends it
# to the process group; the client dies and leaves the container running.
: >"$T/docker.log"
rm -f "$T/client"
PATH="$T/bin:$PATH" FAKE_RUN=30 "$SLOT" docker run --rm img true 2>/dev/null & ps_=$!
until [[ -s "$T/client" ]]; do sleep 0.1; done
kill -TERM "$ps_" "$(cat "$T/client")"
rc=0
wait "$ps_" || rc=$?
[[ "$rc" -ne 0 ]] || bad "the stopped holder exited 0"
grep -q '^kill sonora-heavy-' "$T/docker.log" || bad "container not killed with its holder: $(cat "$T/docker.log")"
! ls "$T"/running-* >/dev/null 2>&1 || bad "container left running: $(ls "$T"/running-*)"
[[ ! -d "$T/lock/slot-0" ]] || bad "lock not released by the stopped holder"

# Headless: the command sees the offscreen platform and no display, even
# when the caller has a desktop; SONORA_ALLOW_REAL_DISPLAY=1 keeps it.
# shellcheck disable=SC2016  # expanded by the inner shell
seen='echo "${QT_QPA_PLATFORM:-}|${DISPLAY:-}|${WAYLAND_DISPLAY:-}"'
got="$(QT_QPA_PLATFORM=xcb DISPLAY=:0 WAYLAND_DISPLAY=wayland-0 "$SLOT" bash -c "$seen")"
[[ "$got" == "offscreen||" ]] || bad "headless env not forced: $got"
got="$(SONORA_ALLOW_REAL_DISPLAY=1 QT_QPA_PLATFORM=xcb DISPLAY=:0 WAYLAND_DISPLAY=wayland-0 "$SLOT" bash -c "$seen")"
[[ "$got" == "xcb|:0|wayland-0" ]] || bad "opt-out not honoured: $got"

[[ "$fail" -eq 0 ]] || exit 1
echo "ok: heavy lock has capacity 1, orders by priority, reaps dead owners, holds for a running container"
