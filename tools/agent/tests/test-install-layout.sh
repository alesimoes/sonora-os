#!/usr/bin/env bash
# The package's view of sonora-agent-tools: install this directory's rules
# into a scratch prefix and start the installed binary on the installed
# schemas. A schema or file the install rules miss fails here, on the PR,
# not in the nightly package.
#
#   test-install-layout.sh CMAKE AGENT_BINARY_DIR SERVER_BINARY
set -euo pipefail

cmake="$1" build="$2"
[[ -x "$3" ]] || { echo "install-layout: $3 is not built" >&2; exit 1; }
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
stage="$(readlink -f "$stage")"

DESTDIR='' "$cmake" --install "$build" --prefix "$stage" >/dev/null

server="$stage/bin/sonora-agent-tools"
ssp="$stage/share/sonora/ssp/v1"
test -x "$server"
test -f "$ssp/coverage.json"
test ! -e "$ssp/examples"
test ! -e "$ssp/proposed"
test -f "$stage/share/doc/sonora/connect-claude-code.md"

listed="$(printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}' \
    '{"jsonrpc":"2.0","id":2,"method":"tools/list"}' |
  "$server" --schemas "$ssp" --endpoint "$stage/no-engine.sock")"
grep -q '"version":"ssp/1"' <<<"$listed"
grep -q '"name":"agent_begin"' <<<"$listed"

config="$("$server" --print-mcp-config claude --schemas "$ssp" 2>/dev/null)"
grep -qF "\"$server\"" <<<"$config"
grep -qF "\"$ssp\"" <<<"$config"
grep -qF '<your-launch-token-here>' <<<"$config"
echo "install-layout: ok"
