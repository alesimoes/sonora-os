# Tone Match (guitar)

## What it is

Tone Match takes a reference recording and your own clean guitar (a DI), and
searches the settings of Sonora's own processors (EQ, saturator, amp, cab, EQ)
until the DI sounds closer to the reference. The result is a chain of ordinary
inserts with visible values. It runs offline on this machine, with no network
(ADR-0309).

## In the window

Open it from a track's insert menu in Mix: **Tone Match...**

1. Choose or drop the reference file. Mark 5 to 30 seconds where the guitar is
   exposed ("Suggest 20 s", then "Use region", or drag the handles).
2. Choose the DI file ("Choose DI file..."). It must be at least 2 seconds.
3. If the guitar sits in a full mix, tick "Guitar in a mix" and pick HPSS
   (local).
4. Press **Match**. Five meters (Spectrum, Cab, Distortion, Dynamics, Fizz)
   show WITHIN, CLOSE or BEYOND and the best chain so far. Stop ends it with no
   chain kept.
5. The proposed chain shows as cards. "Open insert panel" shows every value.
6. **Apply** adds the inserts to the track as one undo step ("Tone Match:
   guitar"). Undo removes them all.

## Command line

    sonora-analyze tonematch <ref.wav> --region S:E --di di.wav
                   [--class guitar|kick|snare] [--isolate none|hpss|ml]
                   [--out report.json]

The region is 5 to 30 seconds. The report is JSON, to the file or stdout. Exit
0 means a report was written (a red result is still a result), 1 the pass
failed, 2 usage, 130 cancelled. `SONORA_DSP_QUICK=1` shortens the search.

## Drums (command line)

    sonora-analyze tonematch-drum <ref.wav> --class kick|snare --region S:E
                   --track owner.wav --session DIR [--track-region S:E]
                   [--mode auto|isolated|mix] [--isolate none|hpss|ml]
                   [--budget fast|best] [--good-enough on|off] [--out report.json]

It finds the clean hits of the reference region and of your own track (a hit
is clean when nothing else sounds within 400 ms for a kick, 300 ms for a
snare; the eight cleanest are used, at least four are needed), plays your
hits through a gate, EQ, transient shaper, compressor, saturator and EQ, and
searches the settings until your averaged hit measures like the reference's.
A track whose hits mostly sound like the other drum is refused ("class
mismatch"). Fewer than four clean hits exits 1 and says which side and to pick
another region.

The tuning of the drum cannot be changed by these processors, so a body pitch
that differs is reported as a residual and never as a match. In a mix (`--mode
mix`, or detected) the percussive part is taken with HPSS, which drops a
kick's low body; the result is Approximate at best. Voice (`--voice on`),
capture mode and `--isolate ml` are not in this build and exit 1 with that
message.

## How honest it is

Tone Match matches spectrum, distortion and dynamics of the region. It does
not reproduce the mix bus, the room, the microphone blend, the guitar, the
strings or your hands. When a meter stays red the window says what the chain
cannot reach. The tolerances are written in ADR-0309.

The reference name is only echoed back. It is never parsed or matched against
a list.

## "Approximate"

The saved card format of the neural Tone Match defines four levels: Exact (a
capture of the real chain), Matched (from an isolated guitar), Approximate
(from a full mix) and Not reached (ADR-0323). A match from a mix can never be
better than Approximate. The window you can use today does not show these
labels, and no neural model ships yet: `tonematch-neural` is not implemented.

## Limits

- Guitar only in the window. The Kick and Snare buttons are off. On the
  command line `tonematch --class kick|snare` is refused and points to
  `tonematch-drum` (below).
- Record DI, listening to the chain (A/B) and the ML stem model are off in
  this build, and the window says so.
- `--isolate ml` exits 1 with "ml stem model not installed" unless a model
  is installed.
- Harmonics need clear sustained notes. A busy or noisy reference shows them
  as invalid, not as a guess.
- With no amp capture installed the chain has no amp step. Apply does not load
  a capture or an impulse response. The note tells you which to choose.
- Apply needs enough free insert slots on the track, or it refuses with
  nothing applied.

## What it does not do

- It does not use a name, artist or product. It cannot "be" a named tone.
- It does not train or copy a capture from a reference.
- It does not touch other tracks.
