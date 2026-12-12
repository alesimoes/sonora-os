# ADR-0369: AS Tape, an Open voicing with soft even and odd harmonics

Status: Accepted (dsp-engineer, 2026-12-12; plan `planning/plans/tape-soft-harmonics.md`).
The timbre itself is still the owner's to sign off by ear (renders listed in
the PR); the numbers below are the bars the code holds.

## Summary

AS Tape gets a `voicing` parameter (id 10, appended; Classic or Open). Open
is what a new instance runs: a constant field offset (record-bias asymmetry)
gives H2 together with H3 and both fall smoothly with order, a narrower loop
removes the zero-crossing kink, a lighter record pre-emphasis keeps the top
end open, and a sharp-kneed ceiling keeps the peak under 0 dBFS. Classic is
the model as it was, bit for bit; a session saved without `voicing` loads
Classic, so a mix already made does not change. A new instance also opens in
standard (4x) quality instead of off, which reports the 4x oversampler's
latency (see item 7). Ids, URIs, UIDs and parameter ids 0..9
are unchanged.

## Context

Owner report, 2026-12-12: the tape "adds a clipped distortion instead of nice
soft harmonics, a more open sound". Measured on origin/main (Classic, 48
kHz, 1 kHz, drive +6 dB, -12 dBFS): H3 -32.9 dBc, H2 -152.6 dBc (the numerical
floor: the Jiles-Atherton loop is odd and nothing biases it), 100 Hz at 0
dBFS drive +12 dB peaks at 1.55 FS with 39 % of the samples within 3 % of the
peak (the DAW then clips it), and the default quality "off" runs the
nonlinearity at the session rate behind a record pre-emphasis of +16 dB at 20
kHz: 19 kHz at -6 dBFS aliases at -10.8 dBc (drive 0) and -1.1 dBc (drive 12).

## Decision

1. `voicing`: Choice {classic, open}, default open, appended after `quality`,
   not automatable, reconfigures. `ParamInfo::absent_value` 0 (Classic):
   `load_state` gives a parameter a state does not mention its `absent_value`
   (checked in `plugins/native/sdk/src/state.cpp`: the check the plan left
   open), so no fallback is needed and Classic is kept for every old session.
   `quality` gets `absent_value` 3 (off) and default 1 (standard): old sessions
   store every parameter explicitly, and one that somehow lacks it keeps off.
2. Bias. A constant field offset `d` (units of the model's a) is added to the
   field after the pre-emphasis: what record-bias asymmetry does to the
   working point (Mallinson, "The Magnetic Recording Handbook", 1990, ch. 4).
   The loop is reset to rest on the anhysteretic at `d` (`TapeHysteresis::
   set_rest_field`, a fixed point of M = Ms L((d + alpha M) / a)), so zero
   input gives zero output once its rest magnetisation is subtracted. A
   one-pole DC blocker (3 Hz, double) last in the chain takes the mean the
   offset and the ceiling make. Around the working point the curve gives H2
   ~ d A / 10 and H3 from the loop and the curvature, so H2 rises 6 dB for 6
   dB of level and H3 12 dB: H2 leads at low level, as on tape. Rejected: an
   x^2 term after the loop (H2 at full strength at any level, a polynomial
   ladder that does not roll off with the knee).
3. Loop. k 0.45 -> 0.18 a, c 0.80 -> 0.93, alpha 0.20 -> 0.10, field scale 2.0
   -> 1.5, bias 0.30 a (medium). A narrower loop, so less of H3 comes from the
   loop's own switching and more from the saturation curve. The plan's
   "0.9 FS step in 1/32 cycle at the crossing" is not what the harness sees:
   the largest sample step through the zero crossing of a 100 Hz sine at 0
   dBFS, drive +12 dB is 0.0643 FS Classic and 0.0587 FS Open, both the
   signal's own slope at 4x gain, so no kink shows in either by that metric.
4. Pre-emphasis. Open scales the NAB/IEC/AES time constant by 0.5 (a lighter
   boost, +10 dB instead of +16 dB at 20 kHz) with the exact inverse behind
   the loop, so the small-signal response stays flat.
5. Ceiling. y / (1 + (y / c)^4)^(1/4), c = 0.74, after the head loss and the
   small-signal normalisation (c is 0.74, not 0.95: the oversampler's low-pass
   rings a hard-limited peak up to 1.3 c, measured on noise at 0 dBFS, drive
   +12 dB, which peaked at 1.17 FS with 0.95 and 0.98 with 0.74. A guard stage
   at the session rate behind the bump was tried and removed: it aliased the
   limited tone at -49 dBc at drive +12). The first choice, c tanh(y / c), bends from
   a fifth of the ceiling; its third harmonic (x^2 / 12) was -33 dBc at the
   default level, the loudest harmonic in the chain (measured: it pinned H3
   at -30.4 dBc whatever the loop was). The quartic knee has only 5th and
   higher terms, under -50 dBc below half the ceiling. The head bump and the
   motion line come after it: a bump at its default 50 % keeps the peak under
   0 dBFS, at 100 % it may take a low-frequency peak up to 3 dB over c, a
   boost the operator asks for (reported by the suite).
6. Tunings. Three Open tunings exist in `tape_voicing.h` (soft, medium, warm;
   they differ in field scale, bias and emphasis); medium ships.
7. Default quality and latency. A new instance opens in standard (4x), not
   off: at "off" the pre-emphasised nonlinearity folds into the band. The plan
   preferred eco (2x, CPU class B) and said to move to standard if eco missed
   the 19 kHz alias bar; it does (eco, 19 kHz, -6 dBFS: -35 dBc at drive 0,
   -12 dBc at drive +12; standard: -67 and -39), and eco also misses the
   plan's PR-2 default-mode bars at 5 kHz that standard meets (the
   "known failing" markers in `valve_harness` are removed). Standard is over
   CPU class B beside an eco that meets it, which ADR-0011 3.5 allows. The
   default now reports the 4x oversampler's latency through the existing
   `set_latency`, where the owner's 2026-11-16 rule had every default at
   zero. This is the one default that is not zero latency
   (`native_default_latency` says so). This is an owner decision still
   pending confirmation, not one the owner has taken; the owner confirms or
   reverts it with one value (`quality` default 1 -> 3 in `tape.cpp`). A session saved before
   keeps its stored quality, off included, and its zero latency.
8. The response model (`tape_response.cpp`: the editor's transfer curve and
   H2..H8 bars) runs the same chain per voicing; the period's mean after the
   ceiling stands for the DC blocker.

## Bars (plugins/native/tape/quality.json, `open`)

See the PR for the harness report before and after; the bars are measured
figures with a margin, never the plan's targets where those cannot be met
together (see Consequences).

## Consequences

- Classic: the goldens are renamed `tape-classic-*.wav`, the bytes unchanged,
  and `check_golden` takes a file stem (`tape-open-*.wav` for Open).
- A saved session is unchanged; a new instance sounds different on purpose.
- The plan's flat-top target (under 8 % within 3 % of the peak at 0 dBFS drive
  +12 dB, 100 Hz) cannot hold together with H2 and H3 at -30 to -40 dBc at
  -12 dBFS drive +6 dB: 18 dB more level into a unity-gain saturator can only
  end at the ceiling. At drive +12 dB, 100 Hz, 0 dBFS, 47 % of the samples are
  within 3 % of the peak (Classic 39 %): not a soft top, and the bar holds
  that measured figure. What the suite holds beyond it is the crossing step
  (0.057 FS against Classic 0.064) and the peak (0.75 FS for the sine, 0.97
  for noise at bump 0 and 0.98 at the default 50 %). A knee softer than the
  quartic was not adopted: a ceiling y/(1+(y/c)^p)^(1/p) has a leading
  term of order p + 1 only, so p = 2 adds a cubic term that lands in H3 (and p = 3 is not smooth at zero),
  which is already at -30.9 dBc in a -30 to -40 band; the first version, a tanh,
  measured H3 -30.4 whatever the loop.
- The editor's transfer curve reads the peak of the model's period through a
  24 kHz brick-wall (the oversampler's down filter): a clipped tone's flat top
  rings 0.76 dB over the ceiling at 30 ips, drive +24 dB, 0 dBFS, and the
  unfiltered period missed it.
- CPU: Open adds a DC blocker and a ceiling per oversampled sample (a
  multiply-add and two square roots), measured in the PR.
