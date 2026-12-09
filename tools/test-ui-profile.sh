#!/usr/bin/env bash
# Smoke test for tools/ui-profile.sh: it parses, shellcheck is clean, a dry
# run names every scenario's command without running anything, and a bad
# argument is refused. Needs no Docker and no Qt.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SCRIPT="$ROOT/tools/ui-profile.sh"
fail() { echo "FAIL: $*" >&2; exit 1; }

bash -n "$SCRIPT" || fail "syntax"
if command -v shellcheck >/dev/null; then
  shellcheck "$SCRIPT" || fail "shellcheck"
else
  echo "note: shellcheck not installed; skipped"
fi

out="$("$SCRIPT" --dry-run --out /nonexistent-ui-profile all)" || fail "dry run exited non-zero"
for s in idle play-edit play-mix drag scroll zoom; do
  grep -q -- "--profile $s " <<<"$out" || fail "dry run does not run $s"
done
grep -q -- "--synthetic-session 40" <<<"$out" || fail "40 tracks is the default"
grep -q -- "--measure 20 " <<<"$out" || fail "20 s is the default"
[[ ! -e /nonexistent-ui-profile ]] || fail "a dry run wrote its output folder"

native="$("$SCRIPT" --dry-run --native /x/sonora-ui --perf --seconds 5 idle)" || fail "native dry run"
grep -q "perf record -g" <<<"$native" || fail "--perf did not wrap the run"
grep -q -- "--measure 5 " <<<"$native" || fail "--seconds ignored"

if "$SCRIPT" --dry-run bogus 2>/dev/null; then fail "an unknown scenario was accepted"; fi
if "$SCRIPT" --dry-run --perf idle 2>/dev/null; then fail "--perf without --native was accepted"; fi
if "$SCRIPT" --dry-run 2>/dev/null; then fail "no scenario was accepted"; fi
echo "ui-profile smoke test: ok"
