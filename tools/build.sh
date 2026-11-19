#!/usr/bin/env bash
# The native build of this host with every optional library on, so a fresh
# build directory never silently loses AAF/.ptx import or the VST3 host
# (owner, 2026-11-19: it happened on 2026-11-18). Incremental: the CMake
# cache keeps the choices; this script checks them after every configure.
#
#   tools/build.sh                 # configure if needed, then build
#   tools/build.sh --configure     # only configure and check the cache
#   SONORA_BUILD=/path tools/build.sh   # another build directory
#   SONORA_DEPS=/path tools/build.sh    # where libaaf/libptformat live
#
# Run the app with tools/run-sonora.sh; update and rebuild with tools/update.sh.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${SONORA_BUILD:-$ROOT/build}"
DEPS="${SONORA_DEPS:-$HOME/.local/opt/sonora-deps}"
VST3="${SONORA_VST3SDK_INCLUDE:-/usr/include/vst3sdk}"

configure_only=0
case "${1:-}" in
  --configure) configure_only=1 ;;
  "") ;;
  -h|--help) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
  *) echo "build: unknown option $1 (see --help)" >&2; exit 2 ;;
esac

for lib in libaaf.so libptformat.so; do
  [[ -e "$DEPS/lib/$lib" ]] || {
    echo "build: $DEPS/lib/$lib is missing; without it AAF/.ptx import is off." >&2
    echo "build: install the deps there or set SONORA_DEPS" >&2
    exit 1
  }
done
[[ -d "$VST3" ]] || {
  echo "build: $VST3 is missing (apt libvst3sdk-dev); the plugin host would be LV2 only" >&2
  exit 1
}

slot() { "$ROOT/tools/build-slot.sh" "$@"; }

if [[ ! -f "$BUILD/CMakeCache.txt" || $configure_only -eq 1 ]]; then
  slot cmake -S "$ROOT" -B "$BUILD" \
    -DSONORA_WITH_LIBAAF=ON -DSONORA_WITH_LIBPTFORMAT=ON \
    -DCMAKE_PREFIX_PATH="$DEPS" \
    -DVST3SDK_INCLUDE_DIR="$VST3" \
    -DSONORA_WITH_ONNX=ON
fi

for opt in SONORA_WITH_LIBAAF SONORA_WITH_LIBPTFORMAT SONORA_WITH_ONNX; do
  grep -q "^$opt:BOOL=ON" "$BUILD/CMakeCache.txt" || {
    echo "build: $opt is not ON in $BUILD/CMakeCache.txt." >&2
    echo "build: configure again with: tools/build.sh --configure" >&2
    exit 1
  }
done

[[ $configure_only -eq 1 ]] || slot cmake --build "$BUILD" -j"$(nproc)"
echo "build: done ($BUILD). Open with tools/run-sonora.sh"
