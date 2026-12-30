# Tone Match (guitar)

## What it is

Tone Match takes a reference recording and your own clean guitar (a DI), and
searches the settings of Sonora's own processors (EQ, saturator, AS Amp as the amplifier, AS Amp with
Head off as the cabinet, EQ)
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

## Neural fit (the MODE block)

Português: [tone-match.pt.md](tone-match.pt.md)

Checked on 2026-11-29. What works and what does not, in order:

| Step | State |
|---|---|
| The window's MODE block, Match, progress, RESULT, Library and Tone tabs | built, tested with a scripted trainer |
| `sonora-analyze tonematch-neural` | runs; needs the trainer (below) |
| A kept model saved in the session (`assets/tonematch/<sha256>.nam` and `.card.json`) | works |
| The AS Tone Match plug-in (LV2 and VST3) loading that model and playing it | works; tested in Sonora's plug-in host |
| **Apply** putting the model on your track | built and tested in parts (below); not yet checked by ear in the running application |

So a neural fit can now be applied from the window. What "tested in parts"
means: the window's steps are tested against a scripted engine, and the
plug-in is tested in the real plug-in host (the model loads, plays, is saved
with the session and plays the same after reopening). Nobody has yet run the
whole path in the application and listened. If Apply fails for you, the notice
on screen says why; **Native chain instead** still applies the chain result.

### Apply

1. Stop the transport. A model cannot be loaded while a take is recording.
2. Press **Apply**. Sonora adds one insert, **AS Tone Match**, with the
   ten values of the Tone tab. This is one undo step.
3. As soon as the insert is running, Sonora loads the fitted model into it.
   You do nothing; it usually takes under a second.
4. Sonora keeps a copy of the model in the session's `Plugin Files` folder, so
   the session still plays on another machine.

If the model cannot be loaded, a notice stays on screen. It starts with "The
model was not loaded into Tone Match:" and gives the reason. The insert stays
on the track and passes the signal through unchanged, never silence.

| The notice says | What to do |
|---|---|
| plugin.files is not offered | The engine is older than the window. Update Sonora, then press Apply again. |
| the plug-in is not running | The insert is down or the plug-in is missing. Check the insert slot, then Undo and Apply again. |
| stop the take first | Stop recording, then Undo and Apply again. |
| over the class E budget | The model is too heavy for this machine in real time. Fit again with **Fast**, or use **Native chain instead**. |

In every case the fitted model is still in the session folder
(`assets/tonematch`), and Undo removes the insert.

The copy in `Plugin Files` holds three files: the model, its card and its Eco
variant. So after you reopen the session, or open it on a slower machine, the
plug-in still falls back to Eco by itself when the full model is too heavy.

### What you need first (once per machine)

The trainer is not in the installed package (it needs PyTorch, about 3 GB). It
runs from Sonora's source tree:

1. `tools/train.sh setup` (downloads about 3 GB into `training/.venv`).
2. Build `neural-render` (`tools/micro-build.sh`), then
   `tools/train.sh library build` to make the base models.
3. Start Sonora with `SONORA_TRAIN_SH` set to the full path of
   `tools/train.sh`.

Without step 1 or 3 the window says "Fit failed: the trainer is not installed
on this machine" and names these steps. The fit itself runs on the CPU. No
trained Tone Match model ships with Sonora, and none is in the repository.

### In the window

1. Choose the reference, the region and the DI as above.
2. Under **MODE** choose one:
   - **Paired capture**: also give "Dry of the same take" (**Choose file...**).
     Up to Exact capture.
   - **Isolated stem**: the reference is a guitar alone. Up to Matched.
   - **Mix**: the reference is a full mix. Up to Approximate.
3. **Budget**: **Fast** or **Best**. "Stop when good enough" ends the fit early.
4. Press **Match** (**Start on CPU** when the window asks you to confirm).
   **Cancel** stops; **Keep best so far** keeps the best model, when one beat
   the chain.
5. **RESULT** says "Kept: neural model" or "Kept: native chain". The network is
   kept only when it scores better than the chain. It is never worse.

The four levels are Exact (a capture of the real chain), Matched (from an
isolated guitar), Approximate (from a full mix) and Not reached (ADR-0323).

### Live and Eco

The plug-in's **Model** control has three positions: **auto**, **model** and
**eco**. The full model is used for the best sound. Eco is a smaller network
made by the same fit, for a machine where the full one is too heavy for
real-time use. In auto, the plug-in times the full model when it loads and
falls back to Eco by itself; when neither fits, the signal passes through and
the status says why. Sonora has no separate "Live" switch: auto is the mode to
record with.

### Command line

    sonora-analyze tonematch-neural <ref.wav> --region S:E --di di.wav
                   [--dry dry.wav] [--mode auto|capture|isolated|mix]
                   [--budget fast|best] [--good-enough on|off]
                   --session DIR [--out report.json]

Exit 0 means a report was written ("not reached" is still a report), 1 the
pass failed (a file cannot be read, no trainer), 2 usage, 130 cancelled.

### Warm start (not active)

`tonematch --warm-start auto` can start the chain search from a small model's
guess (ADR-0310). No such model ships: every report says
`warm_start: none (no model)`, and the search runs as it always did.

Checked on 2026-11-29. What is there and what is missing:

| Part | State |
|---|---|
| `--warm-start auto` as the default, and the report line | works |
| ONNX Runtime in the application build (`tools/build.sh`) | on |
| The program that trains the small model (`tools/train.sh predictor`) | written; runs from Sonora's source tree |
| A trained model in the model list | **none**: the one we trained did not pass its test |

A model is added only after a measurement shows it saves at least 30 % of the
search's work and never ends with a worse result (ADR-0310). We trained one on
sounds made by Sonora's own plug-ins and measured it on 150 searches. It saved
0 % by that rule, so it was not added. It never made a result worse. The
figures are in `brain/research/2026-11-29-tone-predictor-gate.md`.

Nothing changes for you: the search decides the result, with or without a
model.

### Licence of a fitted model

The model's card records how it was made. It is marked personal,
non-commercial, and the window shows **NC model**, when a non-commercial
separation model or non-commercial base weights took part in the fit. The
label says nothing about the reference recording itself: whether you may
imitate or publish a tone taken from someone else's record is for you to
check. Sonora stores none of the reference's audio, only its sha256. See
[Model licences](model-licences.md).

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
