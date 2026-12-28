# Plan: dsp.drum_trigger - AS Drum Trigger: kick and snare replacement from hits cut out of a song

Status: approved; amended 2026-12-27 with the owner's requirements (section 0.1)
Written by: architect   Dispatched by: lead   Architect sign-off: architect 2026-12-27
Owner request, 2026-12-27: "we need samples; put in a song and it tries to get
a clean piece of the kick and snare to replace with in the drum trigger".
New item `dsp.drum_trigger` (not in the BACKLOG yet; the coordinator adds it).
Screens: `docs/design/drum-trigger.md`.
Binds: ADR-0011 (suite, Amendment 3), ADR-0029 (file slots), ADR-0058 (key),
ADR-0260 (preview voice), ADR-0325/0327 (drum match), ADR-0328 (separation),
ADR-0066, ADR-0004, ADR-0008 §1.

## 0. What exists and what was measured

Checked on main b9a996c52.

| Exists | Reused for | Missing |
|---|---|---|
| `plugins/analyze/src/drum/` (AS Drum Match, ADR-0325): `flux_onsets`, `detect_onsets` with kick / snare / hat / crash / bass classes, `ClassHitExtractor`, `HitMap` with a reason per refused hit | finding and first ranking of hits | no audio is ever cut; "clean" = no other *drum* onset in the window, it knows nothing of guitars, bass or clipping; a kick within 75 ms of a kick is called `Other`, and `Other` does not spoil a window, so a fast double kick passes as clean |
| `sonora-analyze separate` (ADR-0328): model or HPSS, licence state, NC label | drum stem out of a song | never run with a real separation model; layout `waveform_stems_v1` not verified against any published export |
| The two reference songs' work (`brain/research/2026-12-16-stem-separation-state-of-the-art.md`): offline 6-stem split and a per-piece drum split | the method the owner refers to | it ran by hand in a venv that is gone from this machine; the per-piece splitter has no licence and is not ONNX |
| Voice stage of AS Drum Match (ADR-0327 §3): onset trigger plus one-shot player | the trigger design | types only, `kVoiceAvailable = false`, no code |
| File slot (`plugin.file.set`), Plugin Files copy by hash (ADR-0029) | loading a kit, saving it with the session | - |
| `loop.preview.start` takes any absolute path (ADR-0260) | audition | - |
| Key input (ADR-0058, from an aux bus, one keyed insert per chain) | leakage rejection | - |
| `planning/plans/ai.tone_match_drums.md` put replacement out of scope for lack of samples | this plan supersedes that line | - |

**Measured for this plan** (2026-12-27; the two songs of the research note,
60 s each, 48 kHz; mix and 6-stem drum stem; hits from the installed
`sonora-analyze tonematch-drum`; a throwaway script, not committed).

Kick hits with their 400 ms window free of other drum onsets:

| Source | Hits found | Free window |
|---|---|---|
| Song A, drum stem | 181 | 10 |
| Song A, mix | 92 | 17 |
| Song B, drum stem | 87 | 44 |
| Song B, mix | 67 | 26 |

What is common to all hits over everything else, first 100 ms. "One" = a single
hit; "all" = the aligned average of every hit found:

| Kick | 40-110 Hz one / all | 110-400 one / all | 400-2k one / all | 2-6k one / all |
|---|---|---|---|---|
| A, mix | -3 / 20 dB | -12 / 10 | -21 / -2 | -24 / -4 |
| A, drum stem | 7 / 31 | 4 / 29 | -13 / 11 | -12 / 11 |
| B, mix | -7 / 10 | -11 / 6 | -21 / -4 | -17 / 1 |
| B, drum stem | 7 / 30 | 1 / 23 | -13 / 6 | -8 / 13 |

| Snare | 110-400 one / all | 2-6k one / all | Note |
|---|---|---|---|
| A, mix | -7 / 15 | -21 / 0 | 136 "hits": surely over-detected |
| A, drum stem | refused | refused | 0 and 1 clean of the 4 needed |
| B, mix | -13 / 5 | -23 / -5 | |
| B, drum stem | -2 / 12 | -10 / 3 | one 30 s half refused; 21 hits, 4 clean |

How to read it: the figures compare halves of the same set after aligning
them together, so a backing part that repeats with the drum counts as drum
(too optimistic), and hit-to-hit variation and jitter count as dirt (too
pessimistic above 2 kHz). They are not a listening test. They settle three
decisions:

1. **A separator is needed for a full mix.** One hit cut from the mix has more
   guitar and vocal than drum in every band.
2. **One hit cut from the separated stem is still dirty** above 400 Hz. The
   average of many aligned hits gains about 20 dB. So the main product is a
   **composite**, not "the cleanest hit".
3. **The snare is the weak side** and today's detector is not good enough on a
   separated stem. Slice S3 fixes that first, with a gate.

### 0.1 Owner requirements added 2026-12-27

They win over older text below; ADR-0400 records them.

1. **The sample lands exactly on the original hit**: anchor on anchor, to a
   fraction of a sample, latency reported and compensated. So `timing` is
   Aligned by default (15 ms, §3.2), and the kit format caps what a sample may
   hold before its anchor (4 ms).
2. **One chosen hit is a kit piece.** He listened to both and preferred single
   hits to the composite. The best hit is proposed and auditioned; the
   composite is an option, off by default.
3. **A kit from WAV hits, with no separator.** He keeps approved hits as WAV
   files. `drum-kit import` makes a kit of them sample for sample, stereo kept.
   His order: this path works first ("leave the trigger working with the WAVs").
4. **Toms** (same day, after the contract): High tom, Mid tom and Floor tom after
   Kick and Snare, in the kit, the WAV import, the plugin, its panel and the
   window. From WAV hits, or cut from a tom's own track or a region where it
   plays alone. One insert per drum track. Not done: finding toms in a mix or a
   whole kit. The factory kit has none.
5. **His approved hits are there when he opens the plugin**, by name, with no
   file chooser and no band's name. They come from commercial recordings, so
   they are a user kit installed on his machine only, never in the repository
   or a package. The kit menu lists the kit folder, after the
   factory kit (a synthesised kick and snare, `common/drumkit/factory`).

### What quality to expect (say this in the window too)

| Source the user has | Kick | Snare |
|---|---|---|
| Own multitrack or a solo break in the song | very good, real layers and round robin | very good |
| Drum stem already separated or bought | good | good to fair |
| Full mix, separator installed | good composite; single hits fair, with a watery click | fair: hats and cymbals under the wires, short or artificial tail; some songs give nothing usable |
| Full mix, no separator | fair below 400 Hz, dull or dirty above | not usable |

Also true in every row but the first: the hit carries the record's bus
compression, limiting and room; a mastered song has few real dynamics, so
usually **one velocity layer, not four**; lossy files lose the top.

## 1. Goal and user experience  (architect)

**A. Make a kit** (window "Drum Kit Maker", opened from the plugin's
`Make a kit...` button or the insert menu of a track):
1. Choose a file, or "use this track". Pick a region or the whole song. Say
   what it is: **Song (full mix)**, **Drums only**, **Kick only**, **Snare only**.
2. For a full mix the window says which separator will run, with its licence
   label ("NC model"), or "No separator installed: expect guitars in the
   hits", in place, before Analyze. HPSS is never used for the audio of a
   sample (it strips a kick's body); the choice is model or mix.
3. Analyze (child process, progress, Stop). Result: kick and snare lists, best
   first, each with a score, a verdict (Good / Usable / Poor), its reasons in
   words ("guitar under it", "next kick after 68 ms", "clipped", "cymbal tail").
4. Audition: click plays the hit; `In song` plays the same moment of the
   original. Accept or reject with keys. Nothing is accepted for the user:
   the best hits come *suggested*, and Save uses suggested + accepted.
5. Each piece is **one hit**, the best kept one, until the user picks another
   by ear. Composite (8 kept hits or more) and Set (layers and round robins)
   are choices beside it, auditioned the same way.
6. Save kit: a name; layers and round robins are built by the rules of §5.1.
   `Save and load` puts it in the plugin.

**A2. Make a kit from WAV hits** (first to work): "Add WAV hit..." in the same
window, one file for the kick, one or more for the snare, play, name, Save. No
analysis, no separator. Same as `sonora-analyze drum-kit import --save`.

**B. Replace**: AS Drum Trigger on the track of one drum.
1. Pick a kit from the menu (the kit folder, by name; `Other file...` last),
   choose the drum. The hit strip shows incoming hits:
   triggered, ignored and why.
2. Threshold and Reject with the strip in view; `Set from track` proposes them.
3. Mix 0-100 %: 100 replaces, less blends. `Align` finds offset and polarity
   between the live hit and the sample, and writes them in the two visible
   parameters.

**Local data rule.** Extracted audio is the user's data. Kits live in
`$XDG_DATA_HOME/sonora/drum-kits/` and, when loaded, in the session's Plugin
Files (ADR-0029), so a session given to someone else carries the kit: the save
sheet says so once. No kit is committed, packaged, shipped, uploaded, sent to
the assistant or included in a report. Tests use synthetic drums only.

Out of scope (follow-ups, not half features): finding toms by themselves in a
mix or a kit (section 0.1, 4); cymbals; per-piece
drum separation; offline print with a review of every trigger; MIDI.

Acceptance: QA §8 scenarios 1-6 run end to end.

## 2. Design  (visual-designer)

`docs/design/drum-trigger.md` (this branch): faceplate and Kit Maker, states,
control table, keys. The visual-designer reviews it before S5 starts.
Acceptance: every parameter of §3.2 is on the panel; both screens work at
1280x720 (#1390); no brand, song or artist name on any screen or test.

## 3. Contracts and integrations  (architect + dsp-engineer)

**Reserved: ADR-0400** `drum-trigger-and-user-kits`. Checked 2026-12-27:
0398 is the highest on any origin branch or open PR; 0395 and 0399 are left
free for work in flight (console channel). The coordinator confirms at launch.
**No protocol change (129 on main), no host wire change (7), no session
format change.**

ADR-0400 records:
1. The trigger is a plugin of its own, beside AS Drum Match, whose Voice stage
   stays reserved. Its trigger core may use `common/dsp/drum_trigger.h` later.
2. Amends ADR-0325 §2 ("never audio cut from a record"): that stays the rule
   for everything Sonora ships or fits. A kit the user cuts from a file on
   their own machine is user data, under the rule of §1.
3. Kit = one file (§3.1). 4. Detector state is fixed parameters, nothing
   learned in secret (§3.3). 5. Timing: Aligned is the descriptor default, an
   exception to Amendment 3 (latency 0) that the owner's requirement 1 needs.
6. Kits from WAV hits; the kit folder listed by name; the synthesised
   factory kit.

Alternatives rejected:
| Rejected | Because |
|---|---|
| Turn on AS Drum Match's Voice stage | its asset is one synthetic hit without layers, and its fit and state (32 ids) would carry a sampler; two products in one panel |
| Offline replacement only (print a new track) | sample-accurate, but no blend by ear, no change of kit in the mix; kept as a follow-up |
| Kit as a folder with an index | a file slot copies one file by hash; a session would be saved without its samples |
| Adaptive threshold | a bounce from bar 1 and playback from bar 40 would trigger differently |
| Offer the single cleanest hit only | measured: still dirty above 400 Hz; it is the default by the owner's ear, with the composite beside it |
| Ship the drum-piece separator | no licence, code cannot be read or ported (ADR-0328 §6) |

### 3.1 `common/drumkit/` (new neutral module, no platform header)

- `drumkit/kit.h`: `DrumKit {name, source_note, rate, vector<Sample>}`;
  `Sample {drum Kick|Snare|HighTom|MidTom|FloorTom, layer 0-3, round_robin 0-7, frames, anchor_frame,
  gain_db, level_db, composite, hits_averaged}`. Float, 1 or 2 channels: an
  imported hit keeps its two, the extractor writes 1 in v1. `anchor_frame` may
  be a fraction and is at most 4 ms from the start.
- `drumkit/kit_file.h`: `read_kit`, `write_kit` for `.askit`: a RIFF/WAVE,
  48 kHz float32, samples end to end, plus one `askt` chunk of JSON (schema 1).
  Any audio editor opens it. Strict read, refused in words, never clamped.
  Caps: 64 MB, 64 samples, 1 s per sample. Written through temp + rename.
- `drumkit/hit_doc.h`: `sonora.drum_hits/1`, the window's document: source
  (path, region, kind), separation used (path, model, licence label), and per
  hit `{id, drum, onset_frame, clean_frames, score, verdict, reasons[],
  peak_db, state none|suggested|accepted|rejected}` plus the composites' parts
  and one choice per drum: none, single, composite, set. Reasons are codes with
  a value; the window has the words.
- `drumkit/kit_library.h`: the kit folder listed by name, save, delete; the
  Factory origin. `drumkit/factory.h`: the synthesised kit. `drumkit/hit_import.h`: a kit from WAV hits.
  `drumkit/fakes.h`: a synthetic kit and document for every other slice.
- `common/dsp/include/sonora/dsp/drum_anchor.h`: the one definition of "where
  a hit is" (first crossing of 40 % of the peak of the 250 Hz high-passed
  copy, then the first local peak). The extractor and the plugin both use it;
  two definitions would be a constant timing error.
- `tools/module-deps.allow`: `common/drumkit -> common/json`,
  `common/audiofile`, `common/base`; `plugins/analyze`, `plugins/native`,
  `ui/drum_kit`, `ui/qt` -> `common/drumkit`.

### 3.2 Plugin parameters (append-only ids)

`plugins/native/drumtrigger`, id `org.sonora.drumtrigger`, UID `SNdt` / `SMdt`,
display `AS Drum Trigger`, side-chain input, one file slot `kit` (`askit`).

| id | Range | Default | Meaning |
|---|---|---|---|
| `drum` | Kick, Snare, High tom, Mid tom, Floor tom | Kick | which drum of the kit |
| `threshold` | -60..0 dBFS | -24 | a hit's peak must pass it |
| `reject` | 0..100 % | 50 | how unlike the drum a hit may be |
| `retrigger` | 10..200 ms | 35 | shortest gap between two hits |
| `key_mode` | Off, Veto, Trigger | Off | key input: Veto = louder there means leakage; Trigger = detect on the key |
| `dynamics` | 0..100 % | 60 | how much the hit's level moves the sample |
| `ref_level` | -40..0 dBFS | -10 | the hit level that plays the top layer |
| `mix` | 0..100 % | 100 | 0 track, 100 replaced |
| `offset` | -5..+5 ms | 0 | sample against the live hit |
| `polarity` | +, - | + | |
| `tune` | -12..+12 st | 0 | resampled off the audio thread (`reconfigures`), not live |
| `length` | 20..1000 ms | 1000 | fade of the sample's tail |
| `level` | -24..+12 dB | 0 | sample level |
| `timing` | Live, Aligned | Aligned | 0, or 15 ms look-ahead reported as latency (`reconfigures`): 2 late detection + 4 attack + 4 sample lead + 5 `offset` |
| `listen` | Off, Sample, Rejected, Key | Off | never saved as anything but Off |

Meters (<= 8): `in`, `key`, `hit_level`, `hit_kind` (0 none, 1 triggered,
2 below threshold, 3 leakage, 4 too soon), `hit_count`, `suggest_offset`,
`suggest_polarity`, `out`.

### 3.3 Rules of the contract

- **No kit loaded or a kit that does not load: the track passes untouched at
  any `mix`**, and the panel says so. Never silence.
- Same audio in, same audio out, whatever the block size and wherever playback
  started: round robin is chosen by a hash of the hit's own quantised peak and
  energy, moved by one when it repeats the last. The start point can change
  only the first hits after a start; a test bounds it.
- `Align` and `Set from track` write ordinary parameters (undo works).
- A kit is handed to the audio thread by an atomic pointer swap, freed on the
  control thread, as `cab` does. A playing hit finishes on the old kit.

### 3.4 Command

    sonora-analyze drum-kit import --name NAME [--kick FILE]... [--snare FILE]...
        [--note TEXT] (--out kit.askit | --save [--replace])      (complete in S0)
    sonora-analyze drum-kit analyze <audio> --kind mix|drums|kick|snare
        [--region S:E] [--separate auto|model|none] --work DIR --out hits.json
    sonora-analyze drum-kit audition --hits hits.json --id N|composite-kick|composite-snare --out x.wav
    sonora-analyze drum-kit build --hits hits.json --name NAME (--out kit.askit | --save [--replace])

Exit codes of ADR-0046. `analyze` keeps stems and cuts in `--work` (the
user's cache folder); the window removes it on close, and on the next start
if it crashed.

PR-1 (contract, small, first): ADR-0400, INDEX line, `common/drumkit` headers
with the real reader/writer, `drum_anchor.h`, the parameter table, a fake
processor (passes dry), the command with `import` real and the rest a stub
(exit 1), fakes, tests `dsp_drum_anchor`, `dsp_drumkit_contract`, `_library`,
`_hit_doc`, `_import`, `native_drumtrigger_contract`.
Acceptance: round trip bit exact; every cap and bad file refused with a
sentence; `tools/check-deps.sh` clean.

## 4. DAW core  (rt-engineer)

N/A - insert, file slot, key, telemetry, latency and preview exist; no model,
session or engine change.

## 5. Plugins, DSP, host  (dsp-engineer)

### 5.1 Extraction (S3, S4), `plugins/analyze/src/drum_kit/`

1. **Detect** on the mix and on the stem. Reuse `flux_onsets` and the class
   features. New for this use: the whole song in chunks (no 30 s limit),
   a double-kick check by level rise instead of the 75 ms rule, and a second
   pass that compares each hit with the median of its class (correlation of
   the aligned first 60 ms) to throw out wrong classes. `drum/` behaviour for
   AS Drum Match does not change (its tests stay as they are).
2. **Score 0-100**, each part kept in the document: free time to the next drum
   onset; level left just before the hit; the rest of the mix against the stem
   in the first 100 ms, per band (separator artefacts grow there); flat tops
   (3 or more samples at the local ceiling); cymbal energy after 60 ms;
   likeness to its class. Good >= 75, Usable >= 50; a flat top or an overlap
   under 120 ms caps at Usable. Thresholds are first guesses; S4 sets them.
3. **Composite**: align by anchor then cross-correlation to a fraction of a
   sample; at each moment average only the hits that are still free of the
   next onset, so the tail comes from the few hits with room; reject outliers;
   fade out where fewer than 4 hits remain.
4. **Kit**: hits sorted by level. A spread under 6 dB gives one layer, under 12
   two, else up to 4; at least 2 hits per layer; up to 8 round robins. With
   Set and enough hits, round robins are composites of separate groups of hits
   (8 or more each), else the single composite.
5. Tail: natural until the window's end or the next onset minus 5 ms, then a
   raised-cosine fade. No synthetic tail in v1.

### 5.2 Separation for real (S1, its own PR)

Find out whether a published ONNX export of the 6-stem or 4-stem separator
fits `waveform_stems_v1`; if it takes a spectrogram too, add that layout. Per
machine, NC label, never downloaded by Sonora (ADR-0328 stays). Report time and
memory on a whole song (the old run: 1:36 and 6.3 GB for 214 s). When memory
is short the command says so and stops. The feature does not wait for this PR:
"Drums only" works without it.

### 5.3 Plugin (S2), `plugins/native/drumtrigger/`

- Detector: band filter for the drum, fast and slow envelopes, threshold with
  hysteresis. Within `retrigger` nothing fires; after it a hit must rise 6 dB
  over the decaying envelope of the last one, so a kick's own tail never
  retriggers and a real second stroke does.
- Leakage: shape of the first milliseconds (rise time, low / mid / high
  balance) against the kit's own sample, scaled by `reject`. The attack seen is 4 to 6 ms, under half a
  cycle at 50 Hz, so kick against floor tom will not be told apart by this
  alone: that is what Veto is for (window +/-5 ms, 6 dB).
- Playback: 4 voices; a new hit fades the previous in 12 ms; Aligned puts the
  sample's anchor on the hit's anchor to a fraction of a sample; Live plays at
  detection and shows its measured delay.
- Kit resampled to the session rate at load. No allocation, lock or file in
  `process`. CPU class A (p99.9 <= 20 us at quantum 128).

Deliverables: files under 500 lines, one per concern: `detector`, `leakage`,
`voices`, `kit_slot`, `align_suggest`, `processor`; `quality.json`, golden
files, `docs/plugins/help/drumtrigger.json`.

## 6. UI  (ui-engineer)

- `ui/drum_kit/`: model and process runner, on the pattern of
  `ui/guitar_layer` (S5a). `DrumKitWindow.qml` with small parts, in
  `AiWindows.qml` (S5a). `FaceplateDrumTrigger.qml`, hit strip item (S5b).
- Kit menu = `drumkit::list_kits`, then `plugin.file.set`: one undo step, since
  Aligned is already the default. `Other file...` opens the chooser.
- Files > "Kits" list: name, date, source note, size, Delete (asks).
Acceptance: UI tests with the fake runner: analyze, reject one, accept one,
save, load; the no-separator and no-hits states; keyboard only.

## 7. Tests  (tester; synthetic audio only, from `drum_kit_synth.h`)

| Test | Bar |
|---|---|
| `drumkit_contract` | §3 PR-1 |
| `dsp_drum_kit_detect` | dense mix with bass, guitars, hats: kick and snare recall >= 90 %, class precision >= 95 %; double kick at 60 ms seen as two and both marked overlapped |
| `dsp_drum_kit_composite` | 16 hits at 0 dB drum to backing: composite >= 9 dB better than the single best; attack rise within 0.3 ms of the truth |
| `dsp_drum_kit_score` | known dirty hits (clipped, cymbal, overlap, guitar) rank under known clean ones, each with its reason |
| `native_drumtrigger` | recall >= 99 %, false <= 1 % on a kick track with snare leakage 12 dB down; strokes 55 ms apart all fire; no double fire on a 400 ms tail; Aligned within 0.1 ms; `mix` 0 is the input delayed, bit exact; no kit passes dry |
| `native_drumtrigger_determinism` | same output for blocks 1, 64, 128, 1024; two start points agree after the second hit |
| `native_drumtrigger_rt` | kit swap while playing under RTSan |
| `native_drumtrigger_veto` | snare bleed 3 dB under the kick fires without Veto, not with it |

Labels `dsp`, `native`, reachable from `sonora_portable`, under 60 s with
`SONORA_DSP_QUICK=1`. Contexts: sonora-plugins, sonora-ui. The implementer
pastes the output of `tools/local-ci.sh --dry-run` in the PR.

## 8. QA  (tester)

1. Synthetic song, "Drums only": analyze, reject, save, load, replace, bounce;
   the bounce equals playback.
2. Song without a separator: the warning appears before Analyze; the verdicts
   do not claim Good.
3. Double kick track at 16ths, 220 bpm: every stroke once.
4. Snare track with hat and kick leakage: Reject, then Veto from the kick bus.
5. Save, close, reopen on a session folder moved elsewhere: the kit plays.
   Then with the kit file damaged: dry track and a message, not silence.
6. Stop in the middle of Analyze: no file left, window usable.
7. **Owner, by ear** (cannot be automated): his two reference songs, kick and
   snare, composite against single hit, then on his own drum tracks. The
   composite rule and score thresholds are only final after this.

## 9. Quality checks

RTSan on `drumtrigger`; `rt-safety-auditor` on S2; ASan nightly; CPU figure by
`tools/plugin-bench-hw.sh`. Code-review focus: kit lifetime across the swap,
untrusted `.askit` parsing (sizes before allocation), one anchor definition.
Leak guard: `.gitignore` gets `*.askit`; `tools/pre-pr.sh` refuses one in the
diff; `tools/package.sh` refuses one in the staged tree (S6).
Docs: help JSON, `docs/design/drum-trigger.md`, a model card if S1 needs one.

## 10. Code standards

`.claude/rules/code-structure.md`, `testing-and-flakes.md`,
`gates-and-checks.md`, `design-faceplates.md`. Own names; no artist, song or
brand in code, strings, fixtures or presets.

## 11. Dependencies and order

PR-1 contract, then PR-2 (separator, alone) and PR-3 (the feature) in parallel.
PR-3 = S2 + S3 + S4 + S5a + S5b on one branch: a trigger without kits, or a kit
maker without a trigger, is half a feature. S6 goes with PR-1, so the guard is
there before the first kit exists.

| Slice | Agent | Difficulty | Risk | Tier | Sub-branch | Starts from | Files |
|---|---|---|---|---|---|---|---|
| S0 contract, ADR-0400 | dsp-engineer | M | high | opus | feat/drum-trigger-contract | main | `common/drumkit`, `common/dsp/.../drum_anchor.h`, stubs, deps |
| S6 leak guard | harness-engineer | S | high | opus | same branch | S0 | `.gitignore`, `tools/pre-pr.sh`, `tools/package.sh` |
| S1 separator runs for real | researcher, then dsp-engineer | M | med | sonnet | feat/separation-real-model | main | `plugins/analyze/src/separation` |
| S2 plugin | dsp-engineer | M | med | sonnet | feat/drum-trigger/plugin | S0 | `plugins/native/drumtrigger` |
| S3 detection for extraction (gate, below) | dsp-engineer | M | med | sonnet | feat/drum-trigger/extract | S0 | `plugins/analyze/src/drum_kit` |
| S4 score, composite, kit build, command | dsp-engineer | M | med | sonnet | same as S3 | S3 | same, `app/cmd_drum_kit.cpp` |
| S5a Kit Maker | ui-engineer | M | med | sonnet | feat/drum-trigger/window | S0 | `ui/drum_kit`, `ui/qt` |
| S5b faceplate | ui-engineer | M | med | sonnet | feat/drum-trigger/face | S0 | `ui/qt` |
| S7 tests, QA | tester | M | low | sonnet | feat/drum-trigger/tests | S2-S5 | tests |

**Gate after S3**: before S4 and S5a spend time on polish, S3 runs on the
owner's two songs (local files, results as numbers only) and reports how many
kick and snare hits it finds and a composite of each for the owner to hear. If
the snare is still not usable from a full mix, the window ships with "Snare
from a full mix: not reliable" and the feature is centred on drum stems; it is
not a reason to stop the trigger.

Integrator: `integrator`.
Single PR title: `AS Drum Trigger: kick and snare replacement with kits cut from your own songs`

## 12. Risks and open questions

| Question | Recommended default |
|---|---|
| Rights on a sampled record | local use only, enforced by §1 and S6. Releasing a song that contains hits cut from someone else's recording normally needs that owner's permission: the save sheet says so in one line and keeps the source in the kit; the decision is the user's |
| Is a separated snare good enough? | not known; measured signs are poor. Gate after S3 and scenario 7 |
| Does a published separator export fit our adapter? | unknown; S1's first task. Until then the user brings a drum stem |
| Latency default | decided by the owner: Aligned, 15 ms, reported and compensated; Live (0) by choice |
| Is 4 to 6 ms of attack enough to reject leakage? | unmeasured; S2 reports false triggers at 5, 10 and 15 ms and raises `kAnchorPostMs` (and so the latency) if it loses, before the plugin is installed |
| Replace or blend by default | 100 % |
| Kick and snare in one kit | yes, one file; the plugin picks one |
| Stereo hits | an imported hit keeps both channels (the owner approved it so); hits cut by the extractor are mono in v1 |
| Hits kept by default | one per drum: the best suggested one (75 or more is suggested) |
| Keep the hats that bled into the track when replacing? | no in v1 (100 % mutes them; blending keeps them); "duck instead of mute" is a follow-up |
| Where kits live | `$XDG_DATA_HOME/sonora/drum-kits/`; a loaded kit is also copied into the session |
| Automatic Align | no, a button; nothing moves by itself during a mix |

## 13. Done =
- [ ] contract PR merged (ADR-0400, leak guard)
- [ ] S3 gate reported, with composites for the owner
- [ ] every slice merged into the feature branch by the integrator
- [ ] tests of section 7 pass (commands and output in the PR)
- [ ] QA scenarios 1-6 done; 7 listed as waiting on the owner
- [ ] quality checks of section 9 reported
- [ ] `tools/pre-pr.sh` clean; no file past ~500 lines
