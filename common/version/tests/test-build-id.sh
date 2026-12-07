#!/usr/bin/env bash
# cmake/SonoraVersion.cmake and tools/build-id.sh give the same version,
# build id and commit date on the same repository (ADR-0343): untagged,
# dirty, tagged, past a tag, an explicit SONORA_VERSION, no commit, no git
# repository, and this checkout as it is now. Untagged versions must also
# rise with the commit time in dpkg's order (not checked without dpkg). Exit
# 77 (skip) without git or cmake.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)"
CMAKE="${CMAKE_COMMAND:-cmake}"
command -v git >/dev/null || { echo "SKIP: no git"; exit 77; }
command -v "$CMAKE" >/dev/null || { echo "SKIP: no cmake"; exit 77; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
export GIT_CEILING_DIRECTORIES="$work"
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
export GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@example.invalid
export GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@example.invalid
export GIT_AUTHOR_DATE="2026-03-04T23:30:00+0000" GIT_COMMITTER_DATE="2026-03-04T23:30:00+0000"
failures=0

both() {   # repo -> "cmake|script" of the three values
  local c s
  c="$("$CMAKE" -DSONORA_VERSION_SOURCE_DIR="$1" -P "$ROOT/cmake/SonoraVersion.cmake")"
  s="$("$ROOT/tools/build-id.sh" --repo "$1" --all)"
  if [[ "$c" != "$s" ]]; then
    echo "FAIL $2: cmake and build-id.sh differ" >&2
    echo "  cmake:  ${c//$'\n'/ }" >&2
    echo "  script: ${s//$'\n'/ }" >&2
    # both() runs in $(...): the count goes through a file.
    echo x >>"$work/differ"
  fi
  printf '%s' "$s"
}

expect() {   # name, got, wanted line
  if ! grep -qxF -- "$3" <<<"$2"; then
    echo "FAIL $1: no line '$3' in: ${2//$'\n'/ }"
    failures=$((failures + 1))
  fi
}

repo="$work/repo"
mkdir -p "$repo"
git -C "$repo" init -q
out="$(both "$repo" "no commit")"
expect "no commit" "$out" "build_id=unknown"
expect "no commit" "$out" "version=0.0.0+unknown"

echo a >"$repo/a"
git -C "$repo" add a
git -C "$repo" commit -qm one
sha="$(git -C "$repo" rev-parse --short=9 HEAD)"
out="$(both "$repo" "untagged")"
expect "untagged" "$out" "build_id=20260304.$sha"
expect "untagged" "$out" "commit_date=2026-03-04"
expect "untagged" "$out" "version=0.0.1+20260304233000.g$sha"

echo b >>"$repo/a"
out="$(both "$repo" "dirty")"
expect "dirty" "$out" "build_id=20260304.$sha-dirty"
expect "dirty" "$out" "version=0.0.1+20260304233000.g$sha"
git -C "$repo" checkout -q -- a

git -C "$repo" tag v1.2.3
out="$(both "$repo" "tagged")"
expect "tagged" "$out" "version=1.2.3"

echo c >"$repo/c"
git -C "$repo" add c
git -C "$repo" commit -qm two
out="$(both "$repo" "past a tag")"
expect "past a tag" "$out" "version=1.2.3+1.g$(git -C "$repo" rev-parse --short HEAD)"

c="$(SONORA_VERSION=9.9.9 "$ROOT/tools/build-id.sh" --repo "$repo" --version)"
k="$("$CMAKE" -DSONORA_VERSION=9.9.9 -DSONORA_VERSION_SOURCE_DIR="$repo" \
       -P "$ROOT/cmake/SonoraVersion.cmake" | grep '^version=')"
[[ "$c" == 9.9.9 && "$k" == version=9.9.9 ]] ||
  { echo "FAIL explicit version: script '$c', cmake '$k'"; failures=$((failures + 1)); }

newer_than() {   # name, newer, older
  command -v dpkg >/dev/null || return 0
  dpkg --compare-versions "$2" gt "$3" ||
    { echo "FAIL $1: dpkg does not rank $2 above $3"; failures=$((failures + 1)); }
}

# Rising commit times, written in zones whose local clocks run the other way,
# and read from a machine in a third zone.
order="$work/order"
git init -q "$order"
previous="0.0.0+gffffffffff"
for when in "2026-12-07T00:00:00+0000" "2026-12-06T22:00:00-0300" \
            "2026-12-07T11:00:00+0900" "2027-01-01T00:00:00+0000"; do
  GIT_COMMITTER_DATE="$when" git -C "$order" commit -qm "$when" --allow-empty
  out="$(TZ=Asia/Tokyo both "$order" "order $when")"
  v="$(sed -n 's/^version=//p' <<<"$out")"
  newer_than "order $when" "$v" "$previous"
  newer_than "order $when, hand-repacked build" "$v" "0.0.1+20261207.g2a9566f35"
  previous="$v"
done
expect "UTC time" "$out" "version=0.0.1+20270101000000.g$(git -C "$order" rev-parse --short=9 HEAD)"
newer_than "first release" "0.0.2" "$previous"

mkdir -p "$work/plain"
out="$(both "$work/plain" "no repository")"
expect "no repository" "$out" "build_id=unknown"

unset GIT_CEILING_DIRECTORIES GIT_AUTHOR_DATE GIT_COMMITTER_DATE
if git -C "$ROOT" rev-parse HEAD >/dev/null 2>&1; then
  both "$ROOT" "this checkout" >/dev/null
fi

[[ ! -f "$work/differ" ]] || failures=$((failures + $(wc -l <"$work/differ")))
if [[ "$failures" -ne 0 ]]; then
  echo "$failures failure(s)"
  exit 1
fi
echo "build id: cmake and tools/build-id.sh agree"
