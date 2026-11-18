#!/usr/bin/env bash
# The owner's hardware steps for drivers.multi_interface (plan section 0.6,
# measurement R1; ADR-0289). Needs two real USB interfaces (two UMC1820) on
# the installed system or the booted image. Nothing here runs in CI.
#
#   tools/mi-measure.sh identity [--out DIR]     one line per USB sound card:
#                                                card id, unit key, serial,
#                                                bus path, boot id. Run after
#                                                each of five reboots and once
#                                                after swapping the USB ports.
#   tools/mi-measure.sh drift [--seconds N] [--period F] [--out DIR]
#                                                both units through the engine's
#                                                ALSA device set for N s
#                                                (default 3600): drift ppm per
#                                                follower and callback jitter
#   tools/mi-measure.sh latency --device CARD [--out DIR]
#                                                ADR-0019 loopback on one unit
#                                                (cable from output 1 to
#                                                input 1), ten runs
#   tools/mi-measure.sh report [--out DIR]       what the runs above found
#
# drift and latency need the cards to themselves: stop PipeWire first
# (systemctl --user stop pipewire.socket pipewire wireplumber) and start it
# again after. Binaries: SONORA_BIN (default: build/ beside this script, then
# PATH).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="${HOME}/sonora-mi-measure"
SECONDS_RUN=3600
PERIOD=128
DEVICE=""

cmd="${1:-}"
[[ -n "$cmd" ]] && shift
while [[ $# -gt 0 ]]; do
  case "$1" in
    --out) OUT="$2"; shift 2 ;;
    --seconds) SECONDS_RUN="$2"; shift 2 ;;
    --period) PERIOD="$2"; shift 2 ;;
    --device) DEVICE="$2"; shift 2 ;;
    *) echo "mi-measure: unknown option $1" >&2; exit 2 ;;
  esac
done
mkdir -p "$OUT"

find_bin() {
  local name="$1" dir
  for dir in "${SONORA_BIN:-}" "$ROOT/build/drivers/alsa" "$ROOT/build/engine/app" "$ROOT/build-mi/drivers/alsa" \
             "$ROOT/build-mi/engine/app"; do
    if [[ -n "$dir" && -x "$dir/$name" ]]; then echo "$dir/$name"; return; fi
  done
  command -v "$name" || { echo "mi-measure: $name not found (set SONORA_BIN)" >&2; exit 2; }
}

# The same key alsa_card_unit() builds: serial, then the USB interface's
# sysfs name; the engine shows the separator as '@'.
identity() {
  local boot card dir id dev path serial
  boot="$(cat /proc/sys/kernel/random/boot_id)"
  for dir in /proc/asound/card[0-9]*; do
    [[ -e "$dir/usbid" ]] || continue
    card="${dir##*/card}"
    id="$(cat "$dir/id")"
    dev="$(readlink -f "/sys/class/sound/card$card/device")"
    path="${dev##*/}"
    serial=""
    for d in "$dev" "${dev%/*}"; do
      if [[ -r "$d/serial" ]]; then serial="$(cat "$d/serial")"; break; fi
    done
    printf '%s\tboot=%s\tcard%s\t%s\tkey=%s@%s\tserial=%s\n' "$(date -Is)" "$boot" "$card" "$id" \
      "$serial" "$path" "${serial:-none}"
  done | tee -a "$OUT/identity.tsv"
}

case "$cmd" in
  identity)
    identity
    echo "mi-measure: appended to $OUT/identity.tsv; run again after each reboot and after the port swap"
    ;;
  drift)
    bin="$(find_bin sonora-alsa-set-drift)"
    "$bin" --seconds "$SECONDS_RUN" --period "$PERIOD" --log "$OUT/drift-$(date +%Y%m%d-%H%M%S).tsv" \
      | tee "$OUT/drift-summary-$(date +%Y%m%d-%H%M%S).txt"
    ;;
  latency)
    [[ -n "$DEVICE" ]] || { echo "mi-measure: latency needs --device CARD (the card id, e.g. UMC1820_1)" >&2; exit 2; }
    bin="$(find_bin sonora-engine)"
    for run in 1 2 3 4 5 6 7 8 9 10; do
      "$bin" --backend alsa --device "$DEVICE" --measure-latency 1:1 --headless 2>&1 \
        | grep -i "round trip\|latency" | sed "s/^/$DEVICE run $run: /" | tee -a "$OUT/latency-$DEVICE.txt"
    done
    ;;
  report)
    echo "== unit keys (identity.tsv): a key that changes between boots or after the port swap fails"
    [[ -f "$OUT/identity.tsv" ]] && cut -f4,5 "$OUT/identity.tsv" | sort | uniq -c
    echo "== drift"
    cat "$OUT"/drift-summary-*.txt 2>/dev/null | grep -E "drift|xruns|worst" || echo "(no drift run yet)"
    echo "== loopback latency per unit (spread within 1 sample passes)"
    cat "$OUT"/latency-*.txt 2>/dev/null || echo "(no latency run yet)"
    ;;
  *)
    sed -n '2,23p' "${BASH_SOURCE[0]}"
    exit 2
    ;;
esac
