# ADR-0400: AS Drum Trigger, and drum kits that belong to the user

Status: Accepted (contract, slice S0; plan `planning/plans/dsp.drum_trigger.md`,
architect sign-off 2026-12-27, with the owner's three requirements of the same
day). The toms (section 3.1) were added the same day, before the first release.

Amends ADR-0325 (section 2 below) and ADR-0011 Amendment 3 (section 4).
Builds on ADR-0029 (file slots), ADR-0058 (key), ADR-0260 (preview),
ADR-0328 (separation).

## Summary

A new plugin, **AS Drum Trigger** (`org.sonora.drumtrigger`), finds each kick,
snare or tom hit on a track and plays a hit of the user's **kit** on it, blended or
in its place. A kit is one `.askit` file: hits cut from a song by the Drum Kit
Maker, or **WAV hits the user already has**, which need no separator. The
sample lands **on** the original hit, anchor on anchor, so look-ahead is the
default and its latency (15 ms) is reported and compensated. A piece is one
hit chosen by ear by default; the average of many hits is an option. Kits are
the user's data: never committed, packaged, uploaded or reported. No protocol,
wire or session-format change.

## 1. A plugin of its own

Not AS Drum Match's Voice stage, which stays reserved (ADR-0327 section 3): its
asset is one synthetic hit and its state would have to carry a sampler. Ids:
`org.sonora.drumtrigger`, UIDs `SNdt` / `SMdt`, a key input, one file slot
`kit`.

## 2. Whose audio a kit is

ADR-0325 says no audio is ever cut from a record. That stays the rule for
everything Sonora ships, fits or trains on. A kit that a user cuts from a file
on their own machine is that user's data, and:

- it lives in `<user data>/sonora/drum-kits/` and, when loaded, in the
  session's Plugin Files (ADR-0029). A session given away carries it; the save
  sheet says so;
- it is never committed, packaged, uploaded, sent to the assistant or put in a
  report. `tools/kit-leak-guard.sh` refuses one in a diff (`tools/pre-pr.sh`)
  and in a package (`tools/package.sh`, `tools/package-plugins.sh`), by name
  and by the chunk inside. Tests use synthetic drums;
- releasing music with a hit from somebody else's recording normally needs
  their permission. The save sheet says it in one line; the choice is the
  user's.

The owner asked for his two approved hits to come with the plugin. They were
cut from commercial recordings, so they cannot be in the repository or in a
package, renamed or not. They are installed as a kit on his machine, and the
plugin lists that folder by name (section 5), which is what he sees.

## 3. The kit file

`.askit` (`common/drumkit/kit_file.h`): RIFF/WAVE, 48 kHz, 32-bit float, one or
two channels, the samples end to end, plus one `askt` chunk of JSON
(`sonora.drum_kit/1`) with, per sample: drum (section 3.1), layer (0 softest, up to 4), round
robin (up to 8), frames, anchor, gain, level, whether it is a composite and of
how many hits. One file because a file slot copies one file by hash.

Reading is strict: unknown fields, gaps, wrong sizes, non-finite audio or
another schema refuse the whole file with a sentence. Caps: 64 MB, 64 samples,
1 s each. Sizes are checked against the bytes present before anything is
allocated.

Two channels, against the plan's "mono in v1": the hits the owner approved are
stereo, and folding one to mono changes the sound that was approved. Kits cut
by the extractor stay mono in v1. On a stereo insert a stereo sample plays as
it is; on a mono insert its two sides are averaged.

### 3.1 The drums

Kick 0, Snare 1, High tom 2, Mid tom 3, Floor tom 4 (`drumkit::Drum`); files and
commands say `kick`, `snare`, `high_tom`, `mid_tom`, `floor_tom`. The numbers are
the plugin's `drum` choices, so a drum is only ever added at the end. The toms
came by the owner's request of 2026-12-27, before any kit or session was saved
by a released version, so the schemas stay at 1.

One insert plays one drum, on that drum's own track: one AS Drum Trigger on the
kick, one on the snare, one on each tom. It is not a trigger for a whole kit on
one track. The detector's band follows the drum: the toms' starts at 90, 70 and
45 Hz. The leakage test does not tell one tom from the next; the key's Veto
does.

## 4. The sample lands on the hit

Owner: "it has to put the sound exactly on top of the original sound".

- **One definition of where a hit is**, `common/dsp/drum_anchor.h`: high-pass
  at 250 Hz, first crossing of 40 % of the peak in a window from 2 ms before to
  4 ms after, then the first local peak, to a fraction of a sample. The
  extractor, the WAV import and the live detector all use it.
- **`timing` is Aligned by default.** A plugin cannot place a sample on a hit
  it has not heard. This is an exception to ADR-0011 Amendment 3 ("every
  default reports 0 samples"), whose own reason, no surprise delay while
  mixing, is met by compensation: the latency is reported exactly and the
  track passes delayed by the same amount.
- **15 ms**, `ceil(0.015 * rate)` samples, with or without a kit: 2 ms the
  detector may be late, 4 ms of attack it must see, 4 ms a sample may start
  before its anchor, 5 ms that `offset` may ask for. The plan's 10 ms could not
  serve a negative offset or a sample with a lead. The kit format therefore
  caps a sample's lead at 4 ms, and the importer cuts a longer one.
- **Live** (0 ms) is the explicit choice for playing through the plugin. It is
  late by the detection time and says by how much.

Measured 2026-12-28 (`native_drumtrigger_leakage`, synthetic strokes, Reject 50 %,
40 strokes a pair): the snare is told from the other four pads every time, and
the kick and the three toms are never told from one another, the same at 5, 10
and 15 ms of attack. A longer attack buys nothing, so the constant stays; Veto
or a key bus is what separates those pads.

## 5. Kits are picked by name

`common/drumkit/kit_library.h` lists the kit folder: name, what it holds, size,
date, and a reason when a file is damaged. The plugin's kit menu shows this
list; the file chooser is only for a kit kept elsewhere. Loading is the
existing `plugin.file.set`.

The list has a second origin, **Factory**: one kit, "AS Factory Kit", a kick
and a snare, no toms (3 layers, 3 round robins each) that `common/drumkit/factory`
synthesises from general knowledge of the two drums. Nothing recorded, nothing
fitted to a recording, and no audio file in the repository or the package: the
interface writes it to `<user data>/sonora/drum-kits-factory/` at start
(`ensure_factory_kit`), because a file slot needs a file. It cannot be deleted
from the list. A sound recorded by the owner could join it; a hit cut from a
commercial recording never can.

## 6. A kit from WAV hits

`common/drumkit/hit_import.h` and `sonora-analyze drum-kit import`: one file
per drum is a kit; several of one drum are played in turn. The audio is kept
sample for sample at 48 kHz: no normalising, no filter, both channels. Another
rate is resampled; more than 4 ms before the anchor and more than 1 s in all
are cut, with fades only at the cut, and reported. A file over 10 s, silent or
with more than two channels is refused.

This path is complete without a separator, a song or a score, and is the first
one that works.

## 7. The hit document

`sonora.drum_hits/1` (`common/drumkit/hit_doc.h`) passes between the command
and the Drum Kit Maker: the source and region, the separation used with its
licence label, each hit with its measures, score, verdict, reasons as codes
(the window has the words), state, the composites, and one choice per drum:
none, **single hit**, composite, or set (layers and round robins).

A mix or a drum stem is searched for kick and snare only. **Toms are not found
by themselves**: the detector has no class for them and calls them snare or
other. Two ways work: a WAV hit per tom (section 6), or `--kind high_tom`,
`mid_tom` or `floor_tom` on that tom's own track, or on a region where it plays
alone; every hit that is not a cymbal is then that tom. One analysis gives one
tom, so a kit of several is put together from WAV hits. Finding toms in a full
kit is a follow-up.

A new document chooses the best kept hit alone. The plan's default was the
composite, because the average gains about 20 dB over the leakage; the owner
listened to both and preferred single hits. The composite stays one click away.

## 8. Parameters

Append-only ids (`plugins/native/drumtrigger/src/descriptor.cpp`): `bypass`,
`drum`, `threshold`, `reject`, `retrigger`, `key_mode`, `dynamics`,
`ref_level`, `mix`, `offset`, `polarity`, `tune`, `length`, `level`, `timing`,
`listen`; ranges in the plan section 3.2. Meters: `in`, `key`, `hit_level`,
`hit_kind`, `hit_count`, `suggest_offset`, `suggest_polarity`, `out`.

- No kit, a kit that does not load, or a kit without the chosen drum: the track
  passes untouched at any `mix`. Never silence.
- The same audio gives the same output at any block size and from any start
  point, except the first hits after a start.
- Nothing is learned in secret: Align and Set from track write parameters.
- `listen` is an audition: Off while the host renders offline.

## 9. What is verified

The tests exist (`dsp_drum_anchor`, `dsp_drumkit_*`,
`native_drumtrigger_contract`, `packaging_test-kit-leak-guard`); the plan's
slice table says what has been run. No sound quality, CPU or detection figure
exists yet.

## Alternatives rejected

| Rejected | Because |
|---|---|
| Live by default | the sample is late by design; the owner's first requirement |
| Embed the approved hits as a factory kit | they are parts of commercial recordings |
| Composite by default | the owner preferred single hits |
| A plain WAV in the plugin's slot | no drum, no anchor, no second piece; the import is one step |
| Offline replacement only | no blend by ear, no change of kit in the mix; a follow-up |
| Kit as a folder | a file slot copies one file; the session would lose its samples |
| Adaptive threshold | playback from bar 40 would trigger differently from a bounce |
