#!/usr/bin/env bash
# Make the desktop packages (.deb and .tar.gz, ADR-0290) from this checkout,
# the way .github/workflows/desktop-packages.yml makes them in CI: a full
# Release tree and CPack (cmake/SonoraPackaging.cmake). The files land in
# dist/ with a SHA256SUMS.
#
#   tools/package.sh                # configure, build every target, cpack
#   tools/package.sh --with-deps    # also AAF/.ptx import and the VST3 host
#   SONORA_BUILD=/path tools/package.sh   # another build directory
#
# --with-deps links libaaf and libptformat from SONORA_DEPS (default
# ~/.local/opt/sonora-deps), which are not Debian packages: the package
# carries them in /usr/lib/sonora (sonora-ui finds them through RUNPATH) with
# their licences in /usr/share/doc/sonora, so it installs and starts on a
# clean machine. Without it the package matches the nightly's.
# SONORA_DIST=/path writes the files there instead of dist/.
# CI builds on Debian trixie (Qt 6.8); on another distro the
# package's dependency list is that distro's, so install it only there.
# A full build: it queues for the machine's one build slot and takes a while.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${SONORA_BUILD:-$ROOT/build-pkg}"
DEPS="${SONORA_DEPS:-$HOME/.local/opt/sonora-deps}"
VST3="${SONORA_VST3SDK_INCLUDE:-/usr/include/vst3sdk}"
DIST="${SONORA_DIST:-$ROOT/dist}"

with_deps=0
case "${1:-}" in
  --with-deps) with_deps=1 ;;
  "") ;;
  -h|--help) sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
  *) echo "package: unknown option $1 (see --help)" >&2; exit 2 ;;
esac

# CPack's DEB generator needs dpkg-shlibdeps (dpkg-dev); the plug-in host
# needs lilv headers; CPACK_PRE_BUILD_SCRIPTS needs CMake 3.19.
missing=()
command -v dpkg-shlibdeps >/dev/null || missing+=("dpkg-dev")
command -v cmake >/dev/null || missing+=("cmake")
command -v git >/dev/null || missing+=("git")
pkg-config --exists lilv-0 2>/dev/null || missing+=("liblilv-dev")
if [[ ${#missing[@]} -gt 0 ]]; then
  echo "package: missing: ${missing[*]}" >&2
  echo "package: sudo apt install ${missing[*]}" >&2
  exit 1
fi
cmake_ver="$(cmake --version | sed -n '1s/[^0-9]*\([0-9.]*\).*/\1/p')"
[[ "$(printf '%s\n3.19\n' "$cmake_ver" | sort -V | head -1)" == "3.19" ]] || {
  echo "package: cmake $cmake_ver is older than 3.19 (CPACK_PRE_BUILD_SCRIPTS)" >&2
  exit 1
}

# The channel the packaged binaries report in About (ADR-0343). The .tgz
# comes from the same tree, so it reports deb too.
flags=(-DCMAKE_BUILD_TYPE=Release -DSONORA_CHANNEL=deb)
if [[ $with_deps -eq 1 ]]; then
  for lib in libaaf.so libptformat.so; do
    [[ -e "$DEPS/lib/$lib" ]] || { echo "package: $DEPS/lib/$lib is missing (set SONORA_DEPS)" >&2; exit 1; }
  done
  [[ -d "$VST3" ]] || { echo "package: $VST3 is missing (apt libvst3sdk-dev)" >&2; exit 1; }
  flags+=(-DSONORA_WITH_LIBAAF=ON -DSONORA_WITH_LIBPTFORMAT=ON
          -DCMAKE_PREFIX_PATH="$DEPS" -DVST3SDK_INCLUDE_DIR="$VST3")
fi

slot() { "$ROOT/tools/build-slot.sh" "$@"; }

slot cmake -S "$ROOT" -B "$BUILD" "${flags[@]}"
slot cmake --build "$BUILD" -j"$(nproc)"

# Same commit, same archive member times (as in CI).
SOURCE_DATE_EPOCH="$(git -C "$ROOT" log -1 --format=%ct)"
export SOURCE_DATE_EPOCH
# Packed into an empty directory of its own, so what is checked, summed and named
# is this build's package and never one an earlier run left in $DIST.
STAGE="$(mktemp -d "${TMPDIR:-/tmp}/sonora-package.XXXXXX")"
trap 'rm -rf "$STAGE"' EXIT
(cd "$BUILD" && cpack -B "$STAGE")
debs=("$STAGE"/sonora_*.deb)
tars=("$STAGE"/sonora_*.tar.gz)
[[ ${#debs[@]} -eq 1 && -f "${debs[0]}" && -f "${tars[0]}" ]] || {
  echo "package: cpack left no package, or more than one, in $STAGE" >&2
  ls -l "$STAGE" >&2
  exit 1
}
# A user's drum kits never ship (ADR-0400 section 2).
"$ROOT/tools/kit-leak-guard.sh" --archive "${debs[@]}" "${tars[@]}"
mkdir -p "$DIST"
cp "${debs[@]}" "${tars[@]}" "$DIST"/
# The sums of the packages already there stay; this build's are added.
sums="$(cd "$STAGE" && sha256sum sonora_*.deb sonora_*.tar.gz)"
{
  [[ ! -f "$DIST/SHA256SUMS" ]] || grep -vF -e "$(basename "${debs[0]}")" -e "$(basename "${tars[0]}")" "$DIST/SHA256SUMS" || true
  echo "$sums"
} > "$STAGE/SHA256SUMS"
cp "$STAGE/SHA256SUMS" "$DIST/SHA256SUMS"
echo "$sums"
NEWEST="$DIST/$(basename "${debs[0]}")"
dpkg-deb --info "$NEWEST" | sed -n '1,20p'
echo "package: done, files in $DIST. Install: sudo apt install $NEWEST"
