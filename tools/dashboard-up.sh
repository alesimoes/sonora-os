#!/usr/bin/env bash
# Starts the local agent dashboard (http://127.0.0.1:8765/) when nothing is
# listening there yet, detached so it outlives the session. Called by the
# SessionStart hook; safe to run any number of times.
#
#   SONORA_DASH_AGENTS   agents label file (default ~/.claude/dashboard-agents.json)
#   SONORA_ORCH_STATUS   orchestrator status.json (default: ~/.config/sonora/orchestrator.env,
#                        else the live daemon's worktree)
set -u
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# An agent's session runs this from its own worktree (<main>/.claude/worktrees/
# <daemon>/.claude/worktrees/<task>); the daemon's status lives under the main
# checkout. Rooting here made agents start a dashboard reading a status.json
# that does not exist, and it showed the daemon as off (2026-11-08).
root="${root%%/.claude/worktrees/*}"
port=8765

if curl -s -o /dev/null --max-time 2 "http://127.0.0.1:$port/"; then
  exit 0
fi
# Ubuntu ships python3 only; a bare `python` left the dashboard off there.
# shellcheck source=tools/lib/python.sh
. "$root/tools/lib/python.sh"
py="$(find_python 2>/dev/null)" || { echo "dashboard-up: no python" >&2; exit 0; }

agents="${SONORA_DASH_AGENTS:-$HOME/.claude/dashboard-agents.json}"
orch_default="$root/.claude/worktrees/agent-a7018d355a2572f2a/planning/orchestrator/status.json"
# A native Linux host's service records the daemon's checkout there
# (tools/daemon-service.sh install); it wins over the old default path.
envfile="${XDG_CONFIG_HOME:-$HOME/.config}/sonora/orchestrator.env"
if [ -z "${SONORA_ORCH_STATUS:-}" ] && [ -f "$envfile" ]; then
  SONORA_ORCH_STATUS="$(sed -n 's/^SONORA_ORCH_STATUS=//p' "$envfile" | tail -1)"
fi
export SONORA_ORCH_STATUS="${SONORA_ORCH_STATUS:-$orch_default}"
orch_status_posix="$SONORA_ORCH_STATUS"
log="${TMPDIR:-/tmp}/sonora-dashboard.log"

if command -v cygpath >/dev/null 2>&1; then
  agents="$(cygpath -w "$agents")"
  SONORA_ORCH_STATUS="$(cygpath -w "$SONORA_ORCH_STATUS")"
fi
# Serve the code from the daemon's checkout: it follows main (self-update),
# while the main checkout may sit on any old branch. Starting from the main
# checkout brought the old dashboard back over the console (2026-11-08).
app="$(dirname "$(dirname "$(dirname "$orch_status_posix")")")"
[ -f "$app/tools/dashboard.py" ] || app="$root"
cd "$app" || exit 0
nohup "$py" tools/dashboard.py --port "$port" --agents "$agents" >"$log" 2>&1 &
echo "dashboard: http://127.0.0.1:$port/ (started)"
