#!/usr/bin/env bash
# The leak guard's self-test, as a ctest (label packaging).
set -euo pipefail
exec bash "$(dirname "${BASH_SOURCE[0]}")/kit-leak-guard.sh" --test
