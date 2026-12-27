# ADR-0367: A mono track made stereo by one insert

Status: Accepted (rt-engineer, 2026-12-11; plan `planning/plans/mono-track-stereo-out-inserts.md`).

## Summary

A mono track's insert chain may hold one insert that makes it stereo: a
plug-in with one input and two outputs, or a stereo plug-in whose Sonora
descriptor says `"widen": true` (fed the mono signal on both inputs). From
that insert on, the chain runs two channels, the fader reads both sides and
pans them with the balance law of a stereo strip, sends after the chain read
both sides, and the meter shows two bars. A second widening insert on the
same chain is refused, with the reason held on the insert. A stereo track
never widens. The track itself stays mono: its recording, its regions and
the session file are unchanged; the width is derived from the chain every
time a plan is built.

Contracts: api protocol 122 (`PluginInfo::widen` after the trim target
slot), state layout 15 (`kTrackStereoOut`, bit 6 of a track's flags),
plug-in channel region layout 2 (`ChannelHeader::out_channels` at offset 44
and `widening_instance` at 212, the old reserved words). The rule itself is
`contracts/api/include/sonora/api/chain_width.h`, shared by the engine, the
offline render, the fake engine and the UI.

## Context

ADR-0012 §7.1 runs every chain at its track's width: a plug-in fits when it
has as many inputs and outputs as the track, or is mono and replicated. A
mono vocal with a stereo reverb or a ping-pong echo on it was refused, and the
operator had to make the track stereo, doubling the recording, to use one.

## Decision

1. The width walk (`api::chain_width`). The running width starts at the
   track's channels. Each insert keeps it (it runs at that width, or is a
   1-in/1-out plug-in replicated), widens it (mono track, width 1, a shape
   that widens: 1->2), or is refused. Refused inserts leave the chain as the
   hosting already does and the walk carries on. A shape not probed yet
   (0 in, 0 out) is let through; the host judges it at start.
2. Hosting. `PluginHosting::desired_spec` probes each insert at the width
   of its slot, a widening one at its own channels (1 for 1-in/2-out, 2 for
   a hinted stereo one), and records the widening insert. The host gets
   `widening_instance` (1-based) and `out_channels = 2` in the channel
   header; the host's chain feeds a 2-in stage fed from one plane by copying
   it (`dual_`), and every stage after runs at 2. The offline render's
   `RenderHosting::plan_chain` walks the same way, so a bounce or stem export
   of a widened track is stereo, as the session plays it.
3. Engine. `ChainBinding::out_channels` -> `PlanNode::out_channels` ->
   `PlanTrack::out_channels` (plan builder). The session marks a widened
   track when it adopts a plan (`track_wide_`, sized at construction) and
   pans it by balance (`Session::pans_stereo`). `plan_in_bounds` refuses an
   out width over 2 or under the input width. A key is as wide as the chain
   at its keyed insert. No allocation, lock or I/O on the audio thread was
   added: every buffer was already two planes wide.
4. A bypassed widening insert keeps the track stereo (the chain's width does
   not change with a bypass, so a bypass never re-plans or clicks); its
   bypass path copies the mono plane to both sides.
5. Only the native delay ("AS Echo") and reverb declare `"widen": true` in
   v1 (`sonora_native_plugin(... WIDEN)`). The hint is read only for a
   2-in/2-out plug-in, and only as a JSON `true`.
6. The UI offers a widening plug-in to a mono track (marked "M>S" in the
   browser), and a strip whose state says `kTrackStereoOut` draws a balance
   control and two meter bars.

## Consequences

- Level: the balance law alone would make a widened track 3 dB louder per
  side at the centre than the mono pan law (unity against 0.707). A widened
  mono track therefore carries the mono law's centre gain
  (`0.5^pan_exponent`) as a fixed trim (`Session::wide_trim`), on its fader
  and its sends, so a level-neutral widening insert does not change the
  level; the balance control still sets the position. Measured by
  `engine/core/tests/test_widened_track.cpp`. A default taken for the owner
  (2026-12-11), reversible: removing the trim is one function.
- Render in place (Freeze, Commit, Process) of a widened mono track is
  refused with a held reason: the print would keep one side and the model
  has no operation that makes a track stereo yet. Bounce and stem export
  are not affected. Since ADR-0051 amendment 1 a Commit prints in stereo to
  a new stereo track; Freeze and Process are still refused.
- Live hosting has no side-chain key spec yet (only the offline render
  sets `key_channels`); the key width rule applies to it when it gets one.
- The live hosting and the offline render share one width walk
  (`engine/control/include/sonora/chain_width_walk.h`).
- Live and offline already differed on which pan law a track takes when
  the session's channels-per-track setting does not match the track
  (`Session` reads the engine track's channels). Not changed here.
- A session file is unchanged; an older engine opening it plays the chain
  as before and refuses the widening insert, as it did.

Pointers: ADR-0012 §7.1 (chain width), ADR-0058 item 4 (key width).
