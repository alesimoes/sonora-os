#!/usr/bin/env bash
# Keeps drum hits out of the repository and out of what we ship (ADR-0400
# section 2). A kit is audio its user cut from a recording, often somebody
# else's: it stays on that person's machine. A kit is found by its extension
# and, renamed, by the "askt" chunk every kit file carries.
#
#   tools/kit-leak-guard.sh --diff BASE      files this branch adds or changes:
#                                            no kit, and no audio but the
#                                            generated golden renders
#   tools/kit-leak-guard.sh --tree DIR       a staged tree: no kit
#   tools/kit-leak-guard.sh --archive F...   the names in a .deb or .tar.gz
#   tools/kit-leak-guard.sh --test           self-test on throw-away trees
#
# Exit 0 clean, 1 with every file found, 2 usage or an archive it cannot read.
set -euo pipefail

SELF="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/$(basename "${BASH_SOURCE[0]}")"

lower() { printf '%s' "$1" | tr '[:upper:]' '[:lower:]'; }

kit_name() {
  case "$(lower "$1")" in
    *.askit | *.askit.* | */drum-kits/*) return 0 ;;
  esac
  return 1
}

audio_name() {
  case "$(lower "$1")" in
    *.wav | *.wave | *.bwf | *.rf64 | *.aif | *.aiff | *.flac | *.mp3 | *.ogg | *.opus | *.m4a | *.caf) return 0 ;;
  esac
  return 1
}

# RIFF at the start and the chunk's id in the head, where kits are written.
kit_bytes() {
  [ "$(head -c 4 "$1" | tr -d '\0')" = RIFF ] || return 1
  [ "$(head -c 70000 "$1" | LC_ALL=C grep -a -c 'askt')" != 0 ]
}

found=0
report() {
  echo "kit-leak-guard: $1" >&2
  found=1
}

check_diff() {
  local base="$1" list f
  list="$(mktemp)"
  if ! git -c core.quotePath=false diff --name-only --diff-filter=ACMR "$base"...HEAD >"$list"; then
    rm -f "$list"
    echo "kit-leak-guard: cannot compare with $base" >&2
    exit 2
  fi
  while IFS= read -r f; do
    if kit_name "$f"; then
      report "$f is a drum kit: kits are never committed"
    elif [ -f "$f" ] && kit_bytes "$f"; then
      report "$f holds a drum kit under another name"
    elif audio_name "$f"; then
      case "$f" in
        plugins/native/*/tests/golden/*.wav | interchange/tests/fixtures/aaf/res/*.wav) ;;
        *) report "$f is audio: recordings are never committed" ;;
      esac
    fi
  done <"$list"
  rm -f "$list"
}

check_tree() {
  local dir="$1" list f
  [ -d "$dir" ] || { echo "kit-leak-guard: no folder $dir" >&2; exit 2; }
  list="$(mktemp)"
  find "$dir" -type f >"$list"
  while IFS= read -r f; do
    if kit_name "$f" || kit_bytes "$f"; then report "$f is a drum kit: kits are never packaged"; fi
  done <"$list"
  rm -f "$list"
}

check_archive() {
  local list f
  list="$(mktemp)"
  case "$1" in
    *.deb) dpkg-deb --fsys-tarfile "$1" | tar -tf - >"$list" || { rm -f "$list"; exit 2; } ;;
    *) tar -tf "$1" >"$list" || { rm -f "$list"; exit 2; } ;;
  esac
  while IFS= read -r f; do
    if kit_name "$f"; then report "$1 contains $f: kits are never packaged"; fi
  done <"$list"
  rm -f "$list"
}

self_test() {
  local t bad=0
  t="$(mktemp -d)"
  # shellcheck disable=SC2064
  trap "rm -rf '$t'" EXIT
  want() { # label, expected exit, arguments
    local label="$1" expected="$2" rc=0
    shift 2
    (cd "$t/repo" && bash "$SELF" "$@") >/dev/null 2>&1 || rc=$?
    [ "$rc" = "$expected" ] || { echo "kit-leak-guard: self-test: $label: exit $rc, expected $expected" >&2; bad=1; }
  }
  mkdir -p "$t/repo" "$t/clean/usr/share" "$t/named" "$t/renamed" "$t/folder/usr/share/drum-kits"
  g() { git -C "$t/repo" -c user.name=t -c user.email=t@t -c commit.gpgsign=false "$@" >/dev/null; }
  g init
  g commit --allow-empty -m base
  g tag base
  commit() { # path, contents
    g checkout -q --detach base
    mkdir -p "$t/repo/$(dirname "$1")"
    printf '%b' "$2" >"$t/repo/$1"
    g add -f -- "$1"
    g commit -m "$1"
  }
  commit src/kit_file.cpp 'const char* id = "askt";\n'
  want "source that names the chunk" 0 --diff base
  commit kits/one.askit 'RIFF'
  want "a kit" 1 --diff base
  commit docs/picture.bin 'RIFF\0000\0000\0000\0000WAVEaskt'
  want "a renamed kit" 1 --diff base
  commit samples/hit.WAV 'RIFF'
  want "a recording" 1 --diff base
  commit plugins/native/eq/tests/golden/eq-48000.wav 'RIFF'
  want "a golden render" 0 --diff base
  want "a base that does not exist" 2 --diff nowhere

  echo text >"$t/clean/usr/share/a.txt"
  echo x >"$t/named/a.askit"
  printf 'RIFF....WAVEaskt' >"$t/renamed/a.dat"
  echo x >"$t/folder/usr/share/drum-kits/a"
  want "a clean tree" 0 --tree "$t/clean"
  want "a kit in a tree" 1 --tree "$t/named"
  want "a renamed kit in a tree" 1 --tree "$t/renamed"
  want "a kit folder in a tree" 1 --tree "$t/folder"
  tar -czf "$t/clean.tar.gz" -C "$t/clean" .
  tar -czf "$t/named.tar.gz" -C "$t/named" .
  want "a clean archive" 0 --archive "$t/clean.tar.gz"
  want "a kit in the second archive" 1 --archive "$t/clean.tar.gz" "$t/named.tar.gz"
  want "no such archive" 2 --archive "$t/none.tar.gz"
  want "no arguments" 2
  [ "$bad" = 0 ] || exit 1
  echo "kit-leak-guard: self-test ok"
}

case "${1:-}" in
  --diff) [ $# -eq 2 ] || { echo "usage: $0 --diff BASE" >&2; exit 2; }; check_diff "$2" ;;
  --tree) [ $# -eq 2 ] || { echo "usage: $0 --tree DIR" >&2; exit 2; }; check_tree "$2" ;;
  --archive)
    shift
    [ $# -ge 1 ] || { echo "usage: $0 --archive FILE..." >&2; exit 2; }
    for a in "$@"; do check_archive "$a"; done
    ;;
  --test) self_test ;;
  *) sed -n '2,15p' "$0" | sed 's/^# \{0,1\}//' >&2; exit 2 ;;
esac
exit "$found"
