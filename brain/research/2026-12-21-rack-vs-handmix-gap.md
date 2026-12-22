# Rack session B vs hand-made session A: where A gets its level, pan and width

Date 2026-12-21. Plan: `planning/plans/finisher.role_rack.md` (G4). Read-only study; no session or
owner file was edited.

- **A** = the hand-made mix, bounce `_11`, read from its frozen session
  (`<recordings>/<session A>/<session A>_bounce11_16h42.sonora`, 39 audio tracks, 22 buses).
- **B** = the rack session built by `tools/build-rack-session.py` (`--gain zero`, the default), 26 tracks,
  5 buses, one AS Track Finisher per strip, one AS Finisher on Main, one AS Reverb return (`Sala`).
- **Raw backup** = the owner's backup zip of the original session (read-only; session JSON extracted
  into a scratch directory and read there). It is what B was built from.

The gap that G4 measured (B vs A): integrated -11.52 vs -9.45 LUFS, crest400 11.60 vs 8.68, correlation
0.88 vs 0.66, side/mid -12.0 vs -6.96 dB (B narrower by 7.4 dB below 150 Hz, 6.2 at 150-400, about 3
above), spectrum 25-57 Hz +4..+8.5 dB too strong in B, 100-400 Hz -2..-5, 0.64-2.6 kHz -2..-5, 4.5-7.2 kHz
+4..+7.4.

**Sign convention (checked 2026-12-22, replaces any other reading).** `sonora-analyze compare A B` prints every
per-band spectrum delta (the `off` on stderr and `gain_db` in the JSON) as A minus B (the six tone-band `delta_db` are the opposite, B minus A: `measure_core.cpp` `set_tone`) [src:
`plugins/analyze/src/measure/spectral_measurer.cpp` `judge()`, `gain[i] = la[i] - ...`; `cmd_compare.cpp`: "A is the
target, loudness and stereo are B's"]. Round 1 ran `compare rack.wav HAND_BOUNCE` (A = rack, B = hand, as
`planning/reviews/role-rack-acceptance.md` records), so positive = rack STRONGER, and the numbers above are read
correctly as written ("too strong in B" at 25-57 Hz and 4.5-7.2 kHz). A later claim that these were read backwards
assumed hand-first order and is not supported by the recorded command. [file][src] Not re-measured here: the
bounces are the owner's files and were not touched; the band levels are loudness-matched by the tool, so the
2 LU gap does not enter them. Round 2 (rack 3.7 LU louder, positive again = rack stronger at 63-113 Hz and
4.5-14.5 kHz) is consistent with a level problem, not a missing low end or air. The rest of this note stands.
The tool now prints which file is A in its report and the acceptance commands put the HAND bounce first, so
future deltas read hand minus rack (positive = rack weaker); always read the `source` line.

Evidence labels used below: **[file]** read from a JSON session, **[src]** read from our source tree,
**[meas]** measured here (ffmpeg 6.x `ebur128` / `astats` / `volumedetect` on the named files, this
workstation, no audio interface involved), **[inf]** inferred, not measured.

## 0. Method and what the files cannot tell

All A and B numbers come from a script over the three JSON files (`tracks[]`, `buses[]`, `inserts[].params`,
`sends[]`, `automation[]`, `filters`). A fader is `gain_db`, a pan is `pan` (-1..+1), a send is
`sends[].level_db` (post-fader unless `pre`). A bus fader is applied after the strips that feed it, so
"effective" below is track fader + group-bus fader (Main is 0 dB in A and in B).

Limits, stated once:

1. A JSON session holds settings, not signal. Side/mid, spectrum and loudness of a strip cannot be read
   from it. Every statement about the cause of a measured gap is therefore [inf] unless a [meas] is attached.
2. A fader is not a level. Chain make-up (`makeup`, EQ `output`, limiter `input`), volume lanes
   (rides), region `gain_db` and parallel buses all move the level; section 4 shows how far a fader-only
   model misses.
3. Several strips of A do not read the raw audio B reads (section 1.2).

## 1. Findings that change the picture

### 1.1 Pan is not a source of the gap

B copies the raw backup's pans. For the 24 strips present in both, A and B pans agree to within 0.05,
except `OVERS` (stereo; A -0.25, B +0.24: the hand mix flipped the sign) and `Guit RIF L/R`
(A +-0.65, B +-0.60). [file]

### 1.2 A uses audio B does not have (derived renders), and B drops the whole guitar base

[file] A's playlists read these files, which are not in the raw backup:

| A strip | Audio it reads | In B |
|---|---|---|
| `Gtr Base Match` (stereo, fader -15.3, to bus `Guit`) | `guit_base_LR_semlanes_02 match suave.wav` (one 204 s stereo render) | absent (no `guitar_base` strip) |
| `Guit RIF L`, `Guit Rif R` (fader +7.15 / +8.65) | `guit_riff_LR_01 match suave.wav`, channel 0 / 1 of one stereo render | raw riff takes, 3 sources each |
| `CX.Tratada` (fader -13.0) | `CX.Tratada.wav`, `CX.Tratada nova v2.wav` | absent (B has the raw `CX`, `CXVerb`, `CX.dup2`) |
| `CX.dup2` | `CX.dup2_cmt_01.wav` | raw `CX.dup2` |
| `Voz Harm terca acima`, `Voz Harm sexta abaixo` (pan +0.40 / -0.40) | two rendered harmony files | absent |

The other 21 strips of B share their audio files with A (source sets equal or a subset). [file]

The four hard-panned raw guitar strips (`Guit L`, `Guit L 2`, `Guit R`, `Guit R 2`; raw faders +0.37,
-10.5, +0.04, -10.7, pans +-1, unmuted in the raw backup, 61-69 regions each) are muted in A (the
base render replaces them) and are `skip` in `tools/rack-role-rules.json`
(`["^guit [lr]( 2)?$", "skip"]`). So B has **no wide guitar at all**: its guitars are the two riff strips at +-0.60,
the two clean strips and the solo, all but the riffs centred. [file]

[meas] The base render is `I -12.5 LUFS`, mid -18.5 LUFS, side -18.5 LUFS, i.e. **side/mid = 0 dB** (two
uncorrelated takes). The riff render is `I -16.1`, mid -22.1, side -22.1, also 0 dB. So both A's
guitar sources are as wide as a signal can be before panning.

### 1.3 Faders: B has zero everywhere; A's relative balance is a 40 dB spread

A strip fader + group-bus fader ranges from +12 dB (Guitar Solo, before the -12.2 bus) to -41 dB (Voz 2).
B has 0 on every track and every bus. The Track Finisher has no output trim: `grep` for `level_re_mix`,
`output_trim` in `plugins/native/finisher*` finds nothing [src]; its `level_match` makes output
loudness equal input loudness, clamped to +-6 dB (ADR-0356 section 4) [src]. So the relative level of
the roles in B is the raw files' levels (peaks 0 to -10 dBFS, section 4). [file][src][meas]

## 2. (a) Per role: A's fader and pan, and what B has

Median over the strips of the role that exist in both sessions. "Eff" = track fader + group bus fader
(A buses: `Bateria` -4.40, `Guit` -12.20, `Teclado` -8.53, `Vozes` -7.71, `Baixo` +5.83). B: fader 0 and
bus 0 everywhere; pan = the raw backup's. [file]

| Role (n) | A fader med (dB) | A bus (dB) | A eff med | A pan | B fader / pan | Raw backup fader med | Notes |
|---|---:|---:|---:|---|---|---:|---|
| vocal_lead (1) Voz | +0.3 | -7.7 | **-7.5** | 0.00 | 0 / 0.00 | -1.4 | 31-point volume lane in A (-5.6..+2.3 dB), 12 in B |
| vocal_texture (2) Voz3, voz5 | -0.1 | -7.7 | -7.8 | -0.01 | 0 / -0.01 | -0.3 | Voz3 lane 67 points in A, 71 in B |
| vocal_backs (3) Voz 2, Voz 4, Voz6 | -21.2 | -7.7 | **-28.9** (-41.0, -25.8, -28.9) | -0.44, +0.07, +0.50 | 0 / same | -19.4 | A lanes reach +25 dB (Voz 2), +13.1 (Voz 4), +7.2 (Voz6); B lanes <= +0.1 |
| guitar_riff (2) | +7.9 | -12.2 | **-4.3** | -0.65 / +0.65 | 0 / -0.60, +0.60 | +6.9 | A reads a different file (1.2) |
| guitar_lead (1) Guitar Solo | +12.0 | -12.2 | **-0.2** | 0.00 | 0 / 0.00 | +8.6 | A lane 12 points (-3..+4 dB), B none |
| guitar_clean (2) | -2.7 | -12.2 | -14.9 | 0.00 | 0 / 0.00 | -2.7 | |
| bass (1) BaixoL | -15.9 | +5.8 | **-10.1** | 0.00 | 0 / 0.00 | -15.9 | also feeds Baixo Sub, Baixo Grit at 0 dB send (buses -7.5 and +0.5) |
| kick (1) BMB.dup1 | -15.5 | -4.4 | **-19.9** | 0.00 | 0 / 0.00 | +1.0 | raw backup was +1.0; A pulled it down 16.5 dB |
| snare (3) CX, CXVerb, CX.dup2 | -14.6 | -4.4 | -19.0 (-19.1, -19.0, -13.5) | -1.00, +1.00, +0.07 | 0 / same | -11.1 | A's snare in the mix is mostly `CX.Tratada` (1.2) |
| toms (3) | -13.0 | -4.4 | -17.4 | +1.00, 0.00, -1.00 | 0 / same | -11.5 | A lanes 7 points each, B none |
| hats (1) CH | -28.8 | -4.4 | **-33.2** | -0.03 | 0 / -0.03 | -33.3 | |
| overheads (1) OVERS | -18.1 | -4.4 | -22.5 | **-0.25** | 0 / **+0.24** | -27.7 | A adds AS Utility width 55 %, HPF 69 Hz |
| keys (5) | -1.5 (-5.2 for `Teclado 1`) | -8.5 | -10.0 | 0.00 | 0 / 0.00 | -1.5 | B has no `Teclado` bus (keys go to Main); A bus has HPF 198 / LPF 6648 |

Hand-only strips in A (not in B): `Gtr Base Match` (-15.3, 10 lanes: volume -3.5 dB dip 105-135 s, plug-in
lanes), `CX.Tratada` (-13.0), `Voz Harm terca/sexta` (-14.3 / -13.5), `BaixoM` (muted, -35.6),
`Guit L/R/L 2/R 2` (muted), two reference-song strips (muted), `guia`, `Mix` (muted). [file]

B's `Sala` sends: 5 keys strips x -14 dB (A: one send from the `Teclado` bus at -14, after the bus's
-8.5 dB, i.e. -22.5 relative to a keys strip), three snare strips x -4 (A: one `CX.Tratada` send -4),
Voz -9.6 (same as A), Voz 2/4/6 -12 (A -7.0/-7.0/-12.0), Voz3 and voz5 none (A -3.8, -7.5). [file]
In B the keys reach the room about 8 dB hotter than in A.

### The 22 buses of A, what each does [file]

| Bus | Fader | Out | Chain |
|---|---:|---|---|
| Main | 0 | out | six EQs, Tape, Bus Compressor, Stereo Lock, Clip, Limiter (section 4) |
| Bateria | -4.4 | Main | EQ (HPF 30, LS 99 Hz +4.05, HS 3.27k +6); sends Sala -16, Bateria Smash 0 |
| Caixa Punch | 0 | Bateria | Comp (-32, 5:1, makeup +8) + EQ (HPF 64, LS +7.4, 200 Hz +8.85) |
| Bateria Punch | -8.5 | Bateria | Comp (-35, 8:1, makeup +6) + EQ (HPF 40, 65 Hz +2); fed by kick and toms at 0 dB |
| Caixa Estalo | -9.6 | Bateria | muted |
| Caixa Verb | -9.6 | Main | EQ, Comp, Reverb |
| Bateria Smash | -17.6 | Main | Comp, Saturator, EQ, Reverb |
| Guit | -12.2 | Main | 4 EQs (HPF 50; notches 2.2k -9.3, 3.7k -5.9, 5.1k -7.5, Q 18; LPF 9.0-9.4k), AS Bass Mono 110 Hz; sends Sala -15, Guit Corpo -10, Guit Presenca -16 |
| Guit Corpo, Guit Presenca | 0 | Main | EQ + Saturator each |
| Gtr Body, Gtr Presence | 0 | Main | fed by `Gtr Base Match` at -9 / -8 |
| Gtr Sub | +1.9 | Main | Saturator (drive 7, x 90), EQs (LPF 1k, HPF 81, 125 Hz +8.3), Comp, Bass Mono 110; fed at 0 dB; lane -1..0 |
| Gtr Punch | -8.0 | Main | Neural Tube, Transient; fed at 0 dB |
| Teclado | -8.5 | Main | EQ (HPF 198, LPF 6648); send Sala -14; lane 0..+2 dB |
| Vozes | -7.7 | Main | EQ, De-esser, 1176, Neural Tube, EQ; sends Sala -15, Voz Smash 0; 168-point lane |
| Voz Smash | -8.0 | Main | Comp + EQ |
| Baixo | +5.8 | Main | EQ (HPF 25, **44 Hz +12 Q 2.5**, 80 Hz -1.2, 226 Hz +6 Q 7) |
| Baixo Sub | -7.5 | Main | Utility mono, Multiband (x 140, band 1 solo, makeup +4), Saturator |
| Baixo Grit | +0.5 | Main | EQ (HPF 400, LPF 2.5k), Neural Tube (in 9, out -6), Comp (makeup +6) |
| Sala | 0 | Main | AS Reverb |
| Out 1 | 0 | hardware | implicit |

B keeps 5: Main, Sala, Drum Bus, Guitar Bus, Vocal Bus (all 0 dB; sends Sala -16 / -15 / -15). [file]

## 3. (b) What explains side/mid, the sub excess, and 4.5-7 kHz

### 3.1 Side/mid (B 5 dB narrower overall, 7.4 below 150 Hz)

1. **The missing guitar base is the main candidate [inf from file + meas].** A's `Gtr Base Match` is a
   stereo render with side = mid (0 dB S/M, [meas]) panned hard through a 2-in-2-out strip, at -15.3 + -12.2 =
   -27.5 dB fader sum, then Bass Mono (110 Hz, `width_low` 15) only below 110 Hz. B has no strip with S/M 0 dB that
   is not narrowed: its widest are the two riff takes at +-0.6 pan. The plan's own per-role measure
   (guitar_base: corr 0.00, S/M < 150 Hz -8.9 dB; `planning/plans/finisher.role_rack.md`, per-role table)
   says the base is the strip that is both wide and present below 150 Hz.
2. Strips that exist in both but are wider in A [file]: `OVERS` pan -0.25 vs +0.24 (A passes AS Utility
   width 55 %, which narrows, so A's overheads are not wider on that count); snare strips carry AS Chorus
   (spread 36.7 %, 3 voices) and a Reverb on the strip (width 61.7 %) in A: stereo spread added to a mono source;
   B has the raw mono snares at pan -1 / +1 / +0.07 plus Sala. `Voz Harm` +-0.40 only in A.
3. **Stereo Lock does not widen or narrow in A** [file][src]: all `bN_amount` are 0 on Main and on
   `Gtr Base Match`; ADR-0383 section 4 gives `k = clamp(..., 1 - AMOUNT, 1)`, so AMOUNT 0 means k = 1 (no
   narrowing). Only the per-band L/R **balance** is active (Main bands 4-6, max 3/4/6 dB, attack 40 ms,
   release 300 ms; Base: bands 2-5 `max` 2-4 dB automated to 0 at 135.7 s). It cannot explain A being wider.
   Main's Bus Compressor `width` is 98.38 % (about neutral; the control spans 0-200 %). [src: `plugins/native/mixbus`]
4. **Bass Mono is a narrowing tool**: `Guit` bus, `Gtr Base Match`, `Gtr Sub` (110 Hz, `width_low` 15 %).
   It reduces A's side below 110 Hz, so it works against the measured 7.4 dB (A is still wider there). B has
   none. It would not close the gap; adding it to B would widen the gap.
5. Not in the files: whether B's Finisher stages (`WidthStage`) narrow roles; the G4 correlation 0.88 vs
   0.66 shows B is narrower, but the cause per role needs per-stem renders (open question 1).

### 3.2 Sub excess (B +4..+8.5 dB at 25-57 Hz)

A's own chain **boosts** the sub heavily [file]: `Baixo` bus bell 44 Hz **+12** (Q 2.5, after HPF 25),
Main EQ#3 bell 42.5 Hz **+8.3**, Main EQ#4 low shelf 25 Hz +2.88 and bell 63 Hz +2.9 (EQ#5), `Gtr Sub`
path (low shelf 94 Hz +5.6, bell 125 +8.3), `Baixo Sub` (Multiband band-1 make-up +4). A is still 4-8 dB
*lower* than B at 25-57 Hz. So the excess is **not** raw sub that A removed with a bigger HPF on the low
instruments; it is that B's low instruments sit at much higher level relative to everything else:

- bass: A eff -10.1 dB vs B 0; kick: A eff -19.9 (raw backup +1.0) vs B 0; snare/toms similar (section 2). [file]
- B's bass profile boosts the same bell inside the Finisher (`role_bass`: `low_boost_max_db` 13, HPF 21,
  taste[0] +12 dB), so the 44 Hz +12 is applied on an unattenuated bass. [src: `plugins/native/finisher/data/profiles_track.json`]
- Sub-capable strips that A high-passes and B only runs through the Finisher's Low Cut (default on, 30 Hz) or
  a profile HPF [src: `FIN_LOW_CUT_PARAMS`, profiles]:

| Strip | A HPF | B (profile hpf_hz / Low Cut) |
|---|---|---|
| toms T1/T2/T3 | 70 / 65 / 50 Hz (strip EQ) + bus `Bateria` 30 | no role profile: Low Cut 30 [inf] |
| OVERS | 69 Hz (slope 5) | no role profile: Low Cut 30 [inf] |
| CH | 339 Hz | no role profile: Low Cut 30 [inf] |
| keys | 166 Hz strip + 198 Hz bus | no role profile: Low Cut 30 [inf] |
| vocal_texture | 80 (strip filter) + 142-162 | no role profile: Low Cut 30 [inf] |
| guitar_clean / solo | 183 / 109 | no role profile: Low Cut 30 [inf] |
| guitar_riff | 89 (+ bus 50) | `role_guitar_riff` 50 |
| vocal_lead / backs | 144 / 113-216 | `role_vocal_lead` 144, `role_vocal_backs` 180 |
| bass / kick | 21 (+ bus 25) / 30 | `role_bass` 21 / `role_kick` 30 |

  Which `role` index each B strip uses does not appear as a profile name in the session; B stores an index
  (`role` 1, 3, 5, 7, 8, 12, 16, 17 seen). The mapping from index to profile was not resolved here.
- The `learn_bass` +6 the owner mentions is **not in B's session file**: the Track Finisher inserts only
  carry `engine`, `role`, `learn_taste` (`learn_*` defaults 0). It comes from a Learn run (other artefact). If
  Learn applied +6 dB on a band of strips whose level is also 10-30 dB high, the two add up. [inf]
- A's Main EQ#0 also cuts (bell 40 Hz -1.1, 79 Hz -3.9, Q 4) and EQ#4/#5 add the shelves above; net Main
  sub gain in A is about +9..+11 dB near 42 Hz (bell 42.5 +8.3, shelf 25 +2.9 at 25-60 Hz minus -1.1 and
  -3.9 at 40/79 Hz) [inf, summing bell centres, not a measured response].

Answer to the question: the evidence points to **level, not unfiltered sub**: A boosts more than B in the
sub, from a bass and kick sitting 10-20 dB lower in the mix than at fader 0. Removing raw sub with HPFs or Bass
Mono is not what A does at the low end; Bass Mono only touches the guitar paths. The hand HPF list above is
the one place where A removes content B keeps (toms, overheads, hats, keys, clean/solo guitars), each
of which has little sub energy in a mix but several of which sit 15-35 dB hotter at fader 0 (section 4).

### 3.3 4.5-7 kHz excess (+4..+7.4 dB)

A's strips and Main cut that band with narrow tools B does not have [file]:

- Guitars: bus `Guit` LPF 9.0 kHz and 9.35 kHz, notches 3686 Hz -5.9, 5136 Hz -7.5 (Q 18) and a 4.7 kHz -2.6
  bell; riffs: LPF 5.8 kHz and 8.8 kHz, passive-EQ HF attenuation 16.2 dB, 3149 Hz -7.2, high shelf -10.4 dB;
  `Gtr Base Match` LPF 11.7 kHz.
- Drums: snare chain bells 5863 Hz -4.1 and 3732 Hz -2.5 / -6.0, 2639 Hz -3.7; overheads bell 6500 Hz -4.0
  (but +6.5 dB shelf at 9.5 kHz); `CX.Tratada` shelf 5 kHz -2.
- Keys bus LPF 6648 Hz; bass LPF 4.5 kHz; Main EQ#7 bells 4643 Hz -1.7 and 2309 Hz -2.1, EQ#3 high shelf
  7 kHz +1.2 (the only lift), EQ#4 bell 10.16 kHz -4.8 + HS 14 kHz -3.3.

B has no LPF anywhere in the strips (only the Finisher's tonal stage). The raw riffs and raw hats are
therefore full-bandwidth. Raw hats (CH) are at fader 0 where A has -33.2 (section 4). [inf] that these two explain
the lion's share; no stem render was available to confirm.

## 4. (c) The Main chain, and the +2 LU / -2.9 dB crest

A's Main, in signal order [file]: EQ#0 (`output` +2.03 dB), Tape (`output` -0.8), Bus Compressor (threshold
-11.9, ratio index 1 = **2:1** [src], attack 0.3 ms, release 50 ms, mix 60 %, make-up +0.93, colour 34, width 98.4 %),
EQ#3 (`output` **+3.5**), EQ#4, EQ#5, Stereo Lock (inert for width, section 3.1), EQ#7, **AS Clip (input +0.8,
ceiling -10.2 dBFS, softness 70, link on, quality index 3 = off)**, **AS Limiter (input +7.5, ceiling -1.0 dBTP,
lookahead 3 ms, release 4.5 ms)**.

- Nominal plain gains on Main: 2.03 - 0.8 + 0.93 + 3.5 + 0.8 + 7.5 = **+13.96 dB** [inf: assuming all are dB;
  EQ `output` is dB -24..+24 and Clip input dB 0..18 per `plugins/native/eq/src/eq.cpp`, `clip.cpp`]. The faders
  of A are therefore set about 14 dB (minus the Bus Compressor's gain reduction and the bell cuts) under what
  reaches the master.
- The Clip is a soft knee: knee start = -10.2 - 70 % x 6 dB = **-14.4 dBFS**, reaching the -10.2 dBFS sample
  ceiling [src: `plugins/native/clip/include/sonora/native/clip.h`]; the Limiter after it adds +7.5 dB, so
  clipped peaks leave at about -2.7 dBFS, under the -1 dBTP ceiling: the Limiter is mostly idle and the
  **crest and loudness come from the Clip + 7.5 dB make-up**. [inf, confirmed by the next bullet]
- [meas] on `rack.wav` (B's bounce) and the `_11` bounce, 48 kHz, ffmpeg `astats` / `ebur128`:

  | | I (LUFS) | RMS (dBFS) | sample peak (dBFS) | peak - RMS |
  |---|---:|---:|---:|---:|
  | A `_11` bounce (mp3) | -9.5 | -12.64 | -2.33 | 10.3 |
  | B `rack.wav` | -11.5 | -14.55 | -1.71 | 12.85 |
  | B -> -5.5 dB -> hard clip at 0.309 (-10.2 dBFS) -> +7.5 dB | **-9.6** | **-12.63** | -2.70 | **9.9** |
  | B -> -6 dB -> same | -10.1 | -13.10 | -2.70 | 10.4 |

  The offline experiment (`ffmpeg -af volume=-5.5dB,asoftclip=type=hard:threshold=0.3090,volume=7.5dB`) used a
  hard clip, not the soft knee, and no Limiter, so true peak overshoots (TP +0.3 dBFS in the -5.5 case) and it is a
  plausibility test only. It reproduces A's RMS (-12.63 vs -12.64) and the peak-RMS spread (9.9 vs 10.3 against B's 12.85)
  with about 5.5 dB of drive into the clip. So **the whole +2 LU and the -2.5..-2.9 dB crest gap is the size of
  what Clip + make-up does on B's mix**; the EQs/Tape/Bus Compressor are not needed for the level and crest
  numbers.
- Can B's Master take it? [src] `AS Finisher` (Master) params: `width`, `ambience`, `balance`, `guard`, `ceiling`,
  `level_match`, `ceiling_dbtp` (-3..0, default -1), `low_cut`, `engine`, profile params; **no input/drive/make-up
  parameter** (`plugins/native/finisher/src/param_tables.cpp`, `kMasterParams`). With `level_match` on (default) the
  output loudness equals the input's (ADR-0356 section 4), so it can never add the +2 LU; with it off it still has no gain. The plan text
  says the true-peak ceiling replaces Clip + Limiter with "input drive via the existing `target` loudness"
  (plan, Master paragraph); that is not a parameter that exists today. ADR-0356 section 12 reserves the Glue stage
  (bus compressor kernel at 60 % + tape kernel) for `dense`; per the task, CPU work on Dense is another agent's, so
  this note proposes nothing about it. What the Master lacks is not glue but **a soft clip (sample ceiling about -10 dBFS,
  70 % knee, link) plus +7.5 dB make-up ahead of the true-peak ceiling**: either a new Master param
  (`drive_db`, `clip_ceiling_db`, `softness`) or the existing standalone AS Clip + AS Limiter on Main in the
  session (two inserts that are neither EQ nor bus). Owner decision (see section 5).

## 5. (d) Proposals (all labelled; nothing is applied)

### 5.1 Static gain: what to copy, and the recommendation

Fader-only copying does not reproduce A's balance. Model: estimated stem loudness = raw loudness of the strip's
largest source (gated integrated LUFS [meas], one chunk file per strip, so approximate) + effective fader. Relative to
the lead vocal, per role (hand = what a fader-only copy gives; target = the plan's measured "level re mix"
minus the vocal's -3.0 LU, `planning/plans/finisher.role_rack.md` per-role table):

| Role | raw LUFS (med) [meas] | B now, rel. vocal | fader-only copy, rel. vocal | plan target, rel. vocal | fader copy error vs target |
|---|---:|---:|---:|---:|---:|
| vocal_lead | -14.5 | 0 | 0 | 0 | 0 |
| guitar_riff | -19.2 | -4.8 | -1.6 | -1.0 | -0.6 |
| guitar_lead | -22.8 | -8.3 | -1.0 | -1.7 | +0.7 |
| bass | -21.8 | -7.3 | -9.9 | -8.1 | -1.8 |
| kick | -18.6 | -4.1 | -16.5 | -9.5 | -7.0 |
| snare | -24.6 | -10.1 | -21.7 | -2.1 | -19.6 (A reads `CX.Tratada`) |
| overheads | -20.3 | -5.8 | -20.8 | -8.4 | -12.4 |
| keys | -17.3 | -2.8 | -9.0 | -0.2 | -8.8 |
| vocal_backs | -24.8 | -10.3 | -36.6 | -16.6 | -20 (A lanes reach +25 dB) |

A fader-only copy lands within about 2 LU of the plan's measured target for 4 of 9 roles (vocal, riff, solo,
bass) and misses by 7-20 dB for the rest. [inf, with the caveats of section 0]. Reason: chain make-up and parallel
buses (kick, drums), volume lanes (backs), derived audio (snare), automation. So **copying the hand faders as
the builder's gain is both policy-risky and numerically wrong for most roles.**

**Recommendation (one option): keep `--gain zero` as the DEFAULT; add an opt-in `--gain role-level` that
sets one static trim per role from the plan's already-approved "level re mix" targets, not from A's faders,
labelled in the session name/notes as acceptance gain-staging.** Trade-off: (+) it does not copy A's fader
values or A's rides, it is a plain gain number per role (no EQ, no bus), uses the targets the owner already approved
in the plan, and is the first fix the plan itself names ("static fader balance ... `level_re_mix_db` per role");
(-) it needs a loudness measurement of each raw role stem (one render per role, a `sonora-analyze` step), and it
still ties the acceptance run to this song's targets. Copying the hand fader/pan per track is acceptable
only as an explicit, labelled A/B diagnostic option (`--gain hand-fader`, not default); the plan's own row
"Static fader balance between strips | Not copied" (line 192) stays in force for the default.

### 5.2 Proposed values (inferred; to be measured per role before use)

Gain = target relative level (plan) minus B's current relative level (above), applied on the strips of the role
equally, then one global offset chosen by a measuring render so integrated loudness equals the current
B before the Master. These are starting points, rounded to 0.5 dB:

| Role | Proposal (dB, on every strip of the role) | Basis |
|---|---:|---|
| vocal_lead | 0 | reference |
| vocal_texture | -0.5 | A model gives -0.3 (A eff -7.8 vs lead -7.5) [file] |
| vocal_backs | -6.5 | plan -16.6 rel. vs B -10.3 |
| guitar_riff | +4.0 | plan -1.0 vs -4.8 |
| guitar_lead | +6.5 | plan -1.7 vs -8.3 |
| guitar_clean | -3.0 | plan -13.1 vs -9.9 (finished only, not graded) |
| bass | -1.0 | plan -8.1 vs -7.3 |
| kick | -5.5 | plan -9.5 vs -4.1 |
| snare | +8.0 | plan -2.1 vs -10.1: a plain raw-snare gain; the A snare is a processed render, so grade by listening |
| toms | -15 (range -14..-19) | plan -35..-40 absolute is an estimate; A model -10 |
| overheads | -2.5 | plan -8.4 vs -5.8 |
| hats | -25 | A model -25.7 (no plan value) [inf] |
| keys | +2.5 | plan -0.2 vs -2.8; also `Sala` send: B's 5 x -14 is about 8 dB hotter than A |

Pan: **no change** to the 24 strips that match; optional `OVERS` -0.25 (A) instead of +0.24: pan is a plain
setting, but the sign flip in A is unexplained (open question 3).

### 5.3 Missing path settings (proposals)

1. Import `Guit L`, `Guit L 2`, `Guit R`, `Guit R 2` as role `guitar_base` (pans +-1 as in the raw backup) instead
   of `skip`; faders at the role's gain. Changes `tools/rack-role-rules.json`: this is an owner decision because
   those strips were muted in A in favour of a tone-matched render B cannot make from the backup alone.
2. `Sala` sends: keys one send from a shared path or -22 dB per strip instead of -14 each; Voz 2/4 at -7 (A) not
   -12; Voz3 -3.8 and voz5 -7.5 (A) instead of none. [file]
3. Main: a soft clip (sample ceiling -10.2 dBFS, softness 70 %, link on) and about +7.5 dB make-up before the
   -1 dBTP ceiling, as a Master feature or as AS Clip + AS Limiter inserts on Main; start with about 5.5 dB
   into the clip (section 4 [meas]). Without it the +2 LU and crest do not move.
4. Low end: a Low Cut above 30 Hz for toms (50-70), overheads (69), hats (340), keys (166), clean/solo guitars
   (110-180) mirrors A's strip HPFs. These are path settings of the Finisher's `low_cut_hz` (20-120 Hz range [src]),
   hats/keys above 120 Hz need the profile `hpf_hz` instead.
5. Bass Mono (110 Hz, width_low 15 %) on the guitar base/bus only when item 1 is done; it narrows below 110 Hz.

## 6. Open questions (not determined)

1. Per-role side/mid and spectrum of B's stems: needs stem renders of B and A; only the JSON and the two
   bounces were available, so the cause per role in section 3 is [inf].
2. Which Finisher profile each B `role` index selects (the session stores indexes); needed to confirm which
   strips get which HPF/boost.
3. Why A's `OVERS` pan was changed from +0.24 to -0.25 and `Guit RIF L/R` from +-0.60 to +-0.65 (intent or drift).
4. Raw loudness per strip in section 5.1 uses one chunk file per strip (gated integrated); the real active
   loudness over the whole strip needs a stem render. Whether the rack bounce used hats and overheads at 0 dB as
   built (the session says so) and still showed only +4..+7.4 dB at 4.5-7.2 kHz is unexplained; a stem render
   would settle it.
5. The Clip experiment is a hard clip without Limiter and without Main EQ/Tape/Bus Compressor; the soft knee, true
   peak and the Bus Compressor (2:1, 60 % mix, threshold -11.9) may change the drive needed.
