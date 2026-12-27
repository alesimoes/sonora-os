#!/usr/bin/env bash
# Pure test of the launcher's FILE.sonora argument and single-instance guard
# (packaging/linux/sonora): fake engine and UI, a fake socket probe, no sudo.
# Label: packaging (ctest -L packaging).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=tools/lib-packaging-fakes.sh
source "$ROOT/tools/lib-packaging-fakes.sh"

if ! command -v python3 >/dev/null; then
  echo "test-launcher-open: python3 missing, cannot fake the engine socket; skipped"
  exit 77
fi

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/run/sonora" "$T/home"

cat > "$T/engine" <<FAKE
#!/bin/sh
echo "\$*" > "$T/engine.args"
echo start >> "$T/engine.starts"
if [ -e "$T/engine.refuses" ]; then cat "$T/engine.refuses" >&2; exit 2; fi
while [ \$# -gt 0 ]; do
  [ "\$1" = --control-socket ] && sock=\$2
  shift
done
mkdir -p "\$(dirname "\$sock")"
# Dies once the interface is up, as many times as the file has lines.
if [ -s "$T/deaths" ]; then
  sed -i 1d "$T/deaths"
  python3 -I -c 'import socket,sys
s=socket.socket(socket.AF_UNIX); s.bind(sys.argv[1]); s.listen(1)' "\$sock"
  while [ ! -e "$T/ui.args" ]; do sleep 0.1; done
  exit 1
fi
exec python3 -I -c 'import os,socket,sys,time
s=socket.socket(socket.AF_UNIX); s.bind(sys.argv[1]); s.listen(1)
open(sys.argv[2],"w").write(str(os.getpid())); time.sleep(60)' "\$sock" "$T/engine.pid"
FAKE
cat > "$T/ui" <<FAKE
#!/bin/sh
# --hand-over is not a start: taken when the window is said to be there.
if [ "\$1" = --hand-over ]; then
  echo "\$*" > "$T/handover.args"
  [ -e "$T/window.open" ]; exit
fi
echo "\$*" > "$T/ui.args"
# Stays open until the engine started this many times.
want=\$(cat "$T/ui.waits" 2>/dev/null || echo 0)
i=0
while [ "\$(wc -l < "$T/engine.starts")" -lt "\$want" ] || { [ "\$want" -gt 0 ] && [ ! -e "$T/engine.pid" ]; }; do
  i=\$((i + 1)); [ "\$i" -gt 300 ] && exit 9
  sleep 0.1
done
exit 0
FAKE
# The probe stands in for a connect: PROBE_LIVE=1 answers, else the socket is stale.
cat > "$T/probe" <<'FAKE'
#!/bin/sh
[ "${PROBE_LIVE:-0}" = 1 ]
FAKE
cat > "$T/bin/notify-send" <<FAKE
#!/bin/sh
echo "\$*" >> "$T/notify.log"
FAKE
# PipeWire that answers only while pw.up exists, and its libjack wrapper.
printf '#!/bin/sh\n[ -e "%s/pw.up" ]\n' "$T" > "$T/bin/pw-cli"
printf '#!/bin/sh\nexec "$@"\n' > "$T/bin/pw-jack"
chmod +x "$T/engine" "$T/ui" "$T/probe" "$T/bin/notify-send" "$T/bin/pw-cli" "$T/bin/pw-jack"

export SONORA_ENGINE="$T/engine" SONORA_UI="$T/ui" SONORA_PROBE="$T/probe"
export SONORA_LIMITS_PROBE="$T/limprobe"
# shellcheck disable=SC2016 # the fake expands its own arguments
printf '#!/bin/sh\ncase "$1" in memlock) echo unlimited;; rtprio) echo 95;; groups) echo "t audio";; user) echo t;; esac\n' > "$T/limprobe"
chmod +x "$T/limprobe"
printf '@audio - rtprio 95\n@audio - memlock unlimited\n' > "$T/limits.conf"
export SONORA_LIMITS_FILE="$T/limits.conf"
export XDG_RUNTIME_DIR="$T/run" HOME="$T/home" TMPDIR="$T"
export PATH="$T/bin:$PATH"
LAUNCHER="$ROOT/packaging/linux/sonora"
SOCK="$T/run/sonora/engine.sock"

echo '{}' > "$T/X.sonora"
mkdir "$T/Folder.sonora"

gone() { ! kill -0 "$1" 2>/dev/null; }

launch() { # launch ARGS...; rc in $rc, output in $T/out
  rm -f "$T/engine.args" "$T/ui.args" "$T/notify.log" "$SOCK" "$T/engine.starts" "$T/engine.pid"
  rc=0
  (cd "$T" && timeout 60 "$LAUNCHER" "$@") > "$T/out" 2>&1 < /dev/null || rc=$?
}

launch --backend fake X.sonora
check "file: exit 0" test "$rc" -eq 0
check "file: UI gets --open with the absolute path" contains "$T/ui.args" "--open $T/X.sonora"
check "file: engine started" test -f "$T/engine.args"

launch --backend fake Folder.sonora
check "folder: UI gets --open" contains "$T/ui.args" "--open $T/Folder.sonora"

launch --backend fake X.sonora -- --demo
check "file before --: --open then the UI args" contains "$T/ui.args" "--open $T/X.sonora --demo"

launch --backend fake -- --demo X.sonora
check "after --: exit 0" test "$rc" -eq 0
check "after --: untouched, no --open" test "$(cat "$T/ui.args")" = "--engine-socket $SOCK --demo X.sonora"

launch --backend fake
check "no file: no --open" lacks "$T/ui.args" "--open"

launch --backend fake X.sonora Folder.sonora
check "two positionals: exit 2" test "$rc" -eq 2
check "two positionals: nothing started" test ! -e "$T/engine.args"

launch --backend fake missing.sonora
check "missing file: exit 2" test "$rc" -eq 2
check "missing file: named" contains "$T/out" "no such session: missing.sonora"
check "missing file: notice sent" contains "$T/notify.log" "no such session: missing.sonora"

launch --bogus
check "unknown option: exit 2" test "$rc" -eq 2

# --- the record folder is the engine's to choose (Preferences), not a flag's
launch --backend fake
check "sessions folder: left to the engine" lacks "$T/engine.args" "--sessions"

# --- no audio server: no pretend interface, and it is said
launch
check "no PipeWire: starts, exit 0" test "$rc" -eq 0
check "no PipeWire: not the fake backend" contains "$T/engine.args" "--backend jack"
check "no PipeWire: notice sent" contains "$T/notify.log" "no audio server"
touch "$T/pw.up"
launch
check "PipeWire answers: jack" contains "$T/engine.args" "--backend jack"
check "PipeWire answers: no notice" test ! -e "$T/notify.log"

# --- an engine that refuses to start is said where a menu launch shows it
echo "autosave_interval_s must be a number" > "$T/engine.refuses"
launch --backend fake
check "engine refuses: exit 1" test "$rc" -eq 1
check "engine refuses: interface not started" test ! -e "$T/ui.args"
check "engine refuses: notice with the reason" contains "$T/notify.log" "autosave_interval_s must be a number"
rm -f "$T/engine.refuses"

# --- an engine that dies under the interface is started again
echo x > "$T/deaths"; echo 2 > "$T/ui.waits"
launch --backend fake X.sonora
check "engine died: the interface stayed open, exit 0" test "$rc" -eq 0
check "engine died: started again, once" test "$(wc -l < "$T/engine.starts")" -eq 2
check "engine died: said so" contains "$T/out" "starting it again"
check "engine died: the second one is stopped with the interface" \
  gone "$(cat "$T/engine.pid")"
rm -f "$T/deaths" "$T/ui.waits" "$SOCK"

# --- single instance: a live socket means no second engine
rm -f "$T/engine.args" "$T/ui.args" "$T/notify.log"
mkdir -p "$(dirname "$SOCK")"
python3 -I -c 'import socket,sys
s=socket.socket(socket.AF_UNIX); s.bind(sys.argv[1])' "$SOCK"   # a socket file, nobody listening
rc=0
PROBE_LIVE=1 "$LAUNCHER" --backend fake "$T/X.sonora" > "$T/out" 2>&1 < /dev/null || rc=$?
check "live socket: exit 0" test "$rc" -eq 0
check "live socket: engine not started" test ! -e "$T/engine.args"
check "live socket: UI not started" test ! -e "$T/ui.args"
check "live socket: message printed" contains "$T/out" "Sonora is already running"
check "live socket: notice sent" contains "$T/notify.log" "already running"
check "live socket: socket left alone" test -S "$SOCK"

check "live socket, no window: it was asked first" \
  contains "$T/handover.args" "--hand-over $T/X.sonora --engine-socket $SOCK"

# --- the open window takes the session: nothing to say
rm -f "$T/notify.log" "$T/handover.args"
touch "$T/window.open"
rc=0
PROBE_LIVE=1 "$LAUNCHER" --backend fake "$T/X.sonora" > "$T/out" 2>&1 < /dev/null || rc=$?
check "handed over: exit 0" test "$rc" -eq 0
check "handed over: the path" contains "$T/handover.args" "--hand-over $T/X.sonora"
check "handed over: no second engine or UI" test ! -e "$T/engine.args" -a ! -e "$T/ui.args"
check "handed over: no notice" test ! -e "$T/notify.log"
check "handed over: no message" lacks "$T/out" "already running"
rc=0
PROBE_LIVE=1 "$LAUNCHER" > "$T/out" 2>&1 < /dev/null || rc=$?
check "no file: the window is asked to show itself" \
  test "$rc" -eq 0 -a "$(cat "$T/handover.args")" = "--hand-over  --engine-socket $SOCK"
rm -f "$T/window.open" "$T/handover.args"

# --- stale socket: removed, startup continues
rm -f "$T/engine.args" "$T/ui.args"
rc=0
PROBE_LIVE=0 "$LAUNCHER" --backend fake "$T/X.sonora" > "$T/out" 2>&1 < /dev/null || rc=$?
check "stale socket: exit 0" test "$rc" -eq 0
check "stale socket: engine started" test -f "$T/engine.args"
check "stale socket: UI started" test -f "$T/ui.args"
check "stale socket: nothing handed over" test ! -e "$T/handover.args"

finish
