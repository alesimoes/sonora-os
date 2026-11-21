#!/bin/sh
# Sonora never reads, copies or stores the Claude CLI's credentials or tokens
# (ADR-0332, owner 2026-11-21): no code of ours names its credential file.
# Docs and this scan are exempt; code under these trees is not.
set -eu
root="${1:?repository root}"
hits=$(grep -rnI -e '\.credentials' \
    --include='*.c' --include='*.cc' --include='*.cpp' --include='*.h' --include='*.hpp' \
    --include='*.py' --include='*.qml' --include='*.js' \
    "$root/assistant" "$root/ui" "$root/engine" "$root/common" "$root/plugins" \
    2>/dev/null || true)
if [ -n "$hits" ]; then
    echo "code names the Claude credential file:"
    echo "$hits"
    exit 1
fi
echo "assistant_no_credentials: ok"
