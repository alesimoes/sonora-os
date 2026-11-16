#!/usr/bin/env bash
# tools/daemon-service.sh against temporary directories and a stub
# systemctl: the unit is rendered with the root, python and env file; install
# writes the env file and reloads, and never enables or starts anything.
set -uo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
fail=0
check() { if (($1 == 0)); then echo "ok   $2"; else echo "FAIL $2"; fail=1; fi; }  # RC NAME

mkdir -p "$tmp/bin" "$tmp/root/tools"
printf '#!/bin/sh\necho "$*" >>"%s/systemctl.log"\n' "$tmp" >"$tmp/bin/systemctl"
chmod +x "$tmp/bin/systemctl"
touch "$tmp/root/tools/supervisor.py"
export SONORA_SYSTEMD_USER_DIR="$tmp/units" SONORA_CONFIG_DIR="$tmp/conf" SONORA_SYSTEMCTL="$tmp/bin/systemctl"
svc="$ROOT/tools/daemon-service.sh"

"$svc" render --root "$tmp/root" >"$tmp/unit"; rc=$?
r=0; { ((rc == 0)); } || r=1; check $r "render exits 0"
r=0; { ! grep -q @ "$tmp/unit"; } || r=1; check $r "no placeholder left"
r=0; { grep -qx "ExecStart=$(command -v python3) $tmp/root/tools/supervisor.py --root $tmp/root" "$tmp/unit"; } || r=1; check $r "runs the watchdog on the root"
r=0; { grep -qx "Restart=on-failure" "$tmp/unit"; } || r=1; check $r "restarts on failure"
r=0; { grep -qx "StandardOutput=append:$tmp/root/.harness/supervisor.out.log" "$tmp/unit"; } || r=1; check $r "log file under .harness"
r=0; { grep -qx "EnvironmentFile=$tmp/conf/orchestrator.env" "$tmp/unit"; } || r=1; check $r "env file"

"$svc" install --root "$tmp/root" >"$tmp/out"; rc=$?
r=0; { ((rc == 0)); } || r=1; check $r "install exits 0"
r=0; { [[ -f "$tmp/units/sonora-orchestrator.service" ]]; } || r=1; check $r "unit written"
r=0; { grep -qx "SONORA_ORCH_STATUS=$tmp/root/planning/orchestrator/status.json" "$tmp/conf/orchestrator.env"; } || r=1; check $r "status path for the dashboard"
r=0; { grep -qE "^SONORA_BUILD_MODE=(native|docker)$" "$tmp/conf/orchestrator.env"; } || r=1; check $r "build mode pinned"
r=0; { grep -q "^PATH=$HOME/.local/bin:" "$tmp/conf/orchestrator.env"; } || r=1; check $r "PATH has ~/.local/bin"
r=0; { [[ "$(cat "$tmp/systemctl.log")" == "--user daemon-reload" ]]; } || r=1; check $r "only daemon-reload, never enable/start"
r=0; { grep -q "systemctl --user enable --now sonora-orchestrator.service" "$tmp/out"; } || r=1; check $r "prints the enable command"
"$svc" uninstall >/dev/null; rc=$?
r=0; { ((rc == 0)) && [[ ! -e "$tmp/units/sonora-orchestrator.service" && ! -e "$tmp/conf/orchestrator.env" ]]; } || r=1; check $r "uninstall removes the files"
"$svc" install --root "$tmp/nowhere" >/dev/null 2>&1; rc=$?
r=0; { ((rc == 2)); } || r=1; check $r "refuses a root without the harness"
((fail)) && exit 1
echo "test-daemon-service: all passed"
