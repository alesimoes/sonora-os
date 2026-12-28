# ADR-0407: AS Micro Pitch, a dual detune that is safe in mono

Status: accepted (2026-12-27)

## Summary

A new native processor, `micro_pitch`: two copies of the source, one up and one
down by at most 50 cents, each with its own delay, panned, with a doubler mode.
The mono sum is controlled by a parameter and is exactly the dry signal at its
default.

## Decisions

1. **Pitch shift: one delay line, correlation-aligned splices.** A read that
   moves at the shifted rate jumps back by the best-matching lag (Roucos and
   Wilgus, ICASSP 1985) and crossfades with a correlation-corrected raised
   cosine (Fink, Holters, Zoelzer, DAFx-16). A fixed two-tap crossfade was
   rejected: it combs for the whole of every cycle. A phase vocoder was
   rejected: latency and transient smear for a shift this small. One lag is
   scored a sample, so there is no per-block spike.
2. **Doubler is a mode, not a second product.** The delays wander on two slow
   sines a voice; the set cents are the steepest slope.
3. **Mono safety.** The copies are split into middle and side; the middle is
   scaled by 1 - safety, the side by 1 + safety (sqrt 2 - 1) to keep the
   level. At 100 % (default) L + R is the dry signal alone. At Mix 100 % with
   safety 100 % the unit's own mono sum is silence, which on a send is right:
   the dry is on the source channel.
4. **Low cut on the copies only** (12 dB/oct, 300 Hz, switchable).
5. **No latency.** The dry path is direct; the delays are the effect, 10 to
   60 ms, and the knob is the average delay.
6. **Class B.** Measured 2026-12-28 (desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s): p99.9 26.1 us, inside class B (60 us). Golden files are committed and the bundle is installed.

## Consequences

- The copies come from (L + R) / 2: a source that is out of phase between left
  and right gets no copies.
- A mono instance sums the copies; Width and Mono safety do nothing there.
