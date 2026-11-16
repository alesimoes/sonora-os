# ADR-0118 — Kiosk: what is left of ADR-0010, and the gate for turning it on by default

Status: accepted (architect, 2026-11-08); decision 3 amended by the owner
2026-11-15 (see the note at the end)

## Summary
ADR-0010's display stack is on main behind `sonora.gui` (#208, #217, #241,
#285, #306, #314, #398). The item `system.image.kiosk` closes on two
deliverables: the smoketest asserts the UI is really running, and the default
flip (compositor without `sonora.gui`) has a written, mechanical gate. The
flip itself is not made here.

## Context
The smoketest's `sonora-ui.service` check passes if the unit is missing, and
the `sonora.gui` branch never asserts `sonora-ui` active (#217 review). A
kiosk that silently never started would pass the boot test, and the operator
would find a bare tty instead of a screen. The QEMU checks (`--gui`,
`--gui-broken`) exist in `tools/test-boot-qemu.sh` but have never run: the
authoring hosts have no `/dev/kvm`.

## Decision
1. Under `sonora.gui` and without `sonora.expect_fallback`, `sonora-smoketest`
   FAILS if `sonora-ui.service` or `sonora-compositor.service` is absent
   (`LoadState=not-found`) or not active. Under `sonora.expect_fallback` it
   FAILS unless `sonora-session.service` is active and
   `/run/sonora-display-failed` exists. Without `sonora.gui`, unchanged.
2. `tools/test-image-config.sh` gains a static check that the smoketest
   contains these assertions and that all three units exist, so the check
   cannot rot without CI noticing.
3. Default flip gate. The compositor's `ConditionKernelCommandLine=sonora.gui`
   is removed (and `sonora-session` made the fallback only) in one later PR,
   and only when a recorded `test-boot-qemu.sh --gui` AND `--gui-broken` run
   passes on a host with KVM, with first-frame time and ISO size in the PR.
   Until then the image boots as today. Why: a wrong default leaves every
   stick without a usable console, and losing the screen before a take is the
   failure the fallback exists for.

## Rationale
Failing loudly at start-up beats degrading silently. The flip is the one
hard-to-undo step, so it waits for evidence, not for time.

## Consequences
- The item ships as a partial PR: the QEMU runs and the flip are KVM-host
  work, listed as unverified and kept as the open BACKLOG line "Stage 1 QEMU
  checks".
- ADR-0010 Unverified items 1, 3, 5, 6, 8 stay with the researcher.

## Unverified
Boot time with the stack, labwc renderer on QEMU `-vga std`, and the logind
session from a system unit. Measurement: `test-boot-qemu.sh --gui` on KVM.

## Alternatives rejected
- Flip the default now: no real boot has ever run it.
- Add a new QEMU harness: `test-boot-qemu.sh` already has both modes; the gap
  is a host, not a script.
- Drop the assertion and rely on the QEMU run: the PR gate never boots QEMU.

## Amendment 2026-11-15 (owner): the default is flipped

The owner booted the day's stick on real hardware and landed in text mode:
the kiosk was opt-in, and nobody at a recording machine edits a kernel
command line. Decision 3's gate is overridden; the flip is made without the
recorded KVM runs.

1. The display stack is the default boot. Its units carry
   `ConditionKernelCommandLine=!sonora.nogui`; `sonora-session.service` runs
   only under `sonora.nogui` or after the display fallback (unchanged: five
   failures in 60 s, or the UI's exit 3). `sonora.gui` is accepted and inert.
2. Boot menus: the first entry boots the display stack; a second, text-mode
   and safe entry passes `sonora.nogui nomodeset` (live-build's fail-safe
   entry on the stick, "Sonora text mode" in `grub-ab.cfg` when installed).
3. The kiosk UI is a client of the real engine (`sonora-engine.service`),
   never `--demo` or the fake engine, so a take can be recorded from it.
4. The boot path does not wait for an audio interface: `--wait-for-inputs 60`
   is gone from the engine launcher and the session unit. The engine starts
   at once with whatever device is present, or none, and the card is chosen
   inside Sonora. Until the engine's run-time device selection lands, an
   interface that enumerates after the onboard fallback is named on screen
   and needs an engine restart; several devices with none named still exit
   the engine (a restart loop), as they did after the 60 s wait before.
5. The smoketest expects the display stack unless `sonora.nogui`, and fails
   if `sonora-engine.service` restarted; `tools/test-boot-qemu.sh` boots the
   kiosk by default, `--nogui` for text mode, `--gui-broken` for the fallback.

Still unverified: the two QEMU runs on KVM (the nightly's), and a real
hardware boot of this image.
