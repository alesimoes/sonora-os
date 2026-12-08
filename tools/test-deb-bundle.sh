#!/usr/bin/env bash
# Checks a .deb built with tools/package.sh --with-deps on this host, no
# container: unpacks it into a private directory (installs nothing), checks
# the bundled libraries, the licences, that sonora-ui resolves every library
# and, when xvfb is there, that it opens with --fake-engine.
#
#   tools/test-deb-bundle.sh /path/sonora_1.0_amd64.deb
#
# Exit 77 (skip) when the .deb is missing; 1 on a failed check.
set -euo pipefail

deb="${1:-}"
if [[ -z "$deb" || ! -f "$deb" ]]; then
  echo "test-deb-bundle: no .deb at '${deb}'; skipped (pass the path as the argument)"
  exit 77
fi
deb="$(readlink -f "$deb")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
fail=0
bad() { echo "FAIL: $*" >&2; fail=1; }

dpkg-deb -x "$deb" "$work/root"
ui="$work/root/usr/bin/sonora-ui"
lib="$work/root/usr/lib/sonora"

for f in libaaf.so libptformat.so; do
  [[ -f "$lib/$f" ]] || bad "$f missing from usr/lib/sonora"
done
# Listen on Phone (ADR-0361): the interface looks for its helper beside itself.
[[ -x "$work/root/usr/bin/sonora-phone" ]] || bad "sonora-phone is not beside sonora-ui in usr/bin"
for f in copyright licenses/GPL-2.0.txt licenses/LGPL-2.1.txt; do
  [[ -s "$work/root/usr/share/doc/sonora/$f" ]] || bad "usr/share/doc/sonora/$f missing"
done
grep -q "GPL-2+" "$work/root/usr/share/doc/sonora/copyright" || bad "copyright does not name libaaf's licence"
# shellcheck disable=SC2016 # $ORIGIN is the literal text in the RUNPATH
readelf -d "$ui" | grep -q 'RUNPATH.*\$ORIGIN/../lib/sonora' || bad "sonora-ui has no RUNPATH \$ORIGIN/../lib/sonora"
if readelf -d "$ui" | grep RUNPATH | grep -q '/home/'; then bad "sonora-ui RUNPATH leaks a build path"; fi

if ldd "$ui" | grep -q "not found"; then
  ldd "$ui" | grep "not found" >&2
  bad "sonora-ui has unresolved libraries"
fi
ldd "$ui" | grep -E 'libaaf|libptformat' | grep -q "$work/root/usr/bin/../lib/sonora/" || bad "libaaf/libptformat do not resolve into the package"

# Opens the UI for real: private HOME and runtime dir, no desktop notices.
if command -v xvfb-run >/dev/null; then
  home="$work/home"; run="$work/run"
  mkdir -p "$home" "$run" "$work/fakebin"; chmod 700 "$run"
  # A real notify-send would pop a desktop notice per run.
  printf '#!/bin/sh\nexit 0\n' > "$work/fakebin/notify-send"; chmod +x "$work/fakebin/notify-send"
  if PATH="$work/fakebin:$PATH" HOME="$home" XDG_RUNTIME_DIR="$run" SONORA_NO_DESKTOP_NOTIFY=1 \
      SONORA_KEYMAP_DIR="$work/root/usr/share/sonora/keymaps" \
      env -u LD_LIBRARY_PATH timeout 8 xvfb-run -a "$ui" --fake-engine >"$work/ui.log" 2>&1; rc=$?; [[ $rc -eq 124 ]]; then
    echo "test-deb-bundle: sonora-ui stayed open 8 s with --fake-engine"
  else
    cat "$work/ui.log" >&2
    bad "sonora-ui did not stay open (exit ${rc:-?})"
  fi
else
  echo "test-deb-bundle: xvfb-run missing; the open check is skipped"
fi
[[ $fail -eq 0 ]] && echo "test-deb-bundle: ok"
exit "$fail"
