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
