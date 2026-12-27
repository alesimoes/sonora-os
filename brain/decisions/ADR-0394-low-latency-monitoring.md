# ADR-0394: The monitor section and low latency monitoring

Status: Proposed (ui-engineer, 2026-12-27; architect and RT review pending).

## Summary

Four switches on what the operator hears, never on what is bounced or
recorded: mute, dim (20 dB) and mono on the monitor outputs, and low latency
monitoring, which plays a monitored input straight to them without its inserts,
its buses' and the Master's inserts or the delay compensation. Engine state in
the transport flags; off when a session opens; saved nowhere. Protocol 133,
state layout 16.

## Context

A live input goes through the graph like any track: its inserts, a block per
hosted chain (ADR-0012), its buses, the Master, and then the delay of the
slowest path. The review of 2026-12-27 measured 1376 frames, 28.7 ms at 48 kHz,
on a session with nested buses: too late to play to. The Master strip had no
mute, dim or mono.

## Decision

1. **Monitor section.** `MonitorSection` works on the plan's monitor outputs
   last in the callback, after the click and the loop preview and before the
   latency probe. The bounce's tap (ADR-0306) and the Master's meter are
   earlier, so neither carries it. Changes ramp over the callback; with nothing
   on it does not touch a sample.
2. **A direct path beside the graph.** `DirectMonitor` keeps a weight w per
   track: how much of its source is its input (the monitor position, so a
   punch's crossfade is followed) times the switch's level. The track's source,
   after trim, phase, filters, fader, pan, mute and solo, is added to the
   monitor outputs by w, and its fader's node passes on 1 - w. The two always
   add to one, so a change is a crossfade.
3. **Every insert is skipped**, not only those that report latency: a hosted
   chain costs a block whatever it reports.
4. **Sends stay in the graph.** They leave before the fader's node. The
   performer hears his reverb late by the compensation, which is a longer
   pre-delay, rather than not at all.
5. **The faders on the way still count.** The path's gain is the product of the
   returns' faders and mutes to the Master, and the Master's own fader.
6. **What does not reach the Master is left to the graph**: a track on a
   path to other outputs, or on a bus only a key input hears. Adding it to the
   monitor outputs would play it where it is not routed.
7. **A real-time bounce turns it off while it runs**: it prints the monitored
   input with the mix, in time with it, as it does today. An offline bounce has
   no input.
8. **A take is placed as before**, by input latency and compensation: the
   performer plays to the mix, which is still that late.
9. **Not saved.** A session that opened muted, or with an amp insert unheard,
   would be a fault to hunt. The toolbar names whichever switch is on.

Real-time path: arrays sized with the session; one pass over the plan's nodes
per callback, only while the switch is on or fading. A taken track's source
node runs on the audio thread, not on a graph worker (ADR-0063), since all of
them add into one buffer; its chain and fader may still run on workers.

## Consequences

- An input is heard in the callback it arrived in, plus the device's latency.
- A guitar through an amp insert is heard dry while the switch is on.
- The direct sound is not in the Master's meter, loudness or limiter: the sum
  at the outputs can be higher than they show.
- On a session of many monitored inputs, their sources render on one core.

## Not done

- A return's volume automation is not followed on the direct path; its fader is.
- No per-track exception, and nothing on the strip says its inserts are unheard.
- No default key.

## Alternatives rejected

- **A second compensation without the monitored tracks**: the inserts' and
  the Master's own delay would stay, and playback would shift at each arm.
- **Silencing the sends too**: a singer without reverb is the common complaint.
