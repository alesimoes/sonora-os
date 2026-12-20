#!/usr/bin/env bash
# Installs the .deb in throwaway containers (default debian:trixie),
# checks the result, purges it, checks again. Nightly only, not a ctest.
#
#   tools/test-deb-container.sh dist/sonora_1.0_amd64.deb
#
# SONORA_DEB_IMAGES="ubuntu:24.04" picks the images. Ubuntu 24.04 is not in the
# default: the CI package is built in trixie (Qt 6.8), Ubuntu has Qt 6.4.
#
# Exit 77 (skip) when docker or the .deb is missing; 1 on a failed check.
set -euo pipefail

deb="${1:-}"
if ! command -v docker >/dev/null || ! docker info >/dev/null 2>&1; then
  echo "test-deb-container: docker is not available; skipped"
  exit 77
fi
if [[ -z "$deb" || ! -f "$deb" ]]; then
  echo "test-deb-container: no .deb at '${deb}'; skipped (pass the path as the argument)"
  exit 77
fi
deb="$(readlink -f "$deb")"

# Runs inside the container as root.
inner="$(mktemp)"
trap 'rm -f "$inner"' EXIT
cat > "$inner" <<'INNER'
set -eu
fail=0
bad() { echo "FAIL: $*" >&2; fail=1; }
LIM=/etc/security/limits.d/95-sonora-audio.conf
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
useradd -m tester
# As `sudo apt install` does: postinst reads SUDO_USER.
SUDO_USER=tester apt-get install -y -qq ./sonora.deb

test -x /usr/bin/sonora || bad "launcher missing"
test -x /usr/bin/sonora-engine || bad "engine missing"
id -nG tester | tr ' ' '\n' | grep -qx audio || bad "tester not in audio"
cmp -s "$LIM" /usr/share/sonora/audio-stack/limits-audio.conf || bad "limits file differs from the shipped source"
# The engine has no --version flag: a missing shared library is the failure
# an install must not leave. (Lintian runs in the CI build job, `--fail-on error`.)
if ldd /usr/bin/sonora-engine | grep -q "not found"; then
  ldd /usr/bin/sonora-engine | grep "not found" >&2
  bad "sonora-engine has unresolved libraries"
fi
# The .sonora file type (system.install.file_association).
test -f /usr/share/mime/packages/org.sonora.Sonora.xml || bad "mime package missing"
test -f /usr/share/icons/hicolor/scalable/mimetypes/application-x-sonora.svg || bad "mime icon missing"
grep -q '^MimeType=application/x-sonora;' /usr/share/applications/org.sonora.Sonora.desktop || bad "desktop entry has no MimeType"
grep -q '^Exec=sonora %f' /usr/share/applications/org.sonora.Sonora.desktop || bad "desktop entry Exec has no %f"
if command -v xdg-mime >/dev/null; then
  echo '{}' > /tmp/x.sonora
  test "$(xdg-mime query filetype /tmp/x.sonora)" = application/x-sonora || bad "xdg-mime does not know .sonora"
fi
# The agent's tool server, from the installed paths. No engine runs here:
# listing the tools needs only the schemas.
SSP=/usr/share/sonora/ssp/v1
test -x /usr/bin/sonora-agent-tools || bad "sonora-agent-tools missing"
test -x /usr/bin/sonora-analyze || bad "sonora-analyze missing beside sonora-agent-tools"
test -f "$SSP/coverage.json" || bad "ssp coverage.json missing"
test -f /usr/share/doc/sonora/connect-claude-code.md || bad "connect guide missing"
listed=$(printf '%s\n' '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}' \
    '{"jsonrpc":"2.0","id":2,"method":"tools/list"}' |
  /usr/bin/sonora-agent-tools --schemas "$SSP" --endpoint /nonexistent/engine.sock) ||
  bad "sonora-agent-tools did not run"
echo "$listed" | grep -q '"version":"ssp/1"' || bad "no ssp/1 handshake"
echo "$listed" | grep -q '"name":"agent_begin"' || bad "tools/list has no agent_begin"
/usr/bin/sonora-agent-tools --print-mcp-config claude --schemas "$SSP" |
  grep -q '"command": "/usr/bin/sonora-agent-tools"' || bad "printed config names another binary"
apt-get purge -y -qq sonora
test ! -e "$LIM" || bad "limits file survived purge"
test ! -e /usr/share/mime/packages/org.sonora.Sonora.xml || bad "mime package survived purge"
test -d /home/tester || bad "purge touched /home/tester"
id -nG tester | tr ' ' '\n' | grep -qx audio || bad "purge removed the group membership"
exit "$fail"
INNER

rc=0
for image in ${SONORA_DEB_IMAGES:-debian:trixie}; do
  echo "== $image"
  if docker run --rm -v "$deb:/sonora.deb:ro" -v "$inner:/inner.sh:ro" "$image" \
      bash -c 'cp /sonora.deb /root/sonora.deb && cd /root && bash /inner.sh'; then
    echo "== $image: ok"
  else
    echo "== $image: FAILED" >&2
    rc=1
  fi
done
exit "$rc"
