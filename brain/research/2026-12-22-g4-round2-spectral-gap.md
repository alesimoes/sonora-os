# G4 round 2: where the spectral gap between the rack bounce (B) and the hand mix (A) comes from

Date 2026-12-22. Analysis only; nothing in the session or the code was changed.
A = the hand mix, the `_11` bounce (MP3, decoded to 48 kHz float). B = the rack
bounce of round 2 (`rack.wav` of the rack session). R1 = round 1 (the first attempt's `rack.wav`). Companion of `2026-12-21-rack-vs-handmix-gap.md` (round 1,
level / pan / width) and `planning/reviews/role-rack-acceptance.md` (round 2 numbers).

## 0. The premise of the question is half wrong (read this first)

The question assumed B is weak at 4.5-14.5 kHz ("missing air"). **B is strong there.** Measured
with my own numpy 1/3-octave analysis (section 1), independent of `sonora-analyze compare`:

| Region | B - A after normalising both to the same loudness | Verdict |
|---|---|---|
| 63-100 Hz | -4 to -6 dB (B weaker) | real: missing low end |
| 126-630 Hz | -2 to +2 dB | in line |
| 0.8-2.5 kHz | -1.6 to -3.4 dB (B weaker) | B is slightly *under*, not dominant |
| 4-16 kHz | +2 to +9 dB (B stronger); the 6-16 kHz share is 10 % of B's power vs 1.8 % of A's | B has too much air, not too little |

The same holds under unweighted RMS normalisation and in R1 (section 1), and in every 20 s
window of the song (section 1.3), so it is not a limiter artefact of a few loud passages. The
`compare` output agrees once its signs are read with one convention (code: `spectral_measurer.cpp`
`judge()`, `measure_core.cpp`): scalar notes (LUFS, LRA, crest, correlation, side/mid) are B minus A;
per-band notes and `gain_db` are A minus B (the move that takes B to A); the tone `delta_db` is B minus A.
Order of the round 2 run: no saved compare JSON exists in the rack session or the render folder, so the
order is not proven by a file. The tool that prints the commands, `tools/rack-acceptance.py` (line 75),
writes `compare rack.wav REFERENCE`, i.e. A = rack, B = hand, and the round 2 review's "lufs -3.73 off"
is B minus A = hand minus rack = -9.45 - (-5.72), which fits that order. My own runs used A = hand,
B = rack (scalars then print +3.73 and `band 5120 Hz` prints -5.47 = hand minus rack, B stronger). None
of my conclusions depends on `compare`: they rest on my own numpy per-band levels (section 1). The "mid dominance" is real but it is a *composition* effect (the snare
dominates 200 Hz-16 kHz, section 2), not a shortage of low or high content in the mid roles.

## 1. (a) Spectrum shape with the 3.7 LU offset removed  [measured]

Method: ffmpeg decodes the files to 48 kHz stereo f32; numpy Hann PSD (16384 points, 50 % overlap,
whole file, L+R power summed), summed into 1/3-octave bands (centre = nominal, edges at +-1/6 oct).
B is shifted by -3.73 dB (integrated LUFS -5.72 vs -9.45, `sonora-analyze compare`) so both have
the same integrated loudness; a second column normalises by unweighted RMS (-9.77 vs -12.64 dBFS, diff 2.86 dB).
Levels are dB re an arbitrary reference, only differences matter. Bands above 16 kHz are not scored
(MP3 low-pass; A at 15.8 kHz is already 6 dB under the trend). Files: A 209.376 s, B identical length.

| 1/3-oct centre (Hz) | A level | B level (LUFS-norm.) | B - A (LUFS-norm.) | B - A (RMS-norm.) | R1 - A (LUFS-norm.) |
|---:|---:|---:|---:|---:|---:|
| 32 | 3.4 | 1.1 | -2.3 | -1.4 | +6.7 |
| 40 | 10.9 | 10.2 | -0.7 | +0.2 | +8.4 |
| 50 | 13.7 | 12.3 | -1.4 | -0.5 | +7.4 |
| 63 | 16.0 | 9.7 | -6.2 | -5.3 | +1.8 |
| 79 | 16.5 | 11.4 | -5.2 | -4.3 | +0.4 |
| 100 | 19.6 | 15.5 | -4.1 | -3.2 | -1.7 |
| 126 | 18.6 | 17.5 | -1.2 | -0.3 | -1.1 |
| 158 | 16.9 | 16.2 | -0.8 | +0.1 | -3.6 |
| 200 | 17.8 | 17.6 | -0.1 | +0.7 | -3.3 |
| 251 | 16.1 | 15.6 | -0.4 | +0.4 | -1.0 |
| 316 | 16.7 | 14.7 | -2.0 | -1.2 | -3.5 |
| 398 | 14.9 | 14.4 | -0.5 | +0.4 | -2.2 |
| 501 | 14.1 | 15.6 | +1.6 | +2.4 | +0.9 |
| 631 | 16.1 | 14.8 | -1.3 | -0.5 | -1.5 |
| 794 | 17.0 | 13.7 | -3.4 | -2.5 | -4.6 |
| 1000 | 13.8 | 11.9 | -1.9 | -1.0 | -1.9 |
| 1259 | 15.0 | 13.1 | -1.9 | -1.0 | -2.4 |
| 1585 | 16.1 | 13.7 | -2.4 | -1.6 | -2.9 |
| 1995 | 15.9 | 14.3 | -1.6 | -0.7 | -1.9 |
| 2512 | 16.6 | 14.9 | -1.6 | -0.8 | -2.0 |
| 3162 | 14.9 | 14.7 | -0.2 | +0.7 | -0.6 |
| 3981 | 14.0 | 16.1 | +2.2 | +3.0 | +1.3 |
| 5012 | 11.1 | 16.4 | +5.3 | +6.1 | +4.6 |
| 6310 | 9.3 | 15.1 | +5.8 | +6.6 | +5.2 |
| 7943 | 6.5 | 13.9 | +7.4 | +8.3 | +6.3 |
| 10000 | 3.9 | 8.6 | +4.7 | +5.6 | +5.1 |
| 12589 | -2.0 | 7.2 | +9.2 | +10.0 | +10.2 |

R1 minus A (last column): R1 had +7 to +8 dB too much at 32-50 Hz and the same +5 to +10 dB at
5-12.6 kHz as B; round 2 fixed the sub (Master Dense with its 79 Hz cut and the level changes) and
overshot into a hole at 63-100 Hz, and the HF excess did not move.

### 1.2 Six broad bands (power sums, same two normalisations)

| Band | A (dB) | B-A LUFS-norm | B-A RMS-norm | Share of total power A / B |
|---|---:|---:|---:|---:|
| 20-50 Hz | 11.6 | -0.9 | 0.0 | 1.6 % / 1.6 % |
| 50-150 Hz | 24.3 | -3.1 | -2.3 | 30.3 % / 18.0 % |
| 150-400 Hz | 23.6 | -0.7 | +0.2 | 25.4 % / 26.4 % |
| 0.4-2 kHz | 24.0 | -1.5 | -0.7 | 28.1 % / 24.1 % |
| 2-6 kHz | 20.6 | +1.1 | +1.9 | 12.7 % / 19.9 % |
| 6-16 kHz | 12.1 | +6.6 | +7.4 | 1.8 % / 10.1 % |

Peak: A -2.33 dBFS, B -1.71. The hand mix is dark and bass-heavy: 30 % of its power under 150 Hz and
under 2 % above 6 kHz.

### 1.3 Stability in time  [measured]

B minus A per 20 s window, total level removed (dB): 63-113 Hz -3.1 to -5.8 (one window at 140 s:
-0.1); 200-4000 Hz -1.1 to +0.6; 4.5-14.5 kHz +5.1 to +8.0 in all ten windows. The gap is a static
balance/tone difference, not a dynamics artefact. (Windowed totals differ by 1.7-4.0 dB: the loudness
gap is smallest in the slow part at 100-120 s.)

## 2. (b) Which roles carry which band in B  [measured]

Stems: one `c_<role>_01.wav` per role plus the three bus stems and `d_mix_01.wav`, rendered with
`mix.render_subset` into the render folder of the rack session. Checks: `d_mix_01.wav` equals `rack.wav` to numerical
zero (difference -240 dBFS), so the stems are of the round 2 mix; the sum of the 14 role stems has RMS -9.69 dBFS
vs the mix -9.77, per-band -2.3 to +1.0 dB (largest at 50 Hz and 5-8 kHz), so stems are additive to about
1 dB and band shares below are valid to that. The stems were rendered with the Main chain active
(non-linear), as the plan 0b caveat says.

Share of band power by role (percent of the sum of the 14 role stems):

| Band | now (B) | after rebalancing roles to the plan 0b level targets (see 3) |
|---|---|---|
| 55-115 Hz | guitar_base 32, bass 24, kick 20, guitar_riff 16, keys 5, snare 2 | bass 45, kick 19, guitar_base 17, guitar_riff 11, keys 6 |
| 200 Hz-4 kHz | **snare 57**, guitar_base 18, keys 12, vocal_lead 4, riff 3, lead 2, overheads 2 | keys 30, guitar_base 20, vocal_lead 17, snare 16, riff 5, lead 5, overheads 4 |
| 4.5-14.5 kHz | **snare 85**, guitar_base 4, vocal_lead 3, keys 3, riff 2, overheads 2 | snare 41, vocal_lead 24, keys 11, guitar_base 8, overheads 7, riff 5 |

Levels re mix (integrated LUFS of the stem minus the mix, LU) against the plan 0b hand targets
(hand: linear chain, 115-170 s window; B: Main active, whole song; difference up to 2 LU is
method, the rest is real):

| Role | B stem LUFS | B re mix | Hand re mix (0b) | B minus hand |
|---|---:|---:|---:|---:|
| snare (3 tracks) | -6.4 | -0.7 | -5.1 | **+4.4** |
| drum bus (snare dominated) | -6.4 | -0.7 | -5.8 | +5.1 |
| kick | -22.4 | -16.7 | -12.5 | -4.2 |
| overheads | -20.7 | -15.0 | -11.4 | -3.6 |
| bass | -23.9 | -18.2 | -11.1 | **-7.1** |
| guitar_base | -13.5 | -7.8 | -6.3 | -1.5 |
| guitar_riff | -12.6 | -6.9 | -4.0 | -2.9 |
| guitar_lead | -16.6 | -10.9 | -4.7 | -6.2 |
| guitar_clean | -25.5 | -19.8 | -16.1 | -3.7 |
| vocal_lead | -16.0 | -10.3 | -3.0 | **-7.3** |
| vocal_backs | -29.1 | -23.4 | -19.6 | -3.8 |
| keys | -14.0 | -8.3 | -3.2 | -5.1 |
| toms / hats / vocal_texture | -44.7 / -49.5 / -31.2 | -39.0 / -43.8 / -25.5 | est. -35..-40 / not measured / not measured | ~0 / ? / ? |

Reading:

- **Mid dominance = the snare.** Three snare strips (`CX`, `CXVerb`, `CX.dup2`, each at +8 dB fader
  from the opt-in role-level gain) make the snare stem only 0.7 LU under the whole mix. It carries
  57 % of 200 Hz-4 kHz and 85 % of 4.5-14.5 kHz. Vocal lead (-10.3 re mix) and bass (-18.2) are 7 LU under what
  the hand mix has. This is level, not tone: the snare stem's own tone is the plan's (taste: bell 4 kHz
  +4, high shelf 9 kHz +4, high shelf 5 kHz -2; Learn on the snare strips: bass +6, pres -1.8, air 0).
- **Air**: the 4.5-14.5 kHz excess is first the snare (85 %), then overheads, which
  have only 2 % but a profile high shelf of +6.5 dB at 9.5 kHz (copied from the hand `OVERS` chain,
  where the shelf sits on a track at -18 dB and a bus at -4.4 dB). The hats stem is at -43.8 LU re mix: the hats (`CH` -25 dB) are
  inaudible in the mix and contribute nothing to either side. Vocal air, guitar presence and keys are each 2-4 %.
  So "hats/overheads/cymbals should carry the air" is true in the hand mix by construction but A's air
  is itself only 1.8 % of its power; the rack's problem is not too little air content, it is the snare.
- **Low end (63-113 Hz)** in B is carried by guitar_base 32 %, bass 24 %, kick 20 %, riffs 16 % (guitars
  = 48 %). The bass is 7 LU under the hand level; the hand mix has `Baixo` bus +5.8 dB plus the `Baixo Sub` path
  and `Gtr Sub` bus at +1.9 dB (measured in the frozen session). Part of the hole is Master Dense's own
  79 Hz -3.9 dB Q4 bell, but the hand Main EQ chain has the same cut (net -3.5 dB at 79 Hz, computed from saved parameters, not measured; the six saved
  EQs), so it is not the difference.
- **Learn rails (session values)**: the values on the +-6 rail are `learn_bass` +6 on the snare strips, hats, vocal lead /
  backs / texture and the Drum and Vocal buses (the 60-150 Hz band of roles that the plan says are high-passed
  there), `learn_air` +6 on keys, guitar_clean, guitar_lead and the Guitar Bus (bands behind those profiles' own LPF
  at 5-6.6 kHz), and the whole kick set (sub -6, lowmid / mid / pres / air +6). A rail value means the strip's
  measured tone is more than 6 dB from the role's target in that band; it does not say the mix needs that boost.

### What A's chain does for the same roles  [measured from the frozen session of the `_11` bounce, 39 tracks, 22 buses]

No exciter or HF lift sits on the master path. Measured items, by what reaches the 4.5-14 kHz band:

- Main (hand): the six `AS EQ` fold to a net -2.3 dB at 10 kHz (computed from saved parameters with RBJ biquads, not measured) (bell 10159 Hz -4.8 Q2, high shelf 14 kHz -3.3) and LPF 17-18.8 kHz,
  with the only lifts at 2-8 kHz (+1 to +3 dB: bell 3 kHz +3, shelf 7 kHz +1.2, shelf 2.5 kHz +1.76, bell 6350 +1.2). Then
  Tape, Bus Compressor (mix 60 %), Clip (-10.2 dB ceiling) and Limiter (+7.5 dB input).
- Saturators: `CX`/`CXVerb` (Tube EQ + Saturator), `Bateria Smash`, `Guit Corpo`, `Guit Presenca`, `Baixo Sub`; Neural Tube on `Vozes`,
  `Gtr Punch`, `Baixo Grit`; Tape on Main. No Imager or exciter in the active chains (the monitor bus has them, all bypassed).
- Cuts on the HF band that B's profiles do not have, from round 1's note section 3.3 and confirmed in the file:
  guitar bus LPF 9.0 / 9.35 kHz, riffs LPF 5.8 and 8.8 kHz and a 16 dB passive HF cut, keys bus LPF 6.65 kHz, bass LPF 4.5 kHz,
  snare chain bells at 5.86 kHz -4.1 and 3.73 kHz -2.5/-6.0, `Gtr Base Match` LPF 11.7 kHz.
- Faders (hand): `CX` -14.7, `CXVerb` -14.6 (`CX.dup2` is inactive), `CX.Tratada` -13 (a derived track, not in the rack session), `CH` -28.8,
  `OVERS` -18.1, `Bateria` bus -4.4; rack: snare strips +8, CH -25, OVERS -2.5, Drum Bus 0. Faders are not comparable across the
  two sessions (different gain staging inside the chains); only the stem loudness figures above are.

## 3. What level changes alone would do  [inferred: linear model on measured stems]

Model: for each role keep its stem's measured 1/3-octave power, add a gain per role, sum the powers (incoherent, stems are additive to
about 1 dB), remove the free overall level, compare with A on 40 Hz-12.6 kHz. It ignores that Master (glue, clip, limiter, dense) would
respond to the new balance. rms error is the root mean square of the per-band difference.

| Scenario | rms error (dB) | 63 Hz | 79 Hz | 100 Hz | 1 kHz | 5 kHz | 6.3 kHz | 8 kHz | 10 kHz | 12.6 kHz |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| now | 4.11 | -7.3 | -5.9 | -5.1 | -2.0 | +6.4 | +6.7 | +8.3 | +4.9 | +8.5 |
| each role to its 0b level (gains: bass +7.1, vocal_lead +7.3, lead +6.2, keys +5.1, kick +4.2, backs +3.8, clean +3.7, overheads +3.6, riff +2.9, base +1.5, snare -4.4) | 2.68 | -3.6 | -1.1 | -2.9 | -1.0 | +4.2 | +4.7 | +4.8 | +2.6 | +5.9 |
| + Master high shelf -4 dB at 4.5 kHz (Q 0.7) | 1.70 | -2.8 | -0.3 | -2.1 | -0.2 | +2.6 | +2.3 | +1.9 | -0.5 | +2.7 |
| + Master high shelf -6 dB at 4.5 kHz | 1.47 | -2.4 | +0.1 | -1.7 | +0.2 | +1.8 | +1.1 | +0.5 | -2.0 | +1.2 |
| + snare high shelf -6 dB at 4 kHz and Master -3 dB at 4.5 kHz | 1.56 | -2.6 | -0.2 | -1.9 | 0.0 | +2.2 | +1.9 | +0.7 | -0.9 | +2.2 |
| the above + bass +3 dB and kick +2 dB more | 1.60 | -0.9 | +2.0 | -1.1 | -0.4 | +1.8 | +1.5 | +0.3 | -1.3 | +1.8 |

A free least-squares fit of 14 role gains (regularised) reaches rms 1.7 dB with bass +8, guitar_base +6, kick +4,
vocal_lead +3.5, keys +3.4, overheads -5, snare -14.5 (all relative; overall level is free). It is not unique and pushes the
snare 10 dB below its 0b level to fix the HF with level alone, which the plan's snare target does not support, so I read it as
"A's shape needs the snare lower *and* its HF cut".

The step from 4.1 to 2.7 dB is level work (balance). Even with every role at its measured hand level, 5-12.6 kHz stays +2.6 to +5.9 dB too
strong: no per-role level explains it, because after rebalancing the HF is spread over snare 41 %, vocal 24 %, keys 11 %,
guitar 8 %, overheads 7 %, and the hand mix is simply dark (it has the LPFs and cuts listed above on almost every strip).

## 4. (c) What the AS Track Finisher Modern and the Master can close  [design reading of the code + measured values]

Code read: `plugins/native/finisher/include/sonora/finisher/modern/learn.h` (Learn: six `learn_*` slots, +-6 dB, tolerance 1.5 dB, never below
Q 1.5, Track variant only, absolute bias, never adds a notch), `src/modern/learn.cpp` (`tone_bias`: a positive delta in a `cut_here` band is
dropped, which only triggers when the raw band is 30 dB under the stem's strongest band), `data/profiles_track.json` (taste entries per role),
`data/profiles_master.json` (`dense`: tonal 0.8, air_max 3, taste = four generic bells 42.2 Hz +7.2 Q2.5, 79 Hz -3.9 Q4, 1008 Hz -3.8 Q2.2, 10159 Hz -4.8 Q2, then tape + bus compressor glue; Loudness stage after).

| Gap | Track Finisher Modern within its limits | Master (Dense) within its limits | Needs a new capability |
|---|---|---|---|
| Role level balance (snare +4.4 LU, bass -7.1, vocal lead -7.3, keys -5.1, lead -6.2...) | No: Learn moves the tone of a stem, never its level; the profile carries no level. | No | The builder's per-role gain table (or a closed loop: render subset, measure LU re mix, set the strip fader to the 0b target). The first-round `--gain role-level` landed several roles 4-7 LU off, so its table is wrong for them |
| Low end 63-100 Hz | Partly: `learn_bass` is already at +6 on snare/vocals/hats (wasted); bass, kick and guitar bass bands are not on the rail. Level change of bass/kick is the larger part (section 3: 63-100 Hz from -5..-7 to -1..-4) | The 79 Hz -3.9 bell is in the hand chain too, so keep. 42 Hz +7.2 is fine. The Dense tonal stage cannot add 60-110 Hz beyond its spectrum target | A way to make Learn spend its rail only where the target is not under a high-pass (here: bands behind HPF/LPF of the profile are a role "cut here" by definition, not by the 30 dB rule) so `learn_bass` +6 on vocals stops. Possibly a larger `bass_sub` path default |
| 4.5-14.5 kHz excess (+5 to +9 dB) | Not by Learn: the snare's tone sits on its profile target; Learn would need the snare air/pres bands (pres -1.8, air 0 now) to go to -6, which it only does if the measured tone is above target. A per-role HF cut/LPF for the roles the hand mix low-passes (snare 5.8 kHz bells, riffs, keys, bass) is profile data (`band_hz` high edge, taste entries), no new code | Dense's 10 kHz -4.8 bell is the only HF cut; no tilt, no broad shelf, no tone macro; Learn is refused on the Master | **Master Modern tone macro** (a broad tilt/high shelf, +-6 dB, a control not a bell) or a Master Learn that matches a reference or target curve. Section 3: a -4 dB shelf at 4.5 kHz alone drops rms 2.7 -> 1.7 dB |
| 0.8-2.5 kHz, 2 to 3 dB light | Yes in part: after the vocal lead (+7 LU) and keys come up it shrinks to -1..-2 dB; `learn_mid` has headroom (not on the rail except the bass and the kick) | Dense 1008 Hz -3.8 is in the hand chain too | none |
| Width / correlation (0.81 vs 0.66; side/mid -9.8 vs -6.96) | Not analysed here (not a spectral question); the guitar_base roles are narrow in B because of the source panning | Dense has side-target data | out of scope of this note |

The Learn rail: 27 of 198 learn values are on the +-6 dB rail (task figure); by reading the session, they concentrate in `learn_bass` (about 13 strips),
`learn_air` (about 10) and the kick (5). A wider rail would not help the HF excess (the rail values are positive boosts), and for the low end it
would only add boost to roles that do not own that band. The rail is not the limiter for the gap that matters.

## 5. (d) Next levers, ranked  [all proposals; effect = dB change in the section 3 linear model, not measured on the engine]

| # | Lever (proposal) | Expected effect |
|---|---|---|
| 1 | Level every role to the plan 0b target, closed loop in the builder (render subset, measure LU re mix, set the strip gain), instead of the fixed role-level table. Biggest moves: vocal_lead +7.3, bass +7.1, lead +6.2, keys +5.1, kick +4.2, snare -4.4 | rms spectrum error 4.1 -> 2.7 dB; 63-100 Hz holes from -5..-7 to -1..-4; HF excess from +5..+8 to +3..+6; snare share of 4.5-14.5 kHz 85 % -> 41 % |
| 2 | Master Modern tone macro: broad high shelf / tilt, range -8..+4 dB, default about -4 dB at 4.5 kHz in `dense` (the 12 kHz and 5-8 kHz excess is a mix property, so it belongs where the hand mix has it: the master and strip LPFs) | after lever 1: rms 2.7 -> 1.7 dB; 5-12.6 kHz from +2.6..+5.9 to +2..+3 (-6 dB: 1.5 dB rms, 10 kHz would overshoot to -2) |
| 3 | Roles that the hand mix low-passes get a high edge in their profile data (snare bells 3.7/5.9 kHz, riff LPF 5.8/8.8 kHz, keys 6.65 kHz, bass 4.5 kHz, guitar bus 9 kHz), checked against each role's measured tone | the snare part alone: -6 dB shelf at 4 kHz takes the model from 2.68 to 2.16 dB rms; 5-8 kHz -1 to -2 dB |
| 4 | Learn: treat bands inside the profile's own high-pass / low-pass as `cut_here` regardless of the 30 dB rule, so `learn_bass` +6 stops on vocals/snare/hats and `learn_air` +6 on LPF'd keys/clean/lead | no direct spectral effect measured (those boosts hit bands the profile filters); frees the rail and would free roughly 20 of the 27 rail values (my count of the saved values, not run) |
| 5 | After 1-3, more bass: `bass` +3, `kick` +2 on top of the 0b level (a lever for the sub path / `bass_sub` default amount) | 63 Hz error -2.6 -> -0.9 dB, 79 Hz becomes +2.0 (needs tuning, a trade-off) |
| 6 | Master loudness: with the levels above the sum is about 1.2 dB hotter in the model; B is 3.7 LU over A at `loud` 0 so the loud stage needs a way down (a negative trim or a pre-gain) to hit -9.45 LUFS | LUFS and crest400 (6.92 vs 8.68) are driven by the same hot snare/drum dominance; not quantified here |

Model limits for the whole table: the 0b hand figures are a 115-170 s window on a linear chain (up to 2 LU
method error against B's whole-song, Main-active stems); A is an MP3, unusable above 16 kHz, and its 12.6 kHz
band may be 1-2 dB off. "3.7 LU over at `loud` 0" here is against the hand mix (-9.45 LUFS); the "4.3 LU" in
the loud-solve report is against the solve target (-10.00 LUFS): two references, same bounce.

## 6. Uncertainty and what was not determined

- Measured: B and R1 and A spectra, the stem band shares, stem loudness re mix, the saved session chains, the
  computed hand Main EQ net curve (RBJ biquads from the saved parameters). Inferred: everything in sections 3 and 5 (a linear stem model).
- A is an MP3; above 16 kHz it is not usable, and the 12.6 kHz band could already be pulled by the codec by an unknown 1-2 dB. The 5-10 kHz
  excess is too large for that (+5 to +8 dB) and R1 shows the same.
- LUFS normalisation (K-weighting lifts above ~2 kHz) vs RMS: both are shown, the verdict is the same.
- The hand per-role stems were not rendered (the frozen session was not opened or rendered; the instruction was read-only). The hand levels are the 0b
  numbers (115-170 s window, linear chain), so the "B minus hand" column mixes a window and a method difference of up to 2 LU. A hand-side stem render over
  the whole song would remove this.
- Not separable here: how much HF the Master chain (glue, clip, limiter) adds or removes in B; there is no Main-bypassed render of the rack session.
  The sum of stems (each with the Main active) matches the mix to 1 dB, which suggests the Master is close to linear for each role alone.
- Whether `air_max_db` (3 dB in Dense) caps Learn's air bias is not determined from the code read.
- Nobody listened to B. A spectrum within a tolerance is not the owner's verdict.
