#!/usr/bin/env bash
# Run the whole DAW on this machine: the engine and an interface as two
# processes (ADR-0007 §3), the way the appliance runs them. For a Linux
# desktop or WSL; nothing here touches the ISO.
#
#   tools/run-sonora.sh                     # engine + Qt UI
#   tools/run-sonora.sh --backend fake      # no audio server needed
#   tools/run-sonora.sh --ui tui            # the terminal interface instead
#   tools/run-sonora.sh -- --demo           # anything after -- goes to the UI
#   tools/run-sonora.sh --max-tracks 256    # engine track capacity (default 256)
#
# Backends: jack, which on PipeWire runs through pw-jack; fake, an 18-input
# UMC1820 stand-in with a distinct tone per input and no audio server at
# all. The default is jack when a PipeWire server answers, fake otherwise.
#
# The binaries come from a native build (cmake -S . -B build): the
# container builds (tools/build-engine.sh, tools/build-ui.sh) are for
# Debian trixie, not for this host. SONORA_BUILD names another directory.
#
# The engine wants unlimited locked memory, as the appliance grants it.
# Where the limit is lower (WSL's default is 64 KiB) it runs with
# --no-memlock and says so: fine for trying the DAW, not for judging xruns.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${SONORA_BUILD:-$ROOT/build}"

backend=auto
ui=qt
# Empty: a new session in its own Untitled folder under ~/Sessions
# (ADR-0018 §3); --dir starts in that folder instead.
dir=""
# Empty: a new session starts with no tracks, Master only; --tracks N|auto
# makes them at start, as the acceptance scripts do.
tracks=""
max_tracks=""
ui_args=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --backend) backend="$2"; shift 2 ;;
    --ui) ui="$2"; shift 2 ;;
    --dir) dir="$2"; shift 2 ;;
    --tracks) tracks="$2"; shift 2 ;;
    --max-tracks) max_tracks="$2"; shift 2 ;;
    --) shift; ui_args=("$@"); break ;;
    -h|--help) sed -n '2,23p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "run-sonora: unknown option $1 (see --help)" >&2; exit 2 ;;
  esac
done

ENGINE="$BUILD/sonora-engine"
case "$ui" in
  qt) UI="$BUILD/sonora-ui" ;;
  tui) UI="$BUILD/sonora-tui" ;;
  *) echo "run-sonora: --ui is qt or tui" >&2; exit 2 ;;
esac
for bin in "$ENGINE" "$UI"; do
  [[ -x "$bin" ]] || {
    echo "run-sonora: $bin is missing. Build natively first:" >&2
    echo "  cmake -S \"$ROOT\" -B \"$BUILD\" && cmake --build \"$BUILD\" -j" >&2
    echo "  (the whole tree, so sonora-plugin-host and the native bundles are there)" >&2
    echo "  (sonora-ui needs Qt 6.7 or later: qt6-declarative-dev and friends)" >&2
    exit 1
  }
done

if [[ "$backend" == auto ]]; then
  if command -v pw-cli >/dev/null && pw-cli info 0 >/dev/null 2>&1; then
    backend=jack
  else
    backend=fake
    echo "run-sonora: no PipeWire server answers; using the fake backend"
  fi
fi

# The image installs the bundles and key maps under /usr; a build tree keeps
# them here, and without these the inserts show as unavailable and only the
# built-in key map is offered.
if [[ -d "$BUILD/native/lv2" ]]; then
  # Setting LV2_PATH replaces lilv's default search path, and the LV2 core
  # specification (the class labels the insert browser groups by: Dynamics,
  # EQ, Reverb...) lives under /usr/lib/lv2. Keep the system directories in
  # the list or every plug-in reads as a plain "Plugin" and lands in Other.
  if [[ -z "${LV2_PATH:-}" ]]; then
    LV2_PATH="$HOME/.lv2:/usr/lib/lv2:/usr/local/lib/lv2"
    for d in /usr/lib/*-linux-gnu/lv2; do [[ -d "$d" ]] && LV2_PATH="$LV2_PATH:$d"; done
  fi
  export LV2_PATH="$BUILD/native/lv2:$LV2_PATH"
fi
export SONORA_KEYMAP_DIR="${SONORA_KEYMAP_DIR:-$ROOT/keymaps}"

engine_cmd=("$ENGINE" --backend "$backend" --headless)
if [[ -n "$tracks" ]]; then engine_cmd+=(--tracks "$tracks"); fi
if [[ -n "$max_tracks" ]]; then engine_cmd+=(--max-tracks "$max_tracks"); fi
if [[ -n "$dir" ]]; then engine_cmd+=(--dir "$dir"); else engine_cmd+=(--sessions "$HOME/Sessions"); fi
jack_wrap=()
if [[ "$backend" == jack ]] && command -v pw-jack >/dev/null; then
  # PipeWire's libjack, whichever libjack the binary was linked against; the
  # interface too, because sonora-phone is its child and must see the engine.
  jack_wrap=(pw-jack)
fi
engine_cmd=("${jack_wrap[@]}" "${engine_cmd[@]}")
# Extra engine flags from a wrapper (tools/dev-wsl.sh: --no-input-monitoring).
if [[ -n "${SONORA_ENGINE_ARGS:-}" ]]; then
  read -r -a extra <<<"$SONORA_ENGINE_ARGS"
  engine_cmd+=("${extra[@]}")
fi
# Dev use warns and carries on; the installed launcher (packaging/linux/sonora)
# refuses with the same text. Only the memlock shortfall changes the engine's
# flags, as before.
# shellcheck source=packaging/linux/lib/rtcheck.sh
source "$ROOT/packaging/linux/lib/rtcheck.sh"
if ! rtcheck_scan; then
  rtcheck_message >&2
fi
if ! rtcheck_memlock_ok; then
  echo "run-sonora: locked memory is limited to $(rtcheck_probe memlock) KiB here; running the" \
       "engine with --no-memlock (xruns are possible; never so on the appliance)"
  engine_cmd+=(--no-memlock)
fi

# Its own engine on a private socket, never the default one: another engine
# may be listening there with a session someone has open, and the interface
# started here (--demo included) must not reach it.
logs="$(mktemp -d "${TMPDIR:-/tmp}/sonora-run.XXXXXX")"
sock="$logs/engine.sock"
engine_cmd+=(--control-socket "$sock")

echo "run-sonora: engine ($backend) -> ${dir:-a new Untitled folder in $HOME/Sessions}; logs in $logs"
"${engine_cmd[@]}" >"$logs/engine.out" 2>"$logs/engine.err" &
engine_pid=$!

stop_engine() {
  if kill -0 "$engine_pid" 2>/dev/null; then
    # SIGTERM closes any open take cleanly, as a quit key does.
    kill -TERM "$engine_pid" 2>/dev/null || true
    wait "$engine_pid" 2>/dev/null || true
  fi
}
trap stop_engine EXIT INT TERM

for _ in $(seq 1 150); do
  [[ -S "$sock" ]] && break
  if ! kill -0 "$engine_pid" 2>/dev/null; then
    echo "run-sonora: the engine exited before listening:" >&2
    cat "$logs/engine.out" "$logs/engine.err" >&2
    exit 1
  fi
  sleep 0.2
done
[[ -S "$sock" ]] || { echo "run-sonora: the engine never opened $sock" >&2; exit 1; }
echo "run-sonora: engine listening on $sock (pid $engine_pid)"

if [[ "$ui" == qt ]]; then
  # --demo loads onto the engine started above, which is throwaway.
  qt_args=()
  for a in "${ui_args[@]}"; do [[ "$a" == --demo ]] && a=--demo-on-engine; qt_args+=("$a"); done
  ui_cmd=("$UI" --engine-socket "$sock" "${qt_args[@]}")
else
  ui_cmd=("$UI" --control-socket "$sock" "${ui_args[@]}")
fi
set +e
"${jack_wrap[@]}" "${ui_cmd[@]}"
ui_rc=$?
set -e
echo "run-sonora: the interface exited ($ui_rc); stopping the engine"
stop_engine
trap - EXIT INT TERM
grep -h "^sonora: session written" "$logs/engine.out" || true
exit "$ui_rc"
