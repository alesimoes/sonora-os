# shellcheck shell=bash
# Runs a named list of ctest tests, a bounded regex at a time.
#
# One -R with every test of a plan (1823 names on 2026-11-29) is beyond
# CMake's regex compiler: ctest prints "RegularExpression::compile():
# Expression too big", runs zero tests and still exits 0, so the micro build
# said "all passed" over nothing. Here the names go in chunks whose regex
# stays far below that limit, a compile error fails the run, and so does a
# run of zero tests when the build tree has some of the names.
#
#   ctest_names BUILD NAMES_FILE LOG [ctest args...]
#     NAMES_FILE  one test name per line (blank lines ignored)
#     LOG         every chunk's ctest output, appended (the caller's record)
#   Sets CTEST_NAMES_RAN (tests ctest ran) and CTEST_NAMES_KNOWN (names the
#   tree lists). Returns non-zero when a chunk fails, a regex does not
#   compile, or none of the KNOWN names ran.
#   CTEST_NAMES_CHUNK_CHARS bounds a chunk's regex (default 4000).
#   CTEST_NAMES_AFTER_CHUNK, when set, is run after each chunk (RTSan keeps
#   each chunk's LastTest.log before the next one replaces it).

# CMake regex metacharacters escaped, so a name matches only itself.
ctest_names_escape() {
  local s="$1" out="" c i
  for ((i = 0; i < ${#s}; i++)); do
    c="${s:i:1}"
    case "$c" in
      '.' | '*' | '+' | '?' | '^' | '$' | '(' | ')' | '[' | ']' | '|' | \\) out+="\\$c" ;;
      *) out+="$c" ;;
    esac
  done
  printf '%s' "$out"
}

# Prints the ctest output's "out of N" count, 0 when it has none.
ctest_names_count() {
  local n
  n="$(sed -n 's/.*tests* failed out of \([0-9][0-9]*\).*/\1/p' "$1" | tail -1)"
  printf '%s' "${n:-0}"
}

ctest_names() {
  local build="$1" names="$2" log="$3"
  shift 3
  local limit="${CTEST_NAMES_CHUNK_CHARS:-4000}" rc=0 chunk="" name out listing
  CTEST_NAMES_RAN=0
  CTEST_NAMES_KNOWN=0
  out="$(mktemp)"
  # The caller's filters too (-LE slow): a name they exclude is not owed.
  listing="$(ctest --test-dir "$build" -N "$@" 2>/dev/null | sed -n 's/^ *Test *#[0-9]*: //p')"
  run_chunk() {
    [[ -n "$chunk" ]] || return 0
    local r=0
    ctest --test-dir "$build" "$@" -R "^($chunk)\$" >"$out" 2>&1 || r=$?
    cat "$out" >>"$log"
    cat "$out"
    if [[ -n "${CTEST_NAMES_AFTER_CHUNK:-}" ]]; then eval "$CTEST_NAMES_AFTER_CHUNK" || r=1; fi
    if grep -q "RegularExpression::compile" "$out"; then
      echo "ctest_names: FAIL the test regex did not compile (${#chunk} characters)" >&2
      r=1
    fi
    CTEST_NAMES_RAN=$((CTEST_NAMES_RAN + $(ctest_names_count "$out")))
    ((r == 0)) || rc=1
    chunk=""
  }
  while IFS= read -r name || [[ -n "$name" ]]; do
    [[ -n "$name" ]] || continue
    if grep -qxF -- "$name" <<<"$listing"; then CTEST_NAMES_KNOWN=$((CTEST_NAMES_KNOWN + 1)); fi
    local e
    e="$(ctest_names_escape "$name")"
    if [[ -n "$chunk" ]] && ((${#chunk} + ${#e} + 1 > limit)); then run_chunk "$@"; fi
    chunk="${chunk:+$chunk|}$e"
  done <"$names"
  run_chunk "$@"
  rm -f "$out"
  if ((CTEST_NAMES_KNOWN > 0 && CTEST_NAMES_RAN == 0)); then
    echo "ctest_names: FAIL no test ran, though the tree has $CTEST_NAMES_KNOWN of the names" >&2
    rc=1
  fi
  echo "ctest_names: $CTEST_NAMES_RAN test(s) ran of $CTEST_NAMES_KNOWN named in this tree"
  return "$rc"
}
