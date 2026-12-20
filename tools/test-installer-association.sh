#!/usr/bin/env bash
# Static check of the .sonora association in the installers CI cannot run on
# Linux: the Inno script (ProgID, icon, open command, uninstall cleanup) and
# the Linux package files agree on the type. Windows behaviour itself is not
# run here. Label: packaging (ctest -L packaging).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=tools/lib-packaging-fakes.sh
source "$ROOT/tools/lib-packaging-fakes.sh"
ISS="$ROOT/packaging/windows/sonora.iss"
LNX="$ROOT/packaging/linux"

check "iss: ChangesAssociations" contains "$ISS" "ChangesAssociations=yes"
check "iss: .sonora -> Sonora.Session" contains "$ISS" 'Subkey: "Software\Classes\.sonora"; ValueType: string; ValueName: ""; ValueData: "Sonora.Session"'
check "iss: ProgID removed on uninstall" contains "$ISS" 'Software\Classes\Sonora.Session"; ValueType: string; ValueName: ""; ValueData: "Sonora session"; Flags: uninsdeletekey'
check "iss: icon" contains "$ISS" 'Sonora.Session\DefaultIcon'
check "iss: open command takes %1" contains "$ISS" 'sonora-open.ps1"" ""%1"""'
check "iss: script is installed" contains "$ISS" 'Source: "sonora-open.ps1"'
check "iss: script exists" test -f "$ROOT/packaging/windows/sonora-open.ps1"
check "iss: script passes --open" contains "$ROOT/packaging/windows/sonora-open.ps1" "'--open'"
check "iss: no brand HKCR write outside our ProgID" test "$(grep -c 'Subkey: "Software\\Classes' "$ISS")" -eq 5
check "linux: desktop MimeType" contains "$LNX/org.sonora.Sonora.desktop" "MimeType=application/x-sonora;"
check "linux: mime xml in the package rules" contains "$ROOT/cmake/SonoraPackaging.cmake" "share/mime/packages"
check "linux: icon copy is the app icon" cmp -s "$LNX/application-x-sonora.svg" "$LNX/org.sonora.Sonora.svg"
finish
