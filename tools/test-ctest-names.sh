#!/usr/bin/env bash
# tools/lib/ctest-names.sh against a stub ctest that behaves as CMake's does
# with a regex over its compiler's limit: it prints "RegularExpression::
# compile(): Expression too big", runs nothing and exits 0. That is how the
# micro build said "all passed" over 1823 tests that never ran (2026-11-29).
# Checks: a plan of that size runs whole, in chunks under the limit; a run of
# zero known tests fails; a failing chunk fails; names the tree does not
# have (the RTSan tree has no Qt) are not owed; and the micro build's two
# ctest stages use the helper instead of one -R of the whole plan.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
fail=0
check() { if (($1 == 0)); then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi; }  # RC NAME

mkdir -p "$tmp/bin" "$tmp/build"
# The stub: the tree's tests are $STUB_TESTS; a regex over $STUB_LIMIT
# characters does not compile; STUB_RUN_NONE=1 matches nothing; a test named
# in STUB_FAIL fails.
cat >"$tmp/bin/ctest" <<'EOF'
#!/usr/bin/env bash
list=0 regex=""
while (($#)); do
  case "$1" in
    -N) list=1 ;;
    -R) regex="$2"; shift ;;
  esac
  shift
done
if ((list)); then
  i=0; while IFS= read -r t; do i=$((i + 1)); echo "  Test  #$i: $t"; done <"$STUB_TESTS"
  exit 0
fi
echo "$regex" >>"$STUB_REGEXES"
if ((${#regex} > STUB_LIMIT)); then
  echo "CMake Error: RegularExpression::compile(): Expression too big."
  echo "No tests were found!!!"
  exit 0
fi
n=0 bad=0
if [[ "${STUB_RUN_NONE:-0}" != 1 ]]; then
  n=$(grep -cE -- "$regex" "$STUB_TESTS")
  if [[ -n "${STUB_FAIL:-}" ]] && grep -qxF -- "$STUB_FAIL" < <(grep -E -- "$regex" "$STUB_TESTS"); then bad=1; fi
fi
if ((n == 0)); then echo "No tests were found!!!"; exit 0; fi
echo "$(( (n - bad) * 100 / n ))% tests passed, $bad tests failed out of $n"
exit "$bad"
EOF
chmod +x "$tmp/bin/ctest"
for i in $(seq 1 1823); do echo "native_format_options_lv2_plugin_number_$i"; done >"$tmp/tests"
cp "$tmp/tests" "$tmp/names"
export STUB_TESTS="$tmp/tests" STUB_LIMIT=20000 STUB_REGEXES="$tmp/regexes"

# shellcheck source=tools/lib/ctest-names.sh
. "$ROOT/tools/lib/ctest-names.sh"
run() { PATH="$tmp/bin:$PATH" ctest_names "$tmp/build" "$tmp/names" "$tmp/log" -LE slow >"$tmp/out" 2>&1; }

# What the old single -R did: nothing ran, and ctest said nothing was wrong.
: >"$STUB_REGEXES"
old_rc=0
PATH="$tmp/bin:$PATH" ctest -R "^($(paste -sd'|' "$tmp/names"))\$" >"$tmp/old" 2>&1 || old_rc=$?
r=0; { ((old_rc == 0)) && grep -q "Expression too big" "$tmp/old"; } || r=1
check $r "stub: one -R of 1823 names runs nothing and exits 0 (the bug)"

: >"$STUB_REGEXES"
run; rc=$?
r=0; ((rc == 0)) || r=1; check $r "1823 names pass"
r=0; [[ "$CTEST_NAMES_RAN" == 1823 ]] || r=1; check $r "every one ran ($CTEST_NAMES_RAN)"
r=0; (($(wc -l <"$STUB_REGEXES") > 1)) || r=1; check $r "in more than one chunk"
r=0; { awk -v m="$STUB_LIMIT" 'length($0) > m { bad = 1 } END { exit bad }' "$STUB_REGEXES"; } || r=1
check $r "no chunk's regex over the limit"

: >"$STUB_REGEXES"
STUB_LIMIT=10 run; rc=$?
r=0; { ((rc != 0)) && grep -q "did not compile" "$tmp/out"; } || r=1; check $r "a regex that does not compile fails"

STUB_RUN_NONE=1 run; rc=$?
r=0; { ((rc != 0)) && grep -q "no test ran" "$tmp/out"; } || r=1; check $r "zero tests run of known names fails"

STUB_FAIL=native_format_options_lv2_plugin_number_1500 run; rc=$?
r=0; ((rc != 0)) || r=1; check $r "a failing test fails"

printf 'ui_only_test_a\nui_only_test_b\n' >"$tmp/names"
run; rc=$?
r=0; { ((rc == 0)) && [[ "$CTEST_NAMES_KNOWN" == 0 ]]; } || r=1; check $r "names this tree lacks are not owed"

printf 'a.b\n' >"$tmp/names"; printf 'a.b\naxb\n' >"$STUB_TESTS"
run
r=0; [[ "$CTEST_NAMES_RAN" == 1 ]] || r=1; check $r "a name matches only itself (escaped)"

r=0; { grep -qF "ctest_names \"\$BUILD\"" "$ROOT/tools/micro-build-entrypoint.sh" &&
       ! grep -q 'ctest_regex' "$ROOT/tools/micro-build-entrypoint.sh"; } || r=1
check $r "micro-build-entrypoint.sh runs the plan by name"
r=0; { grep -q 'SONORA_RTSAN_TESTS' "$ROOT/tools/micro-build.sh" &&
       ! grep -q 'ctest_regex' "$ROOT/tools/micro-build.sh" &&
       grep -q 'ctest_names' "$ROOT/tools/build-rtsan.sh"; } || r=1
check $r "the RTSan stage runs the plan by name"

exit "$fail"
