#!/usr/bin/env bash
# The .sonora MIME package and the desktop entry: well-formed, the glob
# resolves to application/x-sonora in a throwaway MIME database, and the entry
# names the type and passes %f. Exit 77 for the parts whose tool is missing.
# Label: packaging (ctest -L packaging).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=tools/lib-packaging-fakes.sh
source "$ROOT/tools/lib-packaging-fakes.sh"
PK="$ROOT/packaging/linux"
XML="$PK/org.sonora.Sonora.xml"
DESKTOP="$PK/org.sonora.Sonora.desktop"

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
skipped=0

check "xml: type" contains "$XML" 'type="application/x-sonora"'
check "xml: glob" contains "$XML" '<glob pattern="*.sonora"/>'
check "xml: sub-class of text/plain" contains "$XML" '<sub-class-of type="text/plain"/>'
check "xml: icon" contains "$XML" '<icon name="application-x-sonora"/>'
check "desktop: MimeType" contains "$DESKTOP" "MimeType=application/x-sonora;"
check "desktop: Exec with %f, bare name" contains "$DESKTOP" "Exec=sonora %f"

if command -v xmllint >/dev/null; then
  check "xmllint: well-formed" xmllint --noout "$XML"
else
  echo "test-mime-package: xmllint missing; XML well-formedness unverified"; skipped=1
fi

if command -v desktop-file-validate >/dev/null; then
  check "desktop-file-validate" desktop-file-validate "$DESKTOP"
else
  echo "test-mime-package: desktop-file-validate missing; unverified"; skipped=1
fi

if command -v update-mime-database >/dev/null; then
  mkdir -p "$T/share/mime/packages"
  cp "$XML" "$T/share/mime/packages/"
  check "update-mime-database" update-mime-database "$T/share/mime" >/dev/null 2>&1
  # The compiled globs are what every file manager reads.
  check "compiled glob" grep -q ":\*\.sonora" "$T/share/mime/globs2"
  check "compiled glob names the type" grep -q "application/x-sonora:\*\.sonora" "$T/share/mime/globs2"
  check "compiled subclass" grep -q "application/x-sonora text/plain" "$T/share/mime/subclasses"
  if command -v xdg-mime >/dev/null; then
    echo "{}" > "$T/X.sonora"
    got="$(XDG_DATA_DIRS="$T/share" XDG_DATA_HOME="$T/none" xdg-mime query filetype "$T/X.sonora" 2>/dev/null || true)"
    check "xdg-mime filetype ($got)" test "$got" = "application/x-sonora"
  fi
else
  echo "test-mime-package: update-mime-database missing; compiled database unverified"; skipped=1
fi

finish || exit 1
if (( skipped && pass < 7 )); then exit 77; fi
