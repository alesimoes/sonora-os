#!/usr/bin/env bash
# The orchestrator as a systemd --user service on a native Linux host
# (tools/systemd/sonora-orchestrator.service). Writes files only: it never
# enables, starts or stops the service; the owner does that with the
# commands `install` prints.
#
#   tools/daemon-service.sh install [--root DAEMON_CHECKOUT]
#   tools/daemon-service.sh render  [--root DAEMON_CHECKOUT]   unit on stdout
#   tools/daemon-service.sh uninstall                            removes the files
#
# --root defaults to the daemon's checkout tools/dashboard-up.sh reads
# (<main>/.claude/worktrees/agent-a7018d355a2572f2a) when it exists, else the
# main checkout. The environment file ${XDG_CONFIG_HOME:-~/.config}/sonora/
# orchestrator.env holds the root, the status.json path (the dashboard reads
# it too), the build mode pinned at install time, the claude CLI and a PATH
# with ~/.local/bin (a user service gets none of the login shell's PATH).
# Windows keeps its own start (Task Scheduler running tools/supervisor.py).
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=tools/lib/build-mode.sh
. "$HERE/lib/build-mode.sh"
UNIT=sonora-orchestrator.service
# The overrides are for tools/test-daemon-service.sh.
UNIT_DIR="${SONORA_SYSTEMD_USER_DIR:-${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user}"
CONF_DIR="${SONORA_CONFIG_DIR:-${XDG_CONFIG_HOME:-$HOME/.config}/sonora}"
ENVFILE="$CONF_DIR/orchestrator.env"
SYSTEMCTL="${SONORA_SYSTEMCTL:-systemctl}"

default_root() {
  local main="${HERE%/tools}"
  main="${main%%/.claude/worktrees/*}"
  local daemon="$main/.claude/worktrees/agent-a7018d355a2572f2a"
  if [[ -f "$daemon/tools/orchestrator.py" ]]; then echo "$daemon"; else echo "$main"; fi
}

render() {  # ROOT
  local py
  py="$(command -v python3)" || { echo "error: python3 not found" >&2; exit 1; }
  sed -e "s|@ROOT@|$1|g" -e "s|@PYTHON@|$py|g" -e "s|@ENVFILE@|$ENVFILE|g" \
    "$HERE/systemd/$UNIT"
}

write_env() {  # ROOT
  local claude
  claude="$(PATH="$HOME/.local/bin:$PATH" command -v claude || true)"
  mkdir -p "$CONF_DIR"
  {
    echo "# Written by tools/daemon-service.sh install; re-run it to change."
    echo "SONORA_ORCH_ROOT=$1"
    echo "SONORA_ORCH_STATUS=$1/planning/orchestrator/status.json"
    echo "SONORA_BUILD_MODE=$(build_mode)"
    [[ -z "$claude" ]] || echo "SONORA_CLAUDE=$claude"
    echo "PATH=$HOME/.local/bin:/usr/local/bin:/usr/bin:/bin"
  } >"$ENVFILE"
}

cmd="${1:-}"; shift || true
root=""
while (($#)); do
  case "$1" in
    --root) root="$2"; shift ;;
    *) echo "usage: $0 install|render|uninstall [--root DIR]" >&2; exit 2 ;;
  esac
  shift
done
[[ "$(uname -s)" == Linux ]] || { echo "error: systemd service is Linux only; Windows uses Task Scheduler" >&2; exit 2; }
root="$(cd "${root:-$(default_root)}" 2>/dev/null && pwd)" || { echo "error: no such directory: $root" >&2; exit 2; }
[[ -f "$root/tools/supervisor.py" ]] || { echo "error: $root is not a checkout with tools/supervisor.py" >&2; exit 2; }

case "$cmd" in
  render) render "$root" ;;
  install)
    mkdir -p "$UNIT_DIR" "$root/.harness"
    write_env "$root"
    render "$root" >"$UNIT_DIR/$UNIT"
    "$SYSTEMCTL" --user daemon-reload
    echo "installed $UNIT_DIR/$UNIT (root $root), environment $ENVFILE"
    echo "not enabled or started. To start it now and at every login:"
    echo "  systemctl --user enable --now $UNIT"
    echo "  loginctl enable-linger \"\$USER\"   # keep it running while logged out"
    echo "status: systemctl --user status $UNIT; logs: $root/.harness/supervisor.out.log,"
    echo "  $root/.harness/daemon.out.log, $root/.harness/supervisor.log"
    ;;
  uninstall)
    rm -f "$UNIT_DIR/$UNIT" "$ENVFILE"
    "$SYSTEMCTL" --user daemon-reload
    echo "removed $UNIT and $ENVFILE (a running service keeps running until stopped)"
    ;;
  *) echo "usage: $0 install|render|uninstall [--root DIR]" >&2; exit 2 ;;
esac
