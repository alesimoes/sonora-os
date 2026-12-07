#!/usr/bin/env bash
# Sonora's version, build id and commit date for shell callers (ADR-0343):
# the formula of cmake/SonoraVersion.cmake, which is the reference. The test
# common/version/tests/test-build-id.sh runs both on the same repositories.
#
#   tools/build-id.sh [--repo DIR]             the build id: AAAAMMDD.<sha9>[-dirty]
#   tools/build-id.sh [--repo DIR] --version   1.2.3+4.gabc, 0.0.1+<UTC time>.g<sha9>, 0.0.0+unknown
#   tools/build-id.sh [--repo DIR] --all       version=, build_id=, commit_date= lines
#   tools/build-id.sh ... -- PATH...           -dirty only for changes under PATH
#
# SONORA_VERSION, when set and not empty, is the version. The date is the
# commit's, never the clock's. No git or no commit: build id "unknown".
set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
what=build_id
paths=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --repo) repo="$2"; shift 2 ;;
    --version) what=version; shift ;;
    --all) what=all; shift ;;
    --) shift; paths=("$@"); break ;;
    *) echo "build-id.sh: unknown argument $1" >&2; exit 2 ;;
  esac
done

version="0.0.0+unknown"
build_id="unknown"
commit_date="unknown"
if command -v git >/dev/null 2>&1 &&
   ymd="$(git -C "$repo" log -1 --format=%cd --date=format:%Y%m%d 2>/dev/null)" &&
   sha="$(git -C "$repo" rev-parse --short=9 HEAD 2>/dev/null)" &&
   [[ "$ymd" =~ ^[0-9]{8}$ && -n "$sha" ]]; then
  build_id="$ymd.$sha"
  if [[ -n "$(git -C "$repo" status --porcelain -- "${paths[@]}" 2>/dev/null)" ]]; then
    build_id="$build_id-dirty"
  fi
  commit_date="${ymd:0:4}-${ymd:4:2}-${ymd:6:2}"
  if desc="$(git -C "$repo" describe --tags --always --match 'v[0-9]*' 2>/dev/null)"; then
    if [[ "$desc" =~ ^v([0-9][^-]*)(-([0-9]+)-g([0-9a-f]+))?$ ]]; then
      version="${BASH_REMATCH[1]}"
      [[ -z "${BASH_REMATCH[3]}" ]] || version="$version+${BASH_REMATCH[3]}.g${BASH_REMATCH[4]}"
    elif [[ "$desc" =~ ^[0-9a-f]+$ ]]; then
      # Committer time in UTC first, so apt orders untagged builds.
      stamp="$(TZ=UTC0 git -C "$repo" log -1 --format=%cd --date=format-local:%Y%m%d%H%M%S)"
      version="0.0.1+$stamp.g$sha"
    fi
  fi
fi
[[ -z "${SONORA_VERSION:-}" ]] || version="$SONORA_VERSION"

case "$what" in
  build_id) echo "$build_id" ;;
  version) echo "$version" ;;
  all) printf 'version=%s\nbuild_id=%s\ncommit_date=%s\n' "$version" "$build_id" "$commit_date" ;;
esac
