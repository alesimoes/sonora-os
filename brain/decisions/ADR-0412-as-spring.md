# ADR-0412: AS Spring, a spring reverb

Status: Accepted (dsp-engineer, 2026-12-27). Built and
measured 2026-12-28; the open section says what is left.

## Summary

- 1: `spring` (AS Spring), a studio pair of springs or a guitar amp tank.
- 2: Each spring is a loop of delay, 80 stretched all-passes and a low-pass.
- 3: Mono drive, no polarity inversion anywhere, so the return does not cancel
  in mono. Latency 0.
- 5: Class C, installed.

## Context

`brain/research/2026-12-27-reference-gear-per-plugin.md` sections 4 and 8: we
have no spring. Public facts of a studio unit: two isolated torsional springs,
1.5 to 3.5 s, bass and treble, a limiter ahead of the springs. AS Reverb is a
feedback delay network and cannot chirp.

## 1. Controls

Tank (studio, amp), Decay 1 to 4.5 s, Pre-delay 0 to 200 ms, Low cut 20 to
1000 Hz, Bass and Treble (+-12 dB shelves on the return), Width (studio), Mix
(dry at unity to 50 %, `mix_law.h`), Limiter (peak, -12 dBFS, 0.5/150 ms).

## 2. The spring

The low-frequency chirp path of V. Valimaki, J. Parker and J. S. Abel,
"Parametric Spring Reverberation Effect", JAES 58(7/8), 2010 (the research
note attributes it to other authors; a search on 2026-12-27 gave these; the
text itself was not opened), with dispersive all-passes after Abel et al.,
AES 121st, 2006. Constants are our own design choices, fitted to nothing:

| Tank | Round trips at 1 kHz | Transition | a1 |
|---|---|---|---|
| Studio | 37.0, 44.3 ms | 5.0 kHz | 0.55 |
| Amp | 33.0, 41.2 ms | 3.8 kHz | 0.65 |

The loop gain is 10^(-3 T/T60), T the round trip at 1 kHz. Return level is
scaled by sqrt(1 - g^2) so a longer decay is not much louder.

Left out, from the paper: the high-frequency chirp path, the pre-echo
multitap and the delay modulation; the studio unit's added reflections (6 to
60 ms). Images above the transition are only attenuated by the two 12 dB/oct
low-passes.

## 3. Channels

The input is summed to mono. Studio: one spring a side, width scales the side
only, so the mono fold-down does not depend on it. Amp: both springs summed,
identical on both sides. The dry signal stays stereo.

## 4. Criteria (`dsp_spring`, `native_spring`)

Latency 0; pre-delay exact to the sample; T30-fit decay at 1 kHz within 20 %
of the control; 3.5 kHz later than 500 Hz in the first echo; L/R correlation
above -0.2 and mono fold under 4.5 dB; amp L == R; 80 Hz at least 20 dB down
with Low cut 600 Hz; mix 0 bit exact; block-size independent; no heap call in
`process()`.

## 5. Open

Measured 2026-12-28 (desktop i7-11800H, Release, 48 kHz, 128 frames, 20 s): p99.9 61.9 us, inside class C (150 us). Golden files are committed and the bundle is installed.
Return level calibration, decay tolerance and all sound judgements are
unverified. Tank changes restart the tail
behind the base's declick.
