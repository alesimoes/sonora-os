# AAF import: the mix

What `interchange/` takes from an `.aaf` through LibAAF and where it lands.
Published format only (AAF, via LibAAF, GPL-2.0-or-later); no proprietary code is read.

| AAF (LibAAF) | Model | Notes |
|---|---|---|
| track name, order (`number`) | `TrackEdit.name`, track order | |
| track format (mono/stereo) | `TrackEdit.channels`, `TrackMix.input` | the widest clip also counts |
| clip channels (one stereo file, or two mono files) | `Region.channels` | a mono clip on a stereo track repeats its channel, reported |
| track constant volume | `TrackMix.gain_db` | clamped to the gain range, reported |
| track volume automation | `AutomationLane` Volume, `at` = t x track length | static fader = first value; interpolated in dB, reported |
| track constant pan / pan automation | `TrackMix.pan`, Pan lane | AAF 0..1 to -1..+1 |
| track mute, solo | `TrackMix.mute`, `.solo` | |
| clip constant gain | `Region.gain_db` | 0 (silence) clamps to -144 dB, never to unity |
| clip gain automation | `Region.gain_line` (source frames) | thinned past 256 points, points on one frame merged; plays linearly |
| clip mute | `Region.mute` | |
| fade in / out | `Region.fade_in/out` length + shape | linear, power (equal power), spline (S-curve); log and step become linear, reported |
| crossfade (single curve) | `Playlist.crossfades` + shape | |
| crossfade with a curve per side | one crossfade | reported as dropped detail |
| session markers | `MarkerList` | on the first track, rescaled to its edit rate; ranges become points, reported |
| timecode | `SessionSettings.timecode` | |
| missing media | clips become gaps | one `Missing audio: NAME (N clips skipped)` line each; the UI asks Skip/Stop as for .ptx |
| video tracks, effects other than gain/pan | not imported | `ConversionReport.dropped` |

## Verified and not

Verified on real files (libaaf's test set, `interchange/tests/fixtures/aaf`):
clip envelopes (Media Composer), constant clip gain, solo, two-mono-file stereo,
fades and crossfades, the Pro Tools file's external WAV, missing-media skip.

Unverified without a Pro Tools export that carries them: the time base of a
track fader/pan envelope (taken as 0..1 over the track's length, as the AAF
edit protocol says), the pan scale (0.5 centre), Pro Tools' stereo layout (one
interleaved file versus two mono files; both are handled), marker positions
(taken as given, not offset by the timecode start), and that Pro Tools writes
track volume automation into the AAF at all. LibAAF cannot write AAF, so no
synthetic file can stand in: these paths are tested on hand-built documents
(`test_aaf_mix_map`).

## Pro Tools stereo tracks (seen in a real export)

A Pro Tools export writes a stereo track as two adjacent mono slots, not one
two-channel slot: the same name (`guia`, `Mix`, `OVERS`) or `X.L` / `X.R`, the
same clips at the same positions, one WAV per side, each slot's `channels` 1.
`aaf_stereo.cpp` folds such a pair into one 2-channel track whose regions carry
the left and right files. The two slots must have the same components, lengths
and source offsets (a region has one offset for both channels) and at least one
clip must read a different file; otherwise they stay two mono tracks and a line
says so (the `Teclado2.dup1.L/.R` pair in the file we saw has clip boundaries 6
samples apart, so it is not folded). Fader, pan, mute, solo, markers, clip gain,
fades and crossfades come from the left slot; what the right slot had
different is listed in the report. A left pan of 0 with a right pan of 1 is the
pair itself and becomes a centred stereo track. Tracks named `Guit L` / `Guit R`
are different names and stay mono.

### Names, tolerance, and what libaaf offers (second round)

`stereo_names.h` is the one name rule for AAF and .ptx: equal names, or the
same stem once an L/R marker is taken off each ("X.L"/"X.R", "X L"/"X R",
"XL"/"XR", "Guit L"/"Guit R"; stems may differ by one character, as in
"Teclado distL.L"/"Teclado Disto R.R"). A name alone never folds: the clips
must line up. Edges up to 32 samples apart fold; the left side's edges are
used and the right side's audio shifts by its source-offset-minus-position
difference (the region has one offset, so it cannot be compensated), reported
as the maximum. libaaf exposes nothing beyond the track format (mono/stereo,
already honoured) and a clip's essence group (two pointers = two channels,
also honoured); Pro Tools writes no link between the two mono slots, so names
are all there is.

In the owner's export the remaining L/R-named pairs do not line up: the edit
rate is 29.97 fps, so an AAF position is a video frame, and `Guit RIF L` and
`Guit Rif R` start 2 frames apart, `Teclado2.dup1.L/.R` 6 frames apart (the
.ptx agrees: `Guit RIF L`/`Rif R` start 4177 samples apart, `Teclado distL.L`
has 6 clips against 2). A Pro Tools stereo track cannot have different clips
on its two sides, so these are two mono tracks that happen to be named L and
R; they stay mono and a report line says why.
