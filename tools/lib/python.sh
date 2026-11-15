#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Source me. find_python prints a Python 3 that really runs. On Windows
# `python3` can be the Microsoft Store stub: on PATH, but it fails, so each
# candidate is run, not just looked up.
find_python() {
  local p
  for p in python3 python py; do
    if command -v "$p" >/dev/null 2>&1 &&
      "$p" -c 'import sys; sys.exit(sys.version_info < (3, 7))' >/dev/null 2>&1; then
      echo "$p"; return 0
    fi
  done
  echo "no working Python 3.7+ found (tried python3, python, py)" >&2
  return 1
}

# plan_field FILE EXPR: evaluate EXPR on the parsed JSON `d`; fails loudly.
# EXPR is eval-ed: pass a constant written in the script, never external text.
plan_field() {
  local py
  py="$(find_python)" || return 1
  "$py" -c 'import json,sys; d=json.load(open(sys.argv[1])); print(eval(sys.argv[2]))' "$1" "$2"
}
