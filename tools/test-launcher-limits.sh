#!/usr/bin/env bash
# Pure test of the real-time readiness check in the installed launcher
# (packaging/linux/sonora) and the dev launcher (tools/run-sonora.sh): a fake
# probe stands in for ulimit and id, fake engine and UI for the binaries.
# Also that the interface, and so its child sonora-phone, gets the same JACK
# library as the engine (a stub pw-jack stands in for PipeWire's).
# Label: packaging (ctest -L packaging).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=tools/lib-packaging-fakes.sh
source "$ROOT/tools/lib-packaging-fakes.sh"

if ! command -v python3 >/dev/null; then
  echo "test-launcher-limits: python3 missing, cannot fake the engine socket; skipped"
  exit 77
fi

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
mkdir -p "$T/bin" "$T/run" "$T/home"

# The probe prints what the FAKE_* variables say, in place of ulimit and id.
cat > "$T/probe" <<'FAKE'
#!/bin/sh
case "$1" in
  memlock) echo "${FAKE_MEMLOCK:-unlimited}" ;;
  rtprio) echo "${FAKE_RTPRIO:-95}" ;;
  groups) echo "${FAKE_GROUPS:-tester audio}" ;;
  user) echo "${FAKE_USER:-tester}" ;;
esac
FAKE
# The engine records its arguments and opens the control socket the launcher waits for.
cat > "$T/engine" <<FAKE
#!/bin/sh
echo "\$*" > "$T/engine.args"
echo "\${FAKE_JACK:-system}" > "$T/engine.jack"
while [ \$# -gt 0 ]; do
  [ "\$1" = --control-socket ] && sock=\$2
  shift
done
mkdir -p "\$(dirname "\$sock")"
exec python3 -I -c 'import socket,sys,time
s=socket.socket(socket.AF_UNIX); s.bind(sys.argv[1]); s.listen(1); time.sleep(60)' "\$sock"
FAKE
cat > "$T/ui" <<FAKE
#!/bin/sh
echo "\$*" > "$T/ui.args"
# A child, as sonora-phone is of sonora-ui.
sh -c 'echo "\${FAKE_JACK:-system}"' > "$T/phone.jack"
exit 0
FAKE
# pw-jack swaps the libjack of what it runs; the stub marks the environment the
# same way. pw-cli answers, so --backend auto picks jack.
cat > "$T/bin/pw-jack" <<'FAKE'
#!/bin/sh
FAKE_JACK=pipewire exec "$@"
FAKE
printf '#!/bin/sh\nexit 0\n' > "$T/bin/pw-cli"
# A menu launch has no terminal: the refusal must reach the user as a notice.
cat > "$T/bin/notify-send" <<FAKE
#!/bin/sh
echo "\$*" >> "$T/notify.log"
FAKE
chmod +x "$T/probe" "$T/engine" "$T/ui" "$T/bin/notify-send" "$T/bin/pw-jack" "$T/bin/pw-cli"
unset FAKE_JACK
printf '@audio - rtprio 95\n@audio - memlock unlimited\n' > "$T/limits.conf"

export SONORA_LIMITS_PROBE="$T/probe" SONORA_LIMITS_FILE="$T/limits.conf"
export SONORA_ENGINE="$T/engine" SONORA_UI="$T/ui"
export XDG_RUNTIME_DIR="$T/run" HOME="$T/home" TMPDIR="$T"
export PATH="$T/bin:$PATH"
LAUNCHER="$ROOT/packaging/linux/sonora"

launch() { # launch ARGS...; rc in $rc, output in $T/out
  rm -f "$T/engine.args" "$T/ui.args" "$T/notify.log" "$T/engine.jack" "$T/phone.jack"
  rc=0
  timeout 60 "$LAUNCHER" "$@" > "$T/out" 2>&1 < /dev/null || rc=$?
}

# --- everything right: starts the engine and the UI
launch --backend fake
check "pass: exit 0" test "$rc" -eq 0
check "pass: engine started headless" contains "$T/engine.args" "--headless"
check "pass: engine keeps memlock on" lacks "$T/engine.args" "--no-memlock"
check "pass: UI started" test -f "$T/ui.args"
check "pass: no refusal text" lacks "$T/out" "cannot record"

# --- all three problems at once: refused with 78, exact fix text
rm -f "$T/limits.conf.keep"; mv "$T/limits.conf" "$T/limits.conf.keep"
FAKE_MEMLOCK=8192 FAKE_GROUPS="tester users" launch --backend fake
mv "$T/limits.conf.keep" "$T/limits.conf"
check "refusal: exit 78" test "$rc" -eq 78
check "refusal: engine not started" test ! -e "$T/engine.args"
check "refusal: UI not started" test ! -e "$T/ui.args"
check "refusal: memlock named" contains "$T/out" "locked memory (ulimit -l) is 8192, not unlimited"
check "refusal: group named" contains "$T/out" "user tester is not in the group audio"
check "refusal: file named" contains "$T/out" "$T/limits.conf is missing"
check "refusal: group fix" contains "$T/out" "  sudo usermod -aG audio tester"
check "refusal: file fix" contains "$T/out" "  sudo dpkg-reconfigure sonora   (or: sudo ./install.sh)"
check "refusal: relogin" contains "$T/out" "  then log out and back in (or reboot) so the limits take effect"
check "refusal: opt-out offered" contains "$T/out" "Or start with --no-memlock"
check "refusal: held notice sent" contains "$T/notify.log" "usermod -aG audio tester"
check "refusal: notice is critical" contains "$T/notify.log" "-u critical"

# --- a single problem is enough to refuse
FAKE_RTPRIO=10 launch --backend fake
check "low rtprio: 78" test "$rc" -eq 78
check "low rtprio: named" contains "$T/out" "real-time priority (ulimit -r) is 10, need 95 or more"
FAKE_RTPRIO=unlimited launch --backend fake
check "unlimited rtprio passes" test "$rc" -eq 0

# --- effective limits decide; group and file are hints, not conditions
rm -f "$T/limits.conf"
FAKE_GROUPS="tester" launch --backend fake
check "limits ok, not in audio, no file: passes" test "$rc" -eq 0
check "limits ok, not in audio: no refusal text" lacks "$T/out" "cannot record"
FAKE_RTPRIO=10 FAKE_GROUPS="tester audio" launch --backend fake
check "limits low, in audio: 78" test "$rc" -eq 78
check "limits low: file hint" contains "$T/out" "$T/limits.conf is missing"
check "limits low, in audio: no group hint" lacks "$T/out" "usermod -aG audio"
FAKE_RTPRIO=10 FAKE_GROUPS="tester" launch --backend fake
check "limits low, not in audio: group hint" contains "$T/out" "  sudo usermod -aG audio tester"
launch --backend
check "--backend without a value: exit 2" test "$rc" -eq 2
check "--backend without a value: no unbound variable" lacks "$T/out" "unbound"

# --- --no-memlock: warns, runs the engine with the flag
FAKE_MEMLOCK=8192 launch --no-memlock --backend fake
check "--no-memlock: exit 0" test "$rc" -eq 0
check "--no-memlock: warning" contains "$T/out" "--no-memlock: running without the real-time check"
check "--no-memlock: engine gets the flag" contains "$T/engine.args" "--no-memlock"
check "--no-memlock: UI started" test -f "$T/ui.args"

# --- unknown option is a usage error, not a refusal
launch --bogus
check "unknown option: exit 2" test "$rc" -eq 2

# --- the dev launcher keeps warn-and-continue
B="$T/build"; mkdir -p "$B"
cp "$T/engine" "$B/sonora-engine"; cp "$T/ui" "$B/sonora-ui"
dev() { # dev [BACKEND]
  rm -f "$T/engine.args" "$T/ui.args" "$T/engine.jack" "$T/phone.jack"
  rc=0
  SONORA_BUILD="$B" timeout 60 "$ROOT/tools/run-sonora.sh" --backend "${1:-fake}" > "$T/out" 2>&1 < /dev/null || rc=$?
}
FAKE_MEMLOCK=8192 FAKE_GROUPS="tester users" dev
check "dev: continues, exit 0" test "$rc" -eq 0
check "dev: warns with the same text" contains "$T/out" "user tester is not in the group audio"
check "dev: memlock falls back" contains "$T/engine.args" "--no-memlock"
check "dev: UI started" test -f "$T/ui.args"
dev
check "dev, all fine: exit 0" test "$rc" -eq 0
check "dev, all fine: no warning" lacks "$T/out" "cannot record"
check "dev, all fine: no --no-memlock" lacks "$T/engine.args" "--no-memlock"

# --- one JACK library for the engine and for what the interface spawns
same_jack() { # same_jack LABEL EXPECTED
  check "$1: engine uses $2 libjack" contains "$T/engine.jack" "$2"
  check "$1: the phone helper uses $2 libjack" contains "$T/phone.jack" "$2"
}
launch --backend jack
same_jack "installed, jack" pipewire
launch
same_jack "installed, auto (the icon)" pipewire
launch --backend fake
same_jack "installed, fake" system
launch --backend alsa
same_jack "installed, alsa" system
dev jack
same_jack "dev, jack" pipewire
dev
same_jack "dev, fake" system

finish
