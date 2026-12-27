# Usability review: EQ, tonal, finishing and assistant tools, 2026-12-27

Study only: no source change, no build, no commit. Written from the seat of a studio engineer who
inserts the plugin and tries to get a result. It complements `2026-12-27-audit-plugins.md` (dead
controls, per-parameter effect) and `2026-12-27-audit-ui.md` (windows); it does not repeat them.

## What was checked, and how

- **Measured**: the installed package `sonora 0.0.1+20261224170130.g6482701d4` (2026-12-24, so
  **older than main**: it has none of #1387, #1388, #1389, #1390 nor today's fix branches), bundles in
  `/usr/lib/lv2`, and `sonora-analyze` from the same package. AS Tonal Trim is not in the package; its
  measured build is the owner's dev bundle in `~/.lv2` (2026-12-26).
- A throwaway ctypes LV2 host (48 kHz, 256-frame blocks, i7-11800H) ran each bundle on synthetic
  signals (pink noise, sines, a swept-sine kick, a noise-burst snare, a harmonic "voice", mains hum)
  and on 20 s **copies** of the stems in `/mnt/dados/sonora-test-stems/uofend` (rough mix, kick,
  snare, tom, hi-hat, overheads, bass, one guitar). Scratch files were deleted afterwards.
- **Read, not run**: the editors, from `integration/2026-12-27` (`ui/qt/src/plugin_face_racks*.cpp`,
  `InsertPanel.qml`, the assistant windows). Nothing was opened on screen and the running
  application was not touched, so **the 1280x720 fit and every on-screen statement are unverified**;
  #1390 ("everything reachable at 1280x720") is on main and was not measured.
- CPU figures are one run each in a Python host while another build loaded the machine: read them
  as relative only. No CPU class is claimed.
- `origin/main` and the branches were not built: "fixed on a branch" means the commit exists.

## What today's work already addresses (not measured)

| Change | Where | Covers |
|---|---|---|
| #1387 | main | AS EQ: a graph node keeps its drag, plot reaches 24 dB, nodes tagged HP/LS/B1, band keys. Its own message says nothing was built or run locally. |
| #1388 | main | AS Tonal Trim: reference file box first, loaded / in use / refused state, paths with spaces. |
| #1390 | main | Editors reachable at 1280x720. |
| `feat/live-reconfigure` | integration | Parameters that needed a re-activation (EQ `mode`, Tonal Trim `mode` and `match_band`, Finisher `quality`). |
| `fix/audit-dehum-finisher-limiter-tonaltrim` | integration | De-Hum Auto at 60 Hz; Finisher controls say when they act; Tonal Trim takes dense files in Adaptive and a recording as reference. |
| `fix/dead-controls-removed` | integration | Finisher `ceiling` gone from the panel; Track Finisher macros drawn only on a role that has them; Master Assistant "Open Mix Balance" works. |

Everything below that is **not** in this table is open.

## Across all of them

- **No presets.** `InsertPanel.qml` says so itself: the engine's preset store has no interface
  message. A/B exists; a starting point per instrument does not. Size L (engine + UI), and it is
  the single thing a user of any modern suite expects first.
- **No output safety and no meters on the units that add gain.** AS Transient and AS Vocal Balance
  declare no meter at all; Track Finisher, Transient and Sub put peaks over 0 dBFS at ordinary
  settings (figures below).

## Per plugin

### AS EQ: good DSP, needs the editor fix confirmed and a few modern features (S-M)

- Measured: default nulls (0.00 dB). Bell +6 dB, Q 1 at 1 kHz reads +6.00 at centre, +3.96 / +3.97
  at 707 / 1414 Hz (symmetric). High-pass 80 Hz, 24 dB/oct: -3.0 dB at 80, -24.1 at 40, -48.2 at 20.
  A +12 dB bell at 16 kHz is not cramped (+6.9 dB at 20 kHz). A 12 dB step of a shelf is smoothed
  (no click above the signal's own slew).
- **`mode` is nearly redundant**: "analog matched (2x)" costs 69 samples of latency and differs from
  zero latency by 0.3 dB at 20 kHz and 0.8 dB at 22 kHz on that same bell. Remove it or keep it out
  of the faceplate. S.
- The owner's "points cannot be adjusted" is the drag bug #1387 fixes; **not in the installed
  package, and never run on screen**. First thing to verify once the integration build exists.
- The big HIGH-PASS and LOW-PASS knobs do nothing until IN is pressed (measured 0.00 dB): turning
  the knob should switch the filter in. S.
- Missing against a current parametric EQ: band listen (solo a band while sweeping), a type per
  band (the four bells cannot become a shelf or a notch), mid/side or per-channel, a dynamic band,
  auto gain. Whether a spectrum is drawn behind the curve was not checked. M each; band listen first.

### AS Tonal Trim (dev build): needs fix (M)

- Match works when everything is right: reference = the same guitar through a known EQ (-5.2 dB at
  220-400 Hz, +5.1 at 2-4 kHz) gave -4.2 and +6.4 dB after learning. Latency 4096 reported.
- **Level jumps**: Adaptive at default drops the level by 2.2 dB on a guitar, 1.7 on a bass, 0.8 on
  the mix (Level match is off by default; on, it is -0.03 dB). Match **raises** the level by 3.4 dB
  (600 points) to 4.8 dB (27 points). Both make A/B meaningless. Default Level match on, and
  normalise the Match curve to 0 dB mean. S.
- **Silent failures** (the panel state of #1388 covers the first three, unmeasured): file loaded
  with Target on Neutral = 0.0 dB; Target File with no file = 0.0 dB; a WAV path = 0.0 dB (a
  recording as reference is on the fix branch); Match set while running = stays Adaptive
  (live-reconfigure).
- **Wrong band, no warning**: a guitar-band file (80 Hz - 6 kHz) with Match band = Mix cuts 8 to
  12 dB everywhere (-6.0 dB overall). Refuse or fade a file that does not cover the band. S.
- The reference must be a JSON of points made by `tools/timbre_match.py` (needs scipy and ffmpeg).
  A studio user expects: drop a recording, or press Learn on a reference track. The fix branch's
  "recording as reference" is the right direction; a Learn button from a sidechain is still missing. M.
- Nothing is applied for the first seconds and nothing says "learning" in the audio; the panel
  needs the learning progress. S.
- Adaptive costs roughly 10 times AS EQ in this host; on eight guitar tracks that matters. Bench it.

### AS Finisher (master): remove, or merge into the mastering work

- What it is, measured: an adaptive tone trim of about +-2 dB toward a profile, a limiter at the
  ceiling (a 14 dB hot input came out at -1.1 dBFS, 11.5 dB of reduction), and in Modern a loudness
  stage that is a hard clipper (Loudness 200 %: +4.3 dB RMS, crest 15.4 -> 9.3 dB).
- On the real rough mix the default moves no band by more than 1.5 dB and the level by 0.01 dB: the
  user hears nothing. "Rock, amount 100" is +-1.1 dB. **Amount 0 still changes the bands by up to
  0.8 dB** (Open, Width, Dynamics keep acting).
- **Engine = Modern with Role = None is bit-identical to Classic.** The switch looks dead.
- Modern + Dense is the only setting that does what the owner asked of a master (+4.5 dB at
  20-60 Hz on the mix) and it pays with -2.4 dB at 500 Hz - 1 kHz, 2 dB of crest and about twice the CPU.
- No loudness target in LUFS, no loudness meter, no reference. 43 parameters, about half on the panel.
- It overlaps AS Tonal Trim (same trim engine and layout), AS Mastering and the Master Assistant.
  The owner already judges it unused. Recommendation: stop work on it; carry Dense's low-end path and
  the ceiling into `native-mastering-v2`; hide it from the browser once that ships.

### AS Track Finisher: unusable as shipped; needs fix (L) or fold into the role rack

- **Tone jump on insert.** The default is Classic with profile "Vocal" whatever the track. Measured
  on the stems: kick +5.5 dB at 500 Hz - 1 kHz and peak -0.2 -> **+2.1 dBFS**; bass +9.3 dB and
  guitar +10.2 dB at 8-16 kHz (hiss), although Range reads 4 dB; hi-hat +6.4 dB at 1-2 kHz.
- **Roles overshoot and clip**, with Level match on: Snare +5.3 dB RMS, peak **+7.0 dBFS**; Overheads
  +1.9 dB, peak +2.5 dBFS; Bass +10.2 dB at 1-2 kHz; Kick -2.3 dB at 20-60 Hz and +5.3 dB at
  8-16 kHz (it removes the weight it is meant to give); Toms -8.5 dB at 20-60 Hz.
- **Role, the control everything depends on, is not on the faceplate** (19 choices in the generic
  list under it); the macros now appear and disappear with it (dead-controls branch).
- Amount 0 on the bass still adds +3 dB at 8-16 kHz.
- Fix list: default role None and a flat start (S); Role as the first control (S); a ceiling or at
  least an over lamp, and Level match that holds (M); re-fit or bound the role curves, +-6 dB at
  most (L, with the role-rack work). It has no reason to exist beside the role rack otherwise.

### AS Vocal Balance: unusable on its own; merge or give it a finder (M)

- It is five fixed narrow bands (280, 1000, 3300, 4600, 7500 Hz), not a resonance finder. Measured
  on a harmonic voice: a +12 dB resonance exactly at 3.3 kHz is cut 1.3 dB at default and 8.0 dB at
  Depth 100 / Threshold 0; **the same resonance at 660 Hz is cut 0.0 dB at any setting**; sibilance
  at 5.5-9.5 kHz is cut 0.0 dB at default and 1.6 dB at maximum.
- The band frequencies and cuts are not on the faceplate, and it declares **no meter and no curve**:
  nothing shows that it is working. Only Vocal Glue's Seat sets the bands.
- Recommendation: either make it what its name promises (bands that find the resonances, a
  reduction display, band nodes on a graph), M-L, or drop it from the browser and keep it as the
  processor Vocal Glue drives. As a hand tool it is redundant with AS De-esser and AS Multiband.

### AS De-Hum: unusable in Track mode (the default); Notch works (M)

- Auto never finds 60 Hz (fix on the branch, unmeasured). 50 Hz Auto locks after a few seconds.
- With Mains = 60, Track mode removes the hum **only while the hum is louder than the programme**:
  hum at -30 dBFS alone -30 dB; under pink noise at -40 dBFS RMS about -30 dB; under noise at
  -32 dBFS, or at -40 dBFS under the real guitar: **0 dB**. Hum under playing is the stated use.
- **Hold made it worse**: learn on 5 s of hum alone, Hold, guitar enters: the harmonics came out 2
  to 8 dB **louder** than the input (one case, exact 60.000 Hz hum).
- Notch mode does the job: -22 to -31 dB under the real guitar, 0.1 to 0.4 dB lost from a clean bass.
- Fix list: regression tests first (hum under programme; Hold); make Notch the default until Track
  holds under programme (S); then the tracker (M).

### AS Sub: good on bass; small fixes (S)

- Measured: 82.4 Hz in gives 41.2 Hz at -6 dB re the note, as the panel says; follows the real
  bass (+1.2 dB RMS). Zero latency.
- **Weak on a kick**: the real kick gained 1.5 dB at 20-60 Hz at default; "weight for kick and toms"
  needs a different mode (a triggered tuned sine with a decay). M, and this is the owner's stated want.
- "Wide 45-160" follows a 41 Hz note and writes **20.6 Hz at the full level**: a floor at about
  30 Hz is missing. S.
- Unpitched material makes rumble (pink noise +1.6 to +2.6 dB below 60 Hz; the guitar gained 38 dB
  at 20-45 Hz): a confidence gate. S. Peaks rose 1.4 dB on the kick to +1.2 dBFS.

### AS Transient: needs fix (M)

- Attack works and is level independent: +15 gives +12.9 dB on the first 10 ms of a burst.
- **On real drums Attack is a volume knob with overs**: Attack +6 raised the whole kick by 4.5 dB
  RMS and the snare by 4.8 dB, peaks to **+5.7 and +5.6 dBFS**; steady pink noise moves +5.2 / -4.2 dB
  at +-15. No meter, no gain compensation, no clip guard, no mix.
- **Sustain barely acts on close mics**: +-9 on the real snare is +0.2 / -0.1 dB; on the kick
  -0.3 dB down, and up it adds 5.5 dB of peak for 0.7 dB of RMS.
- Fix list: output meter and an over lamp (S); optional level compensation and Mix (S); sustain
  detection retuned on real hits, with a test on recorded drums (M); a listen of the difference (S).

### Master Assistant (`sonora-analyze master`): honest, slow, needs fix (M)

- On the 20 s mix copy: -21.5 -> -14.5 LUFS, true peak -2.05 dBTP, crest 20.5 -> 14.6 dB, and it says
  in words that the -12 LUFS target needs 8.1 dB of limiting and should be fixed in the mix. Good.
- **4 min 16 s and 16 CPU-minutes for 20 s of audio** (machine also building). The cost stopped
  improving at evaluation 61 of 300 and it ran the other 239. Stop on a plateau. S.
- The chain carries steps that do nothing: a multiband with ratios 1.0, 1.12, 1.0 and an imager at
  97-103 % width. Drop no-op steps. S.
- It **cut** the lows (low shelf -1.3 dB) on the mix the owner wants more weight from: its own
  target curve decides, and nothing on the window says so or offers "more low end". A reference
  file exists on the command line (`--curve ref.wav`); it must be the first control. M.
- One residual says 8 kHz is 4.3 dB over the target while the report's own after-deviations stop at
  2.1 dB: check which is shown. S.

### Mix Balance (`sonora-analyze mixbalance`): needs fix (M); the name promises more

- With the kick 9 dB too loud and the bass 12 dB too quiet it proposed **no change to any track**,
  only an EQ and a multiband on the bus, and marked the residual red. By ADR-0315 it never moves a
  fader. A user reads "balance" as levels: add level proposals per role, or rename it. M.
- `--target auto` chose "hip-hop" for a metal drum, bass and guitar set (target provisional). Show
  the chosen target large, default to the session's genre. S.
- Roles are vocal, bass, kick, snare, guitar, keys, other: toms, hi-hat and overheads are "other". S.

### Drum Match (`sonora-analyze tonematch-drum`): needs fix (M-L)

- No `tonematch_drum` bundle is installed, so its faceplate entry has no plugin behind it; the
  command writes a chain of ordinary inserts instead.
- From the mix as reference it refused: "too few clean hits (1 of 4)". With double kick that will be
  the usual answer; 82 of 89 hits of the kick stem were excluded too.
- Reference = the same kick through three gentle bells (+6 dB 60 Hz, -6 dB 400 Hz, +5 dB 4 kHz),
  budget fast: tier "not reached", and a chain of gate (threshold -80, inert), EQ with **-17.3 dB at
  324 Hz**, transient -6 / -10.5, compressor 10.7:1, saturator at 17.9 dB of drive, and a second
  empty EQ. The honest label is right; the chain is not usable. Fit EQ first and add a stage only
  when it lowers the cost (M); accept dense hits by windowing the attack (L).

## Suggested order

1. Confirm #1387 and #1388 on screen with the integration build (EQ drag, Tonal Trim file state).
2. Stop the overs and jumps: Track Finisher default and ceiling, Transient meter, Tonal Trim level.
3. De-Hum: tests, Notch as default, then the tracker.
4. Decide Finisher and Vocal Balance (remove or merge) before spending more on them.
5. Assistants: plateau stop and no-op pruning (S), then reference-first Master, level moves in Mix Balance.
6. Presets (L), and a kick mode for AS Sub.
