# ADR-0237 - A Reconfigure excuses a plug-in slot's misses until its new plan lands

- Status: Accepted
- Date: 2026-11-14
- Item: `plugins.host.oop.r1114` (the M4 flag; open part L6, see Consequences)
- Amends: ADR-0012 (plugin hosting, M9) section 5.4 "Plan swaps", by a new
  rule for the miss streak of a slot whose host is paused for a Reconfigure
- Relates to: ADR-0012 section 5.3 and 5.4 (slot epochs and generations),
  ADR-0213 (a holder serviced every turn), `contracts/plugin` ("Reconfigure",
  "Latency"); commits caabe210 and 296f5930 on `sub/plugins.host.oop.r1114/excused`

## Context

A Reconfigure is the control thread's order to a plug-in host to re-activate
its plug-ins, for example after a latency change (ADR-0012 section 5.4,
"Latency changes"). While the host does that it stops answering the audio
thread's blocks. Before this decision every missed block counted toward the
8-miss removal of the slot (ADR-0012 section 5.4, section 3). So a host that
paused for a legitimate reason could be taken for a hung one and removed
mid-edit. The audio thread must still never wait for it, and a missed block
still plays silence and fades in (section 3). Only the removal has to be
held off, and only for the pause that was asked for.

The audio thread cannot take a lock or read the control thread's bookkeeping,
so the excuse has to be one word it can read with an atomic load, written by
the control thread before it sends the Reconfigure command.

## Decision

**A Reconfigure excuses the slot's misses from the removal streak until a
plan newer than the excuse arrives, or the host is killed.**

1. **The excuse is one atomic word per slot.** `HostChannel` gets
   `excused` (`std::atomic<uint64_t>`): `0`, or `kExcusedBit | latency_generation`,
   where `kExcusedBit` is bit 32. One word, so the audio thread's set and
   clear and the control thread's clear on a kill never see half of it.
2. **The control thread sets it, before the Reconfigure.** `PluginClient::excuse(slot,
   channel_generation, latency_generation)` is the RtCommand sent before the
   Reconfigure (`contracts/plugin`, "Reconfigure"). It is one atomic store,
   callable from anywhere. It does nothing when the slot has moved on to
   another generation (the epoch rule of section 5.4 applies, so a late
   command never excuses a different host).
3. **The audio thread counts, does not remove, while excused.** A missed
   block of an excused slot still fades to silence and still counts in
   `misses`, and also in a new `excused_misses`. It does not advance the
   8-miss removal.
4. **The excuse ends with a plan, not a message.** The audio thread clears
   the word when it processes a plan whose `InsertChainRef.latency_generation`
   is newer than the excuse's (serial arithmetic on the 32-bit generation,
   so a wrapped generation is still newer). The plan is what carries the
   new latency figure, so the excuse ends with the plan the host's new
   figure produced, not with the Reconfigured message alone.
5. **The control thread bounds the wait.** `HostProcess::reconfigure_overdue(now_ms)`
   sets its deadline on the first pump after the Reconfigure. A Reconfigure
   still unanswered after `kReconfigureTimeoutMs` makes `pump()` return false:
   the host is hung, and its owner kills it.
6. **A kill ends the excuse.** `PluginClient::end_excuse(slot)` clears the word
   on a kill in `replace()` and `poll_parked()`, so a killed host never leaves a
   slot excused. The next host on that slot starts with the word at zero
   (per-session state resets on open).
7. **The latency figure is read under its generation.** `HostProcess::latency_generation()`
   returns the generation the figure was read under. A `Reconfigured` that
   keeps the figure but moves its generation still makes the owner build a
   plan, so the excuse ends with that plan.

The audio thread's only new reads are one atomic load and one comparison per
slot per plan. It takes no lock and allocates nothing.

## Rationale

- **Removal is the only thing an excuse may suppress.** Silence, the fade and
  the miss counters stay, so an operator still sees a paused host and the
  audio stays clean. Only the decision to remove it is deferred, and only
  for the pause that was asked for.
- **Ending on a plan, not on a message, keeps the audio thread honest.** The
  message says the host has re-activated; the plan says the engine is using
  the new figure. Ending on the message would let a plan built from the old
  alignment run without an excuse, and removal could follow a legitimate
  pause.
- **A timeout bounds the excuse.** Without the bound, a host that never answers
  would be excused forever and never removed. The deadline is set on the
  control thread, where a clock is allowed; the audio thread never reads a
  clock.
- **One word, one store.** Splitting the flag and its generation into two
  atomics would let the audio thread see a new flag with an old generation. A
  single 64-bit word rules that out. The word is a `std::atomic<uint64_t>`;
  whether it is lock-free on each target is for the build to confirm, not
  this ADR (see Unverified).

## Consequences

- `HostChannel` gains `excused`; `PlanNode`-side nothing changes shape beyond
  reading `latency_generation` from the `InsertChainRef`. The stats struct
  gains `excused_misses`. Both are additive; the wire and the layout version
  of ADR-0012 section 5.5 are unchanged.
- A paused host is removed later than before by at most `kReconfigureTimeoutMs`
  plus one plan swap. A host that really hangs is still removed, at the
  timeout.
- `kHostWakeEnabled` stays `false`; the excuse does not change the wake gate
  of ADR-0012 section 1.
- **L6 (sandbox) is decided in the dated section below; hardening that needs
  no hardware run is implemented, the rest stays open (item stays open).**

## Amendment 2026-11-15: sandbox of the host process

- At start, before any plug-in loads (`plugins/host/src/main.cpp`), the host
  calls `apply_sandbox()` (`sandbox.h`): `PR_SET_NO_NEW_PRIVS`,
  `RLIMIT_CORE=0` (a core of a plug-in holds the session's audio), then a
  seccomp-bpf **deny-list**, default allow: `ptrace`, `mount`, `umount2` and
  `socket` with `AF_INET`/`AF_INET6` return `EPERM`; a foreign syscall ABI is
  killed. Why a deny-list: an allow-list nobody has run against real VST3/LV2
  plug-ins would kill paid sessions; the list grows by evidence.
- Failure to apply aborts the host with a message on stderr and
  `kHostExitUsage`: a host that cannot confine itself does not run third-party
  code. Non-Linux builds use `sandbox_none.cpp`, a no-op that reports ok.
- Network is off by default. A per-plug-in opt-in is decided but deferred.
- Decided, deferred: pid and net namespaces, read-only filesystem binds.
- Test `plugin_host_sandbox` forks, applies, and asserts `ptrace` and inet
  sockets give `EPERM`, the core limit is 0, no_new_privs is set, AF_UNIX still
  works.
- The shared rings are sealed and mlocked by `common/platform` ipc
  (`SharedRegion::lock`). Finding: `host_supervisor.cpp` counts a refused
  mlock (`lock_failures_`) rather than failing engine start-up loudly; making
  it loud is an engine follow-up, not done here (not in this slice's files).

## Amendment 2026-12-27: a changed setting re-creates the chain beside itself

**Why.** 31 parameters of 18 native plug-ins (quality, look-ahead, the EQ's
mode, crossovers, tape motion...) are read only at activation. Nothing sent a
Reconfigure, so moving one while the session was open did nothing until it was
loaded again, and an offline bounce, whose hosts load the document's values,
did not sound like what was heard (BACKLOG N1, audit of 2026-12-27).

**Decision.** The engine applies one by make-before-break, not by the
in-place Reconfigure. The wire message, the host's handler and the excuse
above stay as they are, tested and not sent by `PluginHosting`. In place, the
host is silent for as long as the plug-ins take to re-activate, and each of
them then starts on empty delay lines: heard as a dropout. The bridge of
ADR-0012 (amendment of 2026-11-29), which did not exist when this ADR
rejected a respawn, keeps the old host playing instead.

1. **Which parameters.** `descriptor.json`'s `params[].reconfigures`, read
   with the probe's answer. A third-party plug-in has no such flag and is
   never re-created for a value.
2. **When.** The document's values are compared with those the running host
   was activated with. A difference that has stood still for 150 ms is applied
   (`ReconfigureGate`). A drag commits at its end and a scrolled control
   settles, so either costs one host. A value put back, or another one, lets
   a start under way go.
3. **Not while** a take is open or closing, a bounce or a render runs, a
   gesture is open in a plug-in's window, a bridge is in flight, or a state
   read or file load is out for the chain. It settles again after. A
   real-time bounce and a render in place are refused while a setting waits.
4. **State.** Every instance of the chain answers a GetState, and the new host
   loads those states, not the document's older ones, then the document's
   values, then re-activates (`kLoadReactivate`). If one cannot be read, the
   chain plays on and the operator gets a held notice; so does a new host that
   does not start. Neither is tried again until the value changes.
5. **Warm-up.** The new host is fed beside the old one and not heard for its
   latency plus 100 ms (`ChannelBinding::warm_frames`), so delay lines are full
   and detectors settled, then crossfaded into over one block. On the audio
   thread this is a counter per node; nothing is allocated, locked or waited
   for. If the old host is lost meanwhile, the crossfade is from the last
   sample heard. An edit's bridge is unchanged: no warm-up.
6. **Latency.** The plan that names the new host carries its latency, so PDC is
   re-planned by that same swap.

**Costs.** During the warm-up the old host's sound sits in the new plan's
alignment, so a change of latency is heard misaligned by the difference for
latency + 100 ms (the contract's "misaligned, not silent"). Changes to other
parameters of the chain in that window reach only the new host. A window a
plug-in of the chain opened in the host closes and must be opened again.
Automation of a reconfiguring parameter is still not applied: only the
document's static value is.

## Alternatives rejected

- **Excuse by a timer on the audio thread.** A deadline read on the audio
  thread would add a clock to a path that is kept to atomics and counters;
  the control thread already owns the deadline (item 5).
- **Excuse by the Reconfigured message.** Ends the excuse before the engine
  uses the new figure; see Rationale.
- **Count the paused blocks toward removal but raise the 8-miss limit for
  every host.** Relaxes the removal for hosts that hang for no reason, the
  case section 3 exists to catch.
- **Remove the host at the Reconfigure and respawn.** Make-before-break
  (ADR-0012 section 5.4) already exists for swaps; a respawn would blip the
  audio on every latency change, which the Reconfigure is there to avoid.
- **Two atomics, flag and generation.** A reader could see the new flag with
  the old generation; see Rationale.

## Unverified

- The GitHub CI micro build on the PR has not run; the author ran only the
  checks below.
- Local, on this Windows host (commit 296f5930, `tools/micro-build.sh --rtsan`):
  91/91 passed. Its RTSan stage skipped because `python3` is the Windows Store
  stub, so `build-rtsan.sh` was run directly: all `plugin_client` tests passed,
  including the excused ones and `rt_reachability`.
- One unrelated test, `plugin_rescan_presets` (engine/control), aborted on a
  teardown `filesystem_error`; not investigated here.
- The bare-metal latency of the excuse path is not measured (same open item
  as ADR-0012 Unverified 1).
- The sandbox decision behind L6 is not made; nothing in this ADR depends on
  its outcome.
- That `std::atomic<uint64_t>` is lock-free on every target we build for is not
  checked here.
- Sandbox: the deny-list against real VST3/LV2 plug-ins, and pid/net
  namespace support on the target image, need a researcher run on the image.
- Sandbox: `plugin_host_sandbox` has not run on this Windows host (Linux only);
  the micro build on the PR is its first run.
