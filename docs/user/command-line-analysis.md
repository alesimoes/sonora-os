# Command-line analysis

These three passes of `sonora-analyze` exist on the command line only.
**Command-line only, window coming.** None of them touches your session: each
reads files and writes files or a JSON report.

## vocalglue harmony

Builds a background harmony from the singer's own voice, shifted note by note
to scale degrees of a key, one new mono WAV per voice (ADR-0313).

    sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav \
        --spec h.json --out-dir D [--out report.json]
    sonora-analyze vocalglue harmony --vocal v.wav --mix m.wav \
        --detect-key [--out key.json]

1. First run `--detect-key`. It estimates the key from the mix and the vocal
   and prints tonic, major or minor, and confidence.
2. Write `h.json` (schema 1, every key required): `key` (`tonic` 0 to 11,
   `mode` major or minor, `confidence`), `key_confirmed`, `seed`, and `voices`
   (1 to 4). A voice has `degree_offset` (-7 to 7), `level_db` (-40 to 0,
   -12 typical), `pan`, `humanise` (`timing_ms`, `cents`, `vibrato_scale`),
   `formant_st` (-2 to 2) and `low_cut_hz` (20 to 1000).
3. Run `harmony`. It writes one file per voice in `D` and
   `<vocal>_harmony_preview.wav` (lead centred, voices at their pan).

Limits and rules:
- Major and natural minor only.
- Confidence below 0.5 and not confirmed: the render is refused. A wrong key
  makes wrong notes.
- Out-of-scale notes and unvoiced parts follow the lead in unison at -6 dB
  below the voice level.
- `vibrato_scale` is checked but not applied yet; the lead's vibrato passes
  through.
- Needs Rubber Band at build time. Without it the command refuses rather than
  write copies that move nothing.
- The lead's file is never written. Level and low cut are baked into the voice
  files; pan is only in the report.
- `vocalglue seat` exits 1 "not implemented".

It does not use neural voice synthesis or voice conversion, and it cannot make
another person's voice.

## master

Diagnoses a finished mix and searches a master chain (EQ, multiband, imager,
mastering console) for a loudness target (ADR-0318).

    sonora-analyze master <mix.wav> [--target-lufs N] [--ceiling N]
        [--destination sonora|streaming|album|broadcast|custom]
        [--curve sonora|<ref.wav>] [--low-end keep|more|curve] [--region S:E]
        [--quick] [--out report.json]

Destinations: `sonora` -12 LUFS / -2 dBTP (the default), `streaming` -14 / -1,
`album` -16 / -1, `broadcast` -23 / -1. A figure given by hand makes it
custom. `--curve` can be a reference file: only its spectrum is used.
`--low-end keep` (the default without a reference) does not cut bass your mix
already has, `more` adds weight, `curve` follows the curve up and down (the
default with a reference).

Limits: it reads a WAV, not a session, and writes a report with a proposed
chain. Nothing is applied. When the mix has a problem the master cannot fix
without harm (a band far off, a dense mix with little headroom, negative
correlation) the report says "fix in the mix" and proposes nothing. The
Master Assistant window and the bounce rule are not in yet.

## mixbalance

Compares a mix with your reference, or a genre curve, and proposes fader moves
and EQ/multiband settings per track and on the bus (ADR-0315).

    sonora-analyze mixbalance --tracks <manifest.json>
        [--reference <mix.wav> | --target GENRE] [--region S:E] [--out report.json]

Give it a reference song of the same style whenever you can: the genre curves
are provisional and move a fader by at most 4 dB. Without either, the genre is
guessed from the spectrum, the report says so and no fader move is proposed.
Nothing is applied: it writes a report. In the Mix Balance window you accept or
leave each fader move.

## guitar-layer

    sonora-analyze guitar-layer analyze <bus.wav> --source NAME [--strip ID] [--threshold T] [--out notes.json]
    sonora-analyze guitar-layer render <bus.wav> --analysis notes.json --session DIR [--reference ref.wav] [--out rendered.json]

`analyze` writes the notes of a guitar bounce as `sonora.guitar_layer/1`
JSON; `render` synthesizes the sounding notes as a clean layer under
`DIR/Audio Files/` with its `.guitarlayer.json` sidecar and prints the
document with the file names. A failed render leaves no file. See
[guitar-layer.md](guitar-layer.md) (ADR-0381).

## Common

Exit codes: 0 report written, 1 failed, 2 usage, 130 cancelled. No network.
