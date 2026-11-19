#!/usr/bin/env bash
# Bring this checkout up to date with origin/main and rebuild what changed.
#
#   tools/update.sh              # origin/main, then the incremental build
#   tools/update.sh 995 996      # also merge those open PRs' heads first
#   tools/update.sh --no-build   # only update the sources
#
# Merging PRs goes in the local branch local/try, never in main, and is never
# pushed: it is for trying a PR before it lands. A PR that conflicts is
# skipped and said. Run from a checkout that is yours; it switches branch.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TRY=local/try
build=1
prs=()
for a in "$@"; do
  case "$a" in
    --no-build) build=0 ;;
    [0-9]*) prs+=("$a") ;;
    -h|--help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "update: unknown option $a (see --help)" >&2; exit 2 ;;
  esac
done

git() { command git -C "$ROOT" "$@"; }

if [[ -n "$(git status --porcelain --untracked-files=no)" ]]; then
  echo "update: $ROOT has uncommitted changes; commit or discard them first" >&2
  exit 1
fi

git fetch -q origin main
if [[ ${#prs[@]} -gt 0 || "$(git branch --show-current)" == "$TRY" ]]; then
  git rev-parse -q --verify "refs/heads/$TRY" >/dev/null || git branch "$TRY" origin/main
  git switch -q "$TRY"
  git merge --no-edit -q origin/main
  echo "update: $TRY has origin/main ($(git log -1 --format=%h origin/main))"
else
  git switch -q main
  git merge --ff-only -q origin/main
  echo "update: main at $(git log -1 --format=%h)"
fi

for n in "${prs[@]}"; do
  git fetch -q origin "pull/$n/head"
  if git merge --no-edit -q FETCH_HEAD; then
    echo "update: merged PR #$n"
  else
    git merge --abort || true
    echo "update: PR #$n conflicts; skipped" >&2
  fi
done

[[ $build -eq 0 ]] || "$ROOT/tools/build.sh"
