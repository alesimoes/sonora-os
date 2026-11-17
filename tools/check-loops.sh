#!/usr/bin/env bash
# check-loops.sh [MANIFEST]: the free loop content manifest (ADR-0163). Fails on
# an spdx off the allow-list, a pack without a 64-hex sha256 or an https
# source, a missing retrieval date (YYYY-MM-DD), a bpm without a bpm_source
# (stated or derived), or a name matching the brand deny-list (ADR-0004, ADR-0011 s5).
# One pack object per line, as in stock.json.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MAN="${1:-$ROOT/plugins/content/loops.json}"
DENY='apple|avid|pro[ _-]?tools|logic|garageband|waves|universal audio|neve|ssl|fairchild|pultec|urei|lexicon|eventide|hendrix|clapton'
fail=0
bad() { echo "FAIL: $*" >&2; fail=1; }
[ -f "$MAN" ] || { echo "FAIL: no manifest $MAN" >&2; exit 1; }
allow="$(grep '"spdx_allow"' "$MAN" | cut -d'[' -f2 | cut -d']' -f1 | grep -o '"[A-Za-z0-9.+-]*"' | tr -d '"' || true)"
[ -n "$allow" ] || bad "manifest has no spdx_allow"
grep -q '"schema": *1' "$MAN" || bad "schema is not 1"
n=0
while read -r line; do
  [ -n "$line" ] || continue
  n=$((n+1))
  f() { printf '%s\n' "$line" | grep -o "\"$1\": *\"[^\"]*\"" | sed 's/.*: *"\(.*\)"/\1/' || true; }
  id="$(f id)"; spdx="$(f spdx)"; sha="$(f sha256)"; src="$(f source)"
  ret="$(f retrieved)"; bsrc="$(f bpm_source)"
  bpm="$(printf '%s\n' "$line" | grep -o '"bpm": *[0-9.]*' || true)"
  [ -n "$id" ] || bad "pack $n has no id"
  printf '%s\n' "$allow" | grep -qx -- "$spdx" || bad "pack $id: spdx '$spdx' is not on the allow-list"
  printf '%s\n' "$sha" | grep -Eq '^[0-9a-f]{64}$' || bad "pack $id: missing or malformed sha256"
  printf '%s\n' "$src" | grep -Eq '^https://' || bad "pack $id: source is not an https URL"
  printf '%s\n' "$ret" | grep -Eq '^[0-9]{4}-[0-9]{2}-[0-9]{2}$' || bad "pack $id: missing or malformed retrieved date"
  if [ -n "$bpm" ]; then
    printf '%s\n' "$bsrc" | grep -Eqx 'stated|derived' || bad "pack $id: bpm has no bpm_source (stated or derived)"
  fi
  if grep -Eiq "(^|[^a-z])($DENY)([^a-z]|\$)" <<< "$id $src"; then
    bad "pack $id: name matches the brand deny-list (ADR-0004)"
  fi
done <<< "$(grep '"id":' "$MAN" || true)"
[ "$fail" -eq 0 ] && echo "ok: $n loop packs"
exit "$fail"
