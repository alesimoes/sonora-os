#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# tools/lib/python.sh must skip a failing `python3` (the Windows Store stub)
# and must fail loudly when no Python works; micro-build must not call a bare python3.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

mkdir "$TMP/stub"
printf '#!/bin/sh\necho "Python was not found" >&2\nexit 9\n' >"$TMP/stub/python3"
chmod +x "$TMP/stub/python3"
echo '{"scope":"some","targets":["a","b"],"ctest_regex":"^x$"}' >"$TMP/plan.json"

# A real interpreter shim behind the stub, whatever the host calls its Python.
# shellcheck source=tools/lib/python.sh
. "$ROOT/tools/lib/python.sh"
REAL="$(find_python)" || fail "no working python on this host"
mkdir "$TMP/real"
printf '#!/bin/sh\nexec "%s" "$@"\n' "$(command -v "$REAL")" >"$TMP/real/python"
chmod +x "$TMP/real/python"

(
  PATH="$TMP/stub:$TMP/real:$PATH"
  [[ "$(find_python)" != python3 ]] || fail "picked the failing python3 stub"
  [[ "$(plan_field "$TMP/plan.json" 'd["scope"]')" == some ]] || fail "scope not read"
  [[ "$(plan_field "$TMP/plan.json" '" ".join(d["targets"])')" == "a b" ]] || fail "targets not read"
) || fail "stub-first PATH"

# No working Python at all: non-zero and a message, never an empty success.
mkdir "$TMP/empty"
for p in python python3 py; do cp "$TMP/stub/python3" "$TMP/empty/$p"; done
out="$(PATH="$TMP/empty:/usr/bin:/bin" bash -c ". '$ROOT/tools/lib/python.sh'; plan_field '$TMP/plan.json' 'd[\"scope\"]'" 2>&1)" &&
  fail "plan_field succeeded with no working python"
grep -q "no working Python" <<<"$out" || fail "no clear message: $out"

if grep -nE '(^|[^_a-z"/])python3 ' "$ROOT/tools/micro-build.sh" | grep -vE '^[0-9]+:[[:space:]]*#'; then
  fail "micro-build.sh calls a bare python3"
fi
echo "test-python-lib: ok"
