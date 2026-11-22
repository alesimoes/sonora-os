#!/usr/bin/env bash
# The ADR-0010 stage 1 QEMU checks, the half that needs neither an ISO nor
# /dev/kvm: every check the ADR lists for the QEMU boots must be asserted by
# sonora-smoketest, and every QEMU script must pass the kernel parameters its
# mode needs. A renamed assertion or a dropped parameter would otherwise show
# up only after a 30-50 minute ISO build, or never (the KVM boots are owner-run:
# planning/FINAL-ACCEPTANCE.md; the TCG default boot runs in nightly-boot.yml).
#
#   tools/test-stage1-qemu.sh      the static checks (the only mode)
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SMOKE="$ROOT/iso/config/includes.chroot/usr/local/bin/sonora-smoketest"
BOOT="$ROOT/tools/test-boot-qemu.sh"
VCARD="$ROOT/tools/test-virtualcard-qemu.sh"
fail=0
bad() { echo "FAIL: $*" >&2; fail=1; }
has() { # file, fixed string, description
  grep -qF -- "$2" "$1" || bad "$3 ($(basename "$1") lacks: $2)"
}
for f in "$SMOKE" "$BOOT" "$VCARD" "$ROOT/iso/auto/config"; do
  [[ -f "$f" ]] || { echo "FAIL: missing $f" >&2; exit 1; }
done

# ADR-0010 "QEMU smoke-test checks": first frame, kill -9 of UI and labwc,
# repeated UI failure ends on tty1 with the session.
has "$SMOKE" 'check "UI logged its first frame"' "time to the first frame"
has "$SMOKE" 'kill_and_recover sonora-ui.service "kill -9 of the UI"' "UI kill recovery"
has "$SMOKE" 'kill_and_recover sonora-compositor.service "kill -9 of labwc"' "labwc kill recovery"
has "$SMOKE" 'check "tty1 is the foreground VT"' "fallback ends on tty1"
has "$SMOKE" 'check "sonora-compositor.service stopped after fallback"' "fallback stops the display"
has "$SMOKE" 'sonora.break_ui' "break_ui parameter"
has "$SMOKE" 'sonora.expect_fallback' "expect_fallback parameter"
has "$SMOKE" 'sonora.nogui' "nogui parameter"

# Each boot mode of test-boot-qemu.sh maps to its kernel parameter.
has "$BOOT" '--nogui) QEMU_APPEND_EXTRA="sonora.nogui' "--nogui mode"
has "$BOOT" '--gui-broken) QEMU_APPEND_EXTRA="sonora.break_ui' "--gui-broken mode"

# The GUI is the default boot, so a test that drives the engine itself (the
# virtual card: its own engine on snd-dummy) must ask for text mode.
if ! grep -E '^export QEMU_APPEND_EXTRA=.*sonora\.virtualcard' "$VCARD" |
     grep -q 'sonora\.nogui'; then
  bad "test-virtualcard-qemu.sh does not pass sonora.nogui with sonora.virtualcard"
fi
# The shipped default must not carry sonora.nogui (it is the text-mode entry).
if grep -E -- '--bootappend-live "' "$ROOT/iso/auto/config" | grep -q 'sonora\.nogui'; then
  bad "iso/auto/config bootappend-live carries sonora.nogui: the default boot would be text mode"
fi
[[ "$fail" == 0 ]] && echo "ok: stage 1 QEMU checks and boot parameters are in step"
exit "$fail"
