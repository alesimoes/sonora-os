# 2026-11-20 Vocal Glue: AI for seating a vocal and a background harmony layer

For plan `planning/plans/ai.vocal_glue.md` (ADR-0312/0313 reserved). Desk research only.

## Verified (public sources or the tree)
- Rubber Band offers formant preservation (`-F/--formant`, since v1.2) and an
  R3 engine (v3.0) that is better on vocals than R2 and costs much more CPU.
  Sources: Debian man page rubberband(1)
  (https://dyn.manpages.debian.org/trixie/rubberband-cli/rubberband.1);
  https://breakfastquay.com/rubberband/technical.html; upstream CHANGELOG.
- Sonora already wraps Rubber Band offline behind `pitch::PitchShifter`
  (`common/pitch/include/sonora/pitch/shifter.h`, ADR-0143 s.4, "never called
  from process"; `engine/pitch/src/rubberband_shifter.h`). Verified in the tree.
- pYIN (Mauch & Dixon 2014) is a probabilistic YIN built for monophonic
  harmonic sources such as voice, better than YIN; CREPE/SPICE (neural) beat
  pYIN on monophonic f0. Sources: https://code.soundsoftware.ac.uk/projects/pyin,
  https://essentia.upf.edu/reference/std_PitchYinProbabilistic.html,
  https://zenodo.org/record/5554724/files/2021-Logan-Stillings.pdf.
- Audio key detection is not solved: a cited state of the art is 74.3 %
  weighted on GiantSteps (Korzeniowski & Widmer 2017, cited in
  https://arxiv.org/pdf/2310.07160); MIREX ground truth is itself contested
  (title key vs perceived key).
- On main: `plugins/analyze/src/key/classical_key_detector.h` (chroma key
  detector); natives vocal_balance, deesser, compressor, eq, saturator,
  reverb, delay, mixbus, multiband, imager, limiter.

## Assumed (unmeasured; measurement handed to the researcher)
- Rubber Band's licence lets us ship it in the GPL image (believed GPL-2+ /
  commercial dual). Settle: read COPYING of the packaged version.
- R3 formant-preserving shift of +-3..9 semitones on a dry lead is usable as a
  background layer at -10..-15 dB under the lead. Settle: owner ABX
  (FINAL-ACCEPTANCE) plus formant-envelope error on synthetic vowels (plan s.7).
- Offline R3 render of a 4-minute vocal x 3 voices takes < 60 s on the owner's
  machine. Settle: time `sonora-analyze vocalglue harmony` on a 4-min take.
- Our chroma detector reaches >= 70 % exact key on owner songs; relative
  major/minor confusion is harmless for diatonic harmony (same pitch set).
  Settle: run on 20 owner songs with keys tagged by ear.
- Neural voice synthesis / conversion is out: model licences vary, consent and
  voice-identity risk, no clear gain over shifting the singer's own voice for a
  quiet layer. Recommendation, not a measurement.
