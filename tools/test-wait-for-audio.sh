#!/usr/bin/env bash
# sonora-wait-for-audio must hold the engine back until the sound card is in
# the PipeWire graph, not only until the server answers. A card that shows up
# after the engine's stream is running re-clocks the graph and stops the stream;
# the engine then exits and the unit restarts it (nightly-boot red, 2026-11-15
# to 2026-11-18). Runs the shipped script against a stub pw-cli; no root, no
# PipeWire.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCRIPT="$ROOT/iso/config/includes.chroot/usr/local/bin/sonora-wait-for-audio"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin"
fail=0
check() { if "${@:2}"; then echo "ok    $1"; else echo "FAIL  $1"; fail=1; fi; }

# The stub answers `info 0` always, and lists a card node only once its
# counter file reaches $CARD_AT calls to `ls Node`.
cat >"$work/bin/pw-cli" <<'STUB'
#!/bin/sh
if [ "$1" = info ]; then exit 0; fi
n=$(cat "$STUB_DIR/calls" 2>/dev/null || echo 0)
n=$((n + 1))
echo "$n" >"$STUB_DIR/calls"
echo '  id 30, type PipeWire:Interface:Node'
echo '    node.name = "Midi-Bridge"'
if [ "$n" -ge "$CARD_AT" ]; then
  echo '    node.name = "alsa_output.pci-0000_00_04.0.pro-output-0"'
fi
STUB
chmod +x "$work/bin/pw-cli"

run() { # CARD_AT -> prints the number of `ls Node` calls the script made
    rm -f "$work/calls"
    STUB_DIR="$work" CARD_AT="$1" PATH="$work/bin:$PATH" \
        SONORA_AUDIO_WAIT_SECONDS=5 SONORA_AUDIO_SETTLE_SECONDS=0 sh "$SCRIPT" 2>/dev/null
    cat "$work/calls"
}

calls="$(run 3)"
check "waits until the card node is listed (stub lists it on call 3, saw $calls)" test "$calls" -ge 3
calls="$(run 999)"
check "gives up after the bound and still exits 0 (saw $calls calls)" test "$calls" -ge 1
exit "$fail"
