#!/usr/bin/env bash
# check-loops.sh accepts a good manifest and rejects a bad licence, a missing
# sha and a brand name: a checker that cannot fail proves nothing.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
CHK="$ROOT/tools/check-loops.sh"
FX="$ROOT/tools/fixtures/loops"
rc=0
bash "$CHK" "$FX/good/loops.json" >/dev/null || { echo "FAIL: the good fixture was rejected" >&2; rc=1; }
for bad in badlicence nosha brand; do
  if bash "$CHK" "$FX/$bad/loops.json" 2>/dev/null; then
    echo "FAIL: the $bad fixture was accepted" >&2; rc=1
  else
    echo "rejected: $bad"
  fi
done
bash "$CHK" >/dev/null || { echo "FAIL: the real manifest was rejected" >&2; rc=1; }
[ "$rc" -eq 0 ] && echo "ok: loops checker accepts good, rejects badlicence, nosha, brand"
exit "$rc"
