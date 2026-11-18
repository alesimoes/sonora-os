#!/usr/bin/env bash
# check-loops.sh accepts a good manifest and rejects a bad licence, a missing
# sha and a brand name: a checker that cannot fail proves nothing.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CHK="$ROOT/tools/check-loops.sh"
FX="$(mktemp -d)"
trap 'rm -rf "$FX"' EXIT
SHA=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
# mk NAME ID SPDX SHA RETRIEVED BPM_SOURCE
mk() {
  mkdir -p "$FX/$1"
  cat > "$FX/$1/loops.json" <<JSON
{
  "schema": 1,
  "spdx_allow": ["CC0-1.0", "CC-BY-4.0", "CC-BY-SA-4.0", "own-original"],
  "packs": [
    {"id": "$2", "spdx": "$3", "source": "https://example.org/packs/a.zip", "sha256": "$4", "retrieved": "$5", "bpm": 120, "bpm_source": "$6", "key": "Am"}
  ]
}
JSON
}
mk good drums-a CC0-1.0 "$SHA" 2026-11-16 stated
mk badlicence drums-a CC-BY-NC-4.0 "$SHA" 2026-11-16 stated
mk nosha drums-a CC0-1.0 "" 2026-11-16 stated
mk brand apple-drums CC0-1.0 "$SHA" 2026-11-16 stated
mk noretrieved drums-a CC0-1.0 "$SHA" "" stated
mk nobpmsource drums-a CC0-1.0 "$SHA" 2026-11-16 ""
rc=0
bash "$CHK" "$FX/good/loops.json" >/dev/null || { echo "FAIL: the good fixture was rejected" >&2; rc=1; }
for bad in badlicence nosha brand noretrieved nobpmsource; do
  if bash "$CHK" "$FX/$bad/loops.json" 2>/dev/null; then
    echo "FAIL: the $bad fixture was accepted" >&2; rc=1
  else
    echo "rejected: $bad"
  fi
done
bash "$CHK" >/dev/null || { echo "FAIL: the real manifest was rejected" >&2; rc=1; }
[ "$rc" -eq 0 ] && echo "ok: loops checker accepts good, rejects badlicence, nosha, brand, noretrieved, nobpmsource"
exit "$rc"
