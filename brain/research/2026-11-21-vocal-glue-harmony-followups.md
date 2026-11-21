# Vocal Glue harmony follow-ups: measurements (2026-11-21)

Machine: the dev host (16 cores), Rubber Band 4.0.0 (Ubuntu host
`librubberband3`, API 3.0; the image ships trixie 3.3.0, not measured), 48 kHz, synthetic singers from
`plugins/analyze/tests/vocalglue_synth.h` (nothing recorded, nothing
third-party). Method for the formant error is the one of PR #1112: the k-th
partial of the shifted note, peak of an 8192-point Hann spectrum at the
centre of the note, against the vowel's analytic envelope at k * f0, RMS in dB
after removing the mean, partials 150-4500 Hz within 30 dB of the strongest.
The measure's floor (the lead itself) is 0.42-0.51 dB.

## 1. Rubber Band options against the formant bar (1.5 dB)

Eight notes (C4 to C5, alternating /a/ and /i/ vowels), one note per
stretcher, offline, +4 st and -3 st. Mean / worst error, dB.

| Vowel | Config | +4 st | -3 st |
|---|---|---|---|
| narrow (110 Hz wide) | R3 formant preserved (what ships) | 4.11 / 6.11 | 3.25 / 4.09 |
| | R3 formants carried along | 10.58 / 12.12 | 8.73 / 9.14 |
| | R2 preserved | 6.53 / 7.08 | 5.91 / 6.98 |
| | R2 preserved + PitchHighQuality | 6.53 / 7.08 | 5.91 / 6.98 |
| | R2 preserved + HighConsistency + WindowLong | 6.85 / 8.85 | 6.82 / 8.89 |
| | R2 preserved + HighQuality + WindowShort | 7.28 / 11.01 | 6.04 / 7.28 |
| | R3 preserved + WindowLong | 4.11 / 6.11 | 3.25 / 4.09 |
| | R3 preserved + WindowShort | 6.12 / 9.42 | 5.01 / 7.71 |
| wide (3x the bandwidth) | R3 formant preserved | 1.94 / 2.77 | 1.66 / 2.22 |
| | R3 formants carried along | 5.26 / 6.10 | 3.83 / 4.55 |
| | R2 preserved | 4.01 / 6.59 | 3.90 / 5.50 |
| | R3 preserved + WindowShort | 5.26 / 9.92 | 4.25 / 7.00 |
| Klatt (5 resonators, source tilt) | R3 formant preserved | 2.89 / 3.65 | 2.88 / 3.64 |
| | R3 formants carried along | 9.40 / 13.77 | 9.49 / 12.23 |
| | R2 preserved | 6.71 / 12.50 | 6.56 / 8.55 |

R3 with `OptionFormantPreserved` is the best of what the library offers; the
pitch options are ignored by R3 (the header says so), the window options do
nothing (long) or hurt (short). Through the whole harmony render (chunks of
64 notes, 4096 samples of context) the figures are the same: narrow 3.75-3.95
mean (worst 5.3-6.1), wide 1.75-1.79 (worst 2.3-2.7), Klatt 2.88-3.17 (worst
4.0-4.5). The bar stays UNMET on all three; the shipped test reports each
figure and holds ceilings (8 / 4 / 6 dB worst) that catch a regression.

The residual is mostly sampling: a 262 Hz partial spacing cannot see a
110 Hz-wide resonance, so no estimate of the envelope from the partials alone
can reach the analytic one on the narrow vowel.

**Post-correction prototype (not in the product).** Per STFT frame (4096 Hann,
hop 1024) the partials of the lead and of the shifted note are found from the
known f0s, each set is interpolated in log-amplitude with a monotone cubic
(Fritsch and Carlson, SIAM J. Numer. Anal. 17(2), 1980), and the shifted
spectrum is multiplied by the ratio (clamped to 0.25..4) so its partials take
the lead's interpolated envelope. Mean / worst, dB: wide 0.84 / 1.41 (+4 st)
and 0.90 / 1.42 (-3 st), which meets the bar; Klatt 1.88 / 2.56 and
2.10 / 3.37; narrow 2.27 / 5.10 and 2.68 / 4.28. Not shipped: it needs a
per-frame f0 for both signals (vibrato moves partials through the +-3 bin
search at the high harmonics), a gain error of up to 12 dB on a mistracked
frame, and has only met synthetic vowels. A follow-up could take it with a
real-voice test set.

## 2. Why vibrato_scale is a pre-shift warp

Rubber Band R3 in real-time mode (the only mode that takes `setPitchScale`
during processing), block 128, start pad and start delay (2048) compensated,
on a +-30 cent vibrato: a step of 5, 10, 30 or 60 cents is followed in about
4 frames of the 5 ms track and lands exactly; a 100 cent ramp over 1 s and a
2 Hz, +-30 cent sine are followed; a 5.5 Hz sine of +-30 or +-100 cents is
not (the output pitch moves in lumps with unvoiced gaps, at block 128 and
512 alike, and a cancelling control curve left the vibrato at the lead's
depth). Offline mode refuses a change after the first call. So the vibrato is
scaled before the constant shift: the note is read at a varying rate (vibrato.h).

## 3. pYIN against YIN

28 sung notes, two thirds with +-35 cent vibrato at 5.5 Hz, vowels /a/ wide and
/i/ narrow, frames 40 ms inside notes; gross = more than 50 cents from truth,
median over the rest. White noise or a low-pass-heavy mixture at the stated
SNR against the sung RMS (one seed; three seeds gave the same ranking).

| Condition | YIN recall / gross / median | pYIN recall / gross / median |
|---|---|---|
| clean | 1.000 / 0.000 / 2.17 | 1.000 / 0.000 / 0.54 |
| white 12 dB | 1.000 / 0.000 / 2.47 | 1.000 / 0.000 / 0.64 |
| white 5 dB | 0.987 / 0.093 / 2.72 | 1.000 / 0.000 / 1.05 |
| white 2 dB | 0.107 / 0.604 / 3.13 | 1.000 / 0.000 / 1.52 |
| pink 12 dB | 0.999 / 0.029 / 2.49 | 1.000 / 0.000 / 0.83 |
| pink 8 dB | 0.599 / 0.481 / 2.68 | 1.000 / 0.000 / 1.18 |

YIN's median error of 2.2 cents on clean audio is its window: the estimate
sits up to 6 ms before the frame's time, and against a 5.5 Hz vibrato that is
the whole of it (pYIN's window is centred: 0.54). On the five-resonance Klatt
vowel YIN falls an octave on 3 of 12 notes of a C major scale, pYIN on none.
Cost: about 0.25 s of CPU per 10 s of audio for the tracker (YIN: 0.15 s).
