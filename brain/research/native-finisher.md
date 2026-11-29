# Sonora Finisher and Finisher Track: design note

Owner's ask (2026-11-29): one plug-in at the END of the master that leaves
the mix sounding finished (ambience, dynamics, L/R balance, Mid/Side, no
frequency out of balance, opening a muffled mix, real-time dB moves per
frequency), able to SUGGEST what to fix earlier in the mix, and the same
plug-in PER TRACK for one instrument. Built outside the plan process on the
owner's instruction; this note stands where an ADR would, until one is
numbered. Code: `plugins/native/finisher`, `plugins/native/finisher_track`.
User page: `docs/user/finisher.md`.

## What existed, and what it did not cover

Tonal Trim (ADR-0333) already did the real-time spectral part: 24 ERB
bands, a fixed 128-sample hop grid, a slow and a peak corrector, a
linear-phase FIR, a target shape from a file. By its own decision it stops
at 3 dB per band (1.5 dB for the Side), has no dynamics, no balance, no
width target (its Mid/Side mode trims two shapes, it does not steer the
Side's level against the Mid), no air stage, no profiles per genre or
instrument, no track variant, and no tips. The Master Assistant (ADR-0318),
Mix Balance (ADR-0315) and the reference tools are offline analyses that
propose settings; none runs in the audio loop.

## Decisions

1. **Reuse, not rewrite.** The Finisher core wires Tonal Trim's own
   `HopScheduler`, `Analyzer`, `Decider` and `FirApplier`. Tonal Trim is
   untouched apart from `level_match.h` moving to its public include with a
   settable bound. The 3 dB ceiling stays Tonal Trim's: the Finisher gives
   the decider its own cap (6 dB) at `prepare()` and bypasses
   `tonaltrim::sanitize` with its own.
2. **Feed-forward only.** Spectral balance, air, width, balance and the
   compressor's programme level are all decided from the INPUT's analysis.
   No correction is measured after itself, so nothing can hunt; the tests
   assert the settled spread of each.
3. **One FIR for three stages.** Spectral gain, the air shelf and the
   per-band Side offset are summed in dB and realised by the same
   linear-phase FIR (Mid curve, Side curve). Latency is Tonal Trim's.
4. **Ceilings.** Range 6 dB; air 4 dB; total per band 8 dB; Side against
   Mid 3 dB, never a lift under 120 Hz; balance 3 dB; gain reduction 6 dB;
   ambience 2 dB. Beyond a ceiling the answer is a tip, not more gain.
5. **Ambience is a Side lift, not a reverb.** A reverberator on the last
   insert of a master invents a space on finished material and costs class C
   by itself. The room of a mix lives in its Side; lifting it above 300 Hz
   is what a mastering engineer does for "more air around it". A light
   reverb stays the reverb plug-in's job, on a send.
6. **The compressor's threshold rides the programme** (3 s mean power), so
   it is level-independent and never reduces a steady signal.
7. **A sample-peak look-ahead ceiling** (common/dsp `LookaheadGain`) ends
   the master variant: what the stages lift cannot leave over the level the
   limiter before it set. Not true peak: the interpolating detector costs
   more than the rest of the plug-in; true peak is the limiter's bar.
8. **CPU: spread the work.** Analysis and FIR design run once per cycle of
   2 hops (Live) or 4 (High, Track), each task on its own hop; the curves
   are rounded to 1/32 dB so a micro-dB drift does not force a redesign.
   Track analyses the channels' sum and filters both with one curve.
9. **Profiles and tips are data** (ADR-0172's idea): JSON compiled in as
   byte arrays, strict parsers, tests that hold the files, the choice
   tables and the embedded copies together. The tips engine is in
   `plugins/analyze` (`sonora/analyze/finisher_tips.h`): the interface
   calls it, and ui/qt may reach plugins/analyze, not plugins/native.
10. **Tips name a track only on evidence.** A master band problem is pinned
    on a track when that track's own Finisher shows the same-sign excess
    against its own profile; otherwise the tip is about the mix.

## Supposed, not measured

- The master profiles' spectral slopes are the published ones of Pestana,
  Ma, Reiss, Barbosa and Black, "Spectral characteristics of popular
  commercial recordings 1950-2010", AES 135th Convention, 2013, paper 8960
  (Table 2: pop, soul, disco, folk, electronic, rock; and the conclusion's
  contour). Only those numbers are used, cited; the paper is copyright AES
  and none of its text, figures or data is in the tree.
  `plugins/native/finisher/tools/gen_master_profiles.py` turns them into
  the data file's points; `native_finisher_profile_validation` checks the
  slopes and runs noise built with that contour through the core. The
  low-end points, the Side targets and every track profile are ours and
  unvalidated. Averages of 1950-2010 are darker than a current master; not
  validated by listening.
- No listening test of any stage. Everything asserted is a measurement on
  synthetic signals.
- CPU class: measured with the harness (`--cpu`, 60 s, code-path figure) on
  the reference laptop at load average 1.7-2.0: Finisher Live p99.9 71.3 /
  max 72.7 us, High 101.4 / 103.2 us (class D: 400 / 800); Finisher Track
  53.1 / 53.3 us (class C: 150 / 300). Not a bare-metal RT run (ADR-0011
  Unverified 4 stays open for every processor), and native GCC, not the
  container the CI uses.
- The level match is mean power, not BS.1770 loudness (as Tonal Trim's).
- The ceiling is sample peak; inter-sample overs up to the usual few tenths
  of a dB are possible after it.
- MSVC and Clang builds, RTSan, the LV2/VST3 validators: not run here.

## Open follow-ups

- A dedicated faceplate (profile selector with the target drawn, Side
  curve, balance and width meters). The curves are published since
  ADR-0352 (four per plug-in); the faceplate waits for the Face* components.
- The tips panel shows by itself in a corner; a menu entry or a place in
  the Mix window is the interface owner's to choose.
- Profile suggestion in an editor (`suggest_profile` exists and is tested).
- Validate the profile curves against our own or licensed reference mixes
  (ADR-0011 4.6 provenance), then revisit the defaults.
- The bundle driver, lv2lint and the VST3 validator on the four new
  bundles (the driver does not configure in a plugins-only tree).
- Number this note as an ADR.
