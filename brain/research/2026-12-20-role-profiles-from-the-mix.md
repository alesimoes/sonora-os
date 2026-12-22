# Role profiles measured from the finished mix: what the hand-made mix did to the raw tracks (2026-12-20)

Purpose: starting data for a plug-in per role (snare, kick, toms, overheads, bass, base guitar, riff guitars, solo, vocal lead, vocal backs, keys) that turns raw tracks into the finished sound. Everything below is a measurement of the session as saved (official file read-only, 16:41); nothing was listened to. JSON with all 58-band curves: `brain/research/2026-12-20-role-profiles-from-the-mix.json`. Session structure: `brain/research/2026-12-20-uofend-mix-architecture.md`.

## 1. Method (what was run)

- Engine: throwaway `sonora-engine --dir /home/alexandre/Sessions/_claude_render --backend fake --headless --control-socket <private 0700 dir>`, one boot per session variant, many `sonora-ctl send mix.bounce 0 "mode=offline start=S end=E file=wav format=float32 dither=none source=tracks:<ids> name=<tag>"` (same call as `mix/render.py`; a throwaway offscreen `sonora-ui --open` was started as `render.py` does, it printed "--open was refused" because the engine had already loaded the folder session, so it did nothing). Scripts: `/tmp/claude-1000/s/750174306856/scratchpad/roles/{mk.py,mk2.py,run.py,run2.py,an.py,rep2.py,rep3.py}`. The official `.sonora` JSON was only read; edited copies were written to the scratch session file. Twelve audio files missing from the scratch `Audio Files` were symlinked there (read-only targets). Render outputs were deleted after measuring.
- A `source=tracks:` bounce is the engine's solo-copy stem: the role's tracks plus the buses they feed, sends as saved, so "stem" = the role's own strips, its buses and its share of shared buses (Bateria, Sala, Bateria Smash, Voz Smash...). Roles (track ids): snare CX/CXVerb/CX.dup2/CX.Tratada; kick BMB.dup1; toms T1-T3; oh CH+OVERS; drums = all ten drum tracks; bass BaixoL (BaixoM is muted); gbase Gtr Base Match (the four Guit R/L tracks are muted in the mix); riffs Guit RIF L/R; solo Guitar Solo; clean Guit Clean + Guitar Clean 2; vlead Voz, Voz3, voz5; vback harmonies + Voz 2/4/6; keys the five Teclado tracks. Caixa Estalo is a muted bus in the saved mix, so it is not part of the finished snare.
- Session variants: `main` = the saved session (Main chain active, automation active). `nomain` = same with the 10 Main inserts bypassed (linear chain). `raw` = every track's inserts deleted, every bus insert bypassed, all sends removed, all faders 0 dB, bus pans 0, automation lanes removed and mode off, Main chain bypassed. Track pan and region gain/fades were kept (pan is placement; region edits are the audio). Strip filters: Voz3's 80 Hz high-pass was moved to 20 Hz instead of switched off, because a session with any strip filter `on=false` loaded and bounced pure silence on this engine (measured, cause not found; see section 7). `v1..v4`, `nosala` = the saved session with one parallel send removed, or the Sala bus muted.
- Window: music time 115-170 s only (music time = seconds from the bounce start, sample 214320), 55 s per render, sections S1 quiet 115-130, S2 riff 132-148, S3 full 150-170. The brief asked 100-130 / 150-190; the window was cut to fit the 90 minute cap (renders of 55 s take about 20 s each, but each session boot costs about 1 min). Every render starts cold at 115 s (compressor/reverb state not warmed). Extra windows: 30-75 s (vocals, keys, solo, drums) and 5-75 s (toms), raw and finished only.
- Metrics (`an.py`): Welch FFT 8192, Hann, 50 % overlap, mean of L and R power, integrated over 1/6-octave bands (centres 20 Hz x 2^(i/6), 58 bands, to 14.5 kHz); LUFS I and LRA from ffmpeg `ebur128` per section (resolution 0.1 LU, so differences under 0.2 LU are noise); crest = peak/RMS of the section; crest400 = median of 400 ms block peak-to-RMS over the louder half (same as the earlier final measurement); L/R correlation; side/mid power ratio per band (<150, 150-400, 0.4-2k, 2-8k, >8k).
- Tone delta ("what the mix gave it") = finished minus raw, each normalised to equal total power 20 Hz-16 kHz. The brief said equal LUFS; for sparse sources (snare, toms) the gated integrated LUFS and the ungated average spectrum disagree, so total power is used; the LUFS-normalised curves are in the JSON (`tone_*_lufsnorm_*`).
- Level in the mix: (a) stem LUFS minus full-mix LUFS in the `nomain` session ("linear chain"); (b) same in `main` ("Main active", stem alone through the nonlinear Main chain: does not add up, see section 6); (c) drop of the full-mix LUFS when the role is removed (`rest_<role>` renders = all tracks except the role; resolution 0.1 LU, so only large ones mean anything). The `main` full mix reads -10.0 LUFS, LRA 3.4, crest400 9.6, corr 0.71, matching the earlier whole-song measurement (-10.0 LUFS). The raw sum of all tracks at 0 dB reads -8.8 LUFS; `nomain` full is -22.6 LUFS, i.e. the Main chain adds about +12.6 LU (EQ output, limiter input +7.5 dB, clip).

## 2. Per-role summary for the plug-in designer (read with the tables in section 4)

Level numbers are LU re the full mix, linear chain / Main active, window 115-170 unless said. "Target spectrum" is the 1/3-octave curve of Table G (finished minus raw at equal total power; Main active), full 1/6-octave curve in the JSON. Raw bands with almost no energy (below a high-pass, above a low-pass) show huge numbers (20-30 dB): treat those as "cut here", not as a gain to reproduce.

- **Snare** (4 tracks + Caixa Punch/Verb + Sala + Bateria bus). Level -5.1 / -6.5 (riff -5.9, full -5.3). Tone: +8 dB at 64 Hz and +8 dB at 160-200 Hz, dip -3..-4 dB at 0.5-1 kHz, +4..+6 dB at 2.5-6.4 kHz, flat above 8 kHz; bands: sub +4.7, 60-150 +5.2, 150-400 +3.4, 0.4-2k -3.0, 2-6k +4.1, 6-16k +4.8. Dynamics: crest400 24.3 -> 17.0 dB (-7.3 dB: the snare is heavily limited/compressed), LRA unchanged (8.2 -> 8.5). Width: raw is mono-like (corr 0.99); finished corr 0.94, side/mid in 0.4-2k -24.5 -> -13.3 dB (hard-panned CX/CXVerb pair plus reverb/chorus on the verb track). Parallel: Caixa Punch adds about +0.65 dB at 150-400 and drops the stem by 0.3-0.4 LU when removed (path about -11 dB re stem, estimated): medium. Caixa Verb: stem drop 0.1-0.2 LU, +0.67 dB at 0.4-2k, path about -13.5 dB (estimated): cosmetic. Sala adds nothing measurable.
- **Kick** (BMB.dup1 + Bateria Punch share). Level -12.5 / -10.9. Tone: sub -1.0, 60-150 +0.5, 150-400 +6.6, 0.4-2k +6.3, 2-6k +8.2, 6-16k +10.2 (+6 dB at 160-400 Hz, +4..+9 dB at 2.5-6.4 kHz, -25 dB at 20 Hz from the 30 Hz high-pass): a click/attack lift and a scoop of the sub below 40 Hz; part of the HF comes from the Bateria bus +6 dB shelf at 3.3 kHz. Dynamics: crest400 13.8 -> 14.9 (more peaky, +1.1 dB), LRA 4.2 -> 4.9. Mono (S/M below -27 dB).
- **Toms** (T1-T3). In 115-170 s the finished toms are gated to nothing (finished stem under -45 LUFS), so section values are N/A; raw bleed there is -37 LUFS. With real hits (5-75 s): raw -27.3 -> finished -28.5 LUFS, crest400 12.6 -> 16.9, LRA 11.5 -> 5.0 (gate evens out bleed), tone: sub -8.1, 60-150 +0.5, 150-400 -0.8, 0.4-2k +1.5, 2-6k -5.3, 6-16k -7.4 (darker; cuts 72-105 Hz -3.5 dB, T3 -6 dB at 283 Hz). Level re full mix was not measured; ESTIMATE from faders (-13 dB, Bateria bus -4.4 dB) and the raw stem 18 dB below the snare: about -35..-40 LU re mix. Toms are the weakest-supported role: no section with both hits and the full mix was rendered.
- **Overheads/cymbals** (CH, OVERS). Level -11.4 / -10.8, rising with the song: -19.1 (quiet), -13.3 (riff), -9.8 (full) re mix, a 9 dB crescendo that is mostly the performance (raw stem rises 12 dB over the same sections) with the faders at fixed values. Tone: sub -17.3 (high-pass 69-340 Hz), 60-150 -0.5, 150-400 +2.5, 0.4-2k -4.6 (-9 dB at 0.8-1 kHz), 2-6k +0.1, 6-16k -1.6. Dynamics: crest400 15.9 -> 15.6, LRA 14.1 -> 15.7 (untouched). Width narrowed: corr 0.27 -> 0.66, side/mid at 0.4-2k -0.5 -> -4.6 dB, 2-8k -1.2 -> -5.3 (Utility width 55 %).
- **Drums whole** (all ten tracks + Bateria bus + Smash + Sala). Level -5.8 / -5.8; sections -19.1 / -7.6 / -4.7 (quiet/riff/full). Tone: sub -2.4, 60-150 -0.9, 150-400 +5.0, 0.4-2k -1.3, 2-6k +3.8, 6-16k +0.2 (verse window: -1.9, -1.4, +5.2, -0.7, +3.7, -0.4: stable). Dynamics: crest400 15.2 -> 14.0, LRA 17.6 -> 19.4 (the mix widens the section-to-section range slightly). Width: corr 0.87 -> 0.90 but side/mid 2-8k -3.5 -> -9.3 dB: highs narrowed by about 6 dB. Bateria Smash (parallel compression + reverb): removing it drops the stem 0.5-0.6 LU, path about -9 dB re stem, +0.6..+0.9 dB at 60 Hz-16 kHz (not at sub): medium, glue.
- **Bass** (BaixoL + Baixo bus + Baixo Sub + Baixo Grit). Level -11.1 / -11.9 (sections -10.6, -10.2, -12.0). Tone (large): sub +14.5 dB (+17 dB at 32 Hz, +22 dB at 40 Hz), 60-150 -0.7, 150-400 +2.7, 0.4-2k +8.7 (+10..+12 dB at 640 Hz-1.3 kHz), 2-6k -0.1, 6-16k -7.9 (low-pass 4.5 kHz). Dynamics: crest400 7.8 -> 8.2, LRA 5.8 -> 2.5 (strong levelling: the Compressor + Baixo Sub multiband). Mono. Parallel paths: Baixo Sub is essential: removing it drops the stem 1.6-1.9 LU, path about -4.5 dB re stem, +2.6 dB at 60-150 Hz and +0.9 dB at 20-60 Hz. Baixo Grit is the mid content: +7.6 dB at 0.4-2 kHz and +2.5 dB at 2-6 kHz (path -0.8 dB re stem inside 0.4-2k, i.e. nearly all of the bass's midrange is the Grit bus), yet stem LUFS goes UP 0.3-0.5 LU when Grit is removed (it cancels 1.5 dB at 150-400 Hz and 0.5 dB at 60-150 Hz: phase/Main-chain interaction, not resolved). For tone: essential; for loudness: neutral/negative.
- **Guitar base** (Gtr Base Match + Gtr Body/Presence/Sub/Punch). Level -6.3 / -5.7; sections -8.6 / -4.3 / -6.7 (quiet/riff/full; automation lifts the guitar 4.3 dB at the riff and drops it 2.4 dB at the full section). Tone: close to raw except sub +6.8 (+9 dB at 40 Hz, +7.5 at 50 Hz, from Gtr Sub), 150-400 +3.4 (+4.5..+4.7 at 160-200 Hz), 0.4-2k -0.9, 2-6k -0.4, 6-16k -1.0 (-3..-4 dB above 8 kHz). Dynamics: crest400 12.4 -> 12.1, LRA 8.3 -> 6.2. Width: raw is two uncorrelated channels (corr 0.00, side/mid 0 dB); finished corr 0.27, side/mid <150 Hz -0.1 -> -8.9 dB (Bass Mono below 110 Hz), 0.4-2k 0 -> -2.7, 2-8k +0.3 -> -2.1, >8k +0.1 -> -2.4 dB. Parallel paths (path removed, stem LUFS drop, band change when present): Gtr Punch 1.0-1.1 LU, path about -6.7 dB re stem, +1.3 dB at 0.4-16 kHz: the biggest guitar path in loudness. Gtr Sub 0.2-0.3 LU but +9.1 dB at 20-60 Hz and +7.3 dB at 60-150 Hz: essential for the low end (it IS the sub). Gtr Presence 0.4-0.5 LU, +0.85 dB at 2-6k: medium. Gtr Body 0.1 LU, +0.8 dB at 150-400: cosmetic. Sala: none.
- **Guitar riffs** (Guit RIF L/R through the Guit bus, whose Sala/Corpo/Presenca sends are inside the stem but not isolated). Level -4.0 / -4.4 (riff) and -4.3 (full) linear; Main active -3.1. Tone (largest of any role): 60-150 +10.6, 150-400 +9.4 (+11..+14 dB at 80-250 Hz), 0.4-2k +0.6, 2-6k -3.5, 6-16k -8.1 (-20..-25 dB above 8 kHz: 5.8 kHz low-pass and -10 dB shelf); the +21..+23 dB at 20-32 Hz is a boost of an empty band, not a target. Per section: 60-150 +9.6 (riff) vs +13.7 (full) and 150-400 +6.5 vs +15.1: automation on the low-shelf and bell lanes works harder in the full section. Dynamics: crest400 12.6 -> 11.4, LRA 4.5 -> 4.2. Width: corr 0.62 -> 0.67, side/mid below 150 Hz -6.3 -> -10.6 dB, rest unchanged (Bass Mono on the Guit bus). Raw stem -16.2 -> finished -13.1 LUFS: the riff stem is boosted by about +3 LU relative to the raw sum (the bus is at -12.2 dB but the riff tracks sit at +7.2/+8.7 dB).
- **Guitar solo.** Present only in the quiet section of the window (S1: level -4.7 / -3.3 re mix; silent from 132 s). Tone: sub unreliable (the band is empty after the 108 Hz high-pass; -8.6 in the 30-75 s window, +1.8 in 115-170 only because the Main chain lifts it), 60-150 +1.2..+1.5, 150-400 +1.3..+3.1, 0.4-2k -1.5..-1.8, 2-6k +0.6..+2.9, 6-16k -14.3..-15.1 dB (low-pass 5 kHz; -14 dB at 6.4 kHz). Dynamics: crest 13.3 -> 13.4, LRA 15.4 -> 13.8 (23.7 -> 16.8 in the 30-75 s window). Width: mono -> corr 0.94, side/mid -135 -> -16 dB (the stereo echo, 20 % mix). The solo is at +12 dB on its fader; raw -20.3 -> finished -14.2 LUFS.
- **Guitar clean** (Guit Clean, Guitar Clean 2; extra, no raw pairing in the full table). Finished -15.6 re mix in S1 only; the raw render was not completed (job dropped for time), so no delta.
- **Vocal lead** (Voz, Voz3, voz5). Only S3 of the window has singing (S1 and S2 silent): level -3.0 / -3.3 re mix. **Erratum (2026-12-22, plan finisher.role_rack 11f.4):** S3 holds only about 2 s of the lead (it sings from about 5 s to about 100 s and from about 172.5 s of session time, and is silent from about 136 s to about 172.5 s), so the s3 and `all` vocal values are an onset after silence, not a level. The level to use is `roles.vlead.verse` in the JSON: window 20-90 s bounce clock, -3.4 LU nomain / -3.6 LU main, halves -3.24 and -3.58. Tone (S3; verse window in brackets): 2-6k +8.2 [+8.4] (+11..+15 dB at 2.5-3.2 kHz, +12 at 5 kHz), 6-16k +3.2 [+6.6], 0.4-2k -4.0 [-1.9], 150-400 -0.5 [+1.1], 60-150 +2.7 [-16.4: high-pass 144-162 Hz], sub -4.7. Dynamics: LRA 15.5 -> 10.0 [13.6 -> 11.8] (the mix evens the vocal by about 4-5 LU), crest400 12.6 -> 13.9 [11.4 -> 11.1]. Width: mono -> corr 0.94, side/mid about -16..-24 dB: tiny width (echo/reverb). Parallel: Voz Smash (compression 8:1 + EQ, send 0 dB, bus -8 dB) is essential: removing it drops the stem 3.1 LU, path about -2.9 dB re stem, +4.2 dB at 2-6 kHz and +3.9 dB at 6-16 kHz. Sala: drop 0.3 LU, +1.1 dB at 0.4-2k: cosmetic.
- **Vocal backs/harmonies.** **Erratum (2026-12-22, plan finisher.role_rack 11f.4):** like the lead, the backs sing from about 6 s to about 100 s of session time and are silent or bleed from about 102 s to about 172 s, so the values below (115-170 window, stem -41.4 LUFS) are bleed and one onset, not a level; use `roles.vback.verse` in the JSON: window 20-90 s bounce clock, -21.2 LU nomain / -21.1 LU main, halves -20.71 and -21.44. Level -19.6 / -19.4 re mix (S3): about 16 LU below the lead. Tone: 2-6k +5.4 [+7.9], 6-16k +1.4 [+6.2], 60-150 -19 [-4.5] (180 Hz high-pass), 0.4-2k -5.5 [-1.7]. Dynamics: LRA 25.6 -> 20.4, crest400 20.0 -> 17.8. Width: raw corr 0.92 -> 0.99 (panned harmonies collapse; side/mid -12 -> -23 dB at 0.4-2k, -13 -> -31 dB above 8 kHz: the finished backs are narrower). Voz Smash drops the stem 5.6 LU (path about -1.4 dB re stem): the backs are almost entirely the Smash path.
- **Keys** (Teclado bus, 5 tracks). Level -3.2 / -4.5 over the window; sections quiet -2.7, riff -7.0 (automation lowers the keys 4.3 dB when the riff starts), silent at 150-170. Tone: high-pass about 198 Hz (sub -15, 60-150 -22 relative), 150-400 +5.5 [+8.1], 0.4-2k +0.6 [+5.4], 2-6k +3.3 [+8.9], 6-16k +1.3 [+5.0]; the 8-13 kHz range is cut (-7 dB at 8 kHz, -20..-32 dB at 10-13 kHz, low-pass 6.6 kHz). Dynamics: crest400 9.4 -> 11.1, LRA 3.3 -> 3.6. Width: raw mono, finished corr 0.99, side/mid -24..-31 dB: essentially mono. Sala: none measurable.

## 3. Conclusions as design targets

- Ranking of what the mix changes most in tone (max |band delta| at 1/3 octave): riffs (+14 dB at 100-250 Hz, -20 dB above 8 kHz), bass (+22 dB at 40 Hz, +11 dB at 0.8-1 kHz, -23 dB at 13 kHz), vocal lead (+15 dB at 3.2 kHz), keys (HPF + HF roll-off), kick, snare (+8 dB at 64 Hz and 160 Hz); the guitar base, overheads and drums-as-a-whole are close to raw apart from a few band moves.
- Dynamics: the finished mix is compression-led on snare (-7 dB crest), vocal lead (LRA -5 LU), bass (LRA -3.3 LU), gbase (LRA -2 LU), toms (LRA -6.5 LU, from gating). Kick, overheads, riffs, keys, solo are essentially un-squashed (crest within +-1.7 dB). The full mix: crest400 9.6 dB vs raw sum 22.5 (peak/RMS), LRA 3.4 vs 4.9, set by the Main chain.
- Width: raw mono sources stay near-mono (kick, bass, keys, lead); the guitar base is the only role made narrower from truly wide (corr 0.00 -> 0.27); overheads and drum highs are narrowed by 4-6 dB side/mid; the snare gains width (+5..+11 dB side/mid) through the hard-panned CX/CXVerb pair.
- Parallel paths, essential vs cosmetic by the removal tests (stem LUFS drop; band change). ESSENTIAL: Voz Smash (3.1 LU lead, 5.6 LU backs), Baixo Sub (1.6-1.9 LU), Gtr Sub (it is the only low end of the guitar base: +9 dB 20-60 Hz), Gtr Punch (1.0-1.1 LU), Baixo Grit for tone (+7.6 dB in 0.4-2k). MEDIUM: Caixa Punch (0.3-0.4 LU), Bateria Smash (0.5-0.6 LU), Gtr Presence (0.4-0.5 LU). COSMETIC: Caixa Verb (0.1-0.2 LU), Gtr Body (0.1 LU), Sala for every role measured (0-0.3 LU; the return is 12-16 dB under the stem, estimated). Not tested: Guit Corpo/Presenca sends of the Guit bus, Baixo bus EQ, Voz Smash vs Vozes bus EQ separately.
- Level targets (linear chain, LU re full mix): vlead -3.0, keys -3.2 (-2.7 quiet, -7.0 riff), riffs -4.0, solo -4.7 (only present at the quiet section), snare -5.1, drums-whole -5.8, gbase -6.3, bass -11.1, oh -11.4, kick -12.5, vback -19.6, toms about -35..-40 (estimated). Stems do not sum to the mix because they overlap in time and share the Main chain; use these as ordering and relative level, not as faders.

## 4. Tables (all measured on the 115-170 s window unless the title says otherwise)

### Table A. Whole window (115-170 s music time), per role

| role | raw LUFS | finished LUFS (Main active) | level re full mix, linear chain (LU) | level re full mix, Main active (LU) | full mix drops when role removed (LU) | crest400 raw->fin (dB) | LRA raw->fin (LU) | L/R corr raw->fin |
|---|---|---|---|---|---|---|---|---|
| snare | -13.8 | -16.5 | -5.1 | -6.5 | 0.2 | 24.3 -> 17.0 | 8.2 -> 8.5 | 0.99 -> 0.94 |
| kick | -16.3 | -20.9 | -12.5 | -10.9 | 0.1 | 13.8 -> 14.9 | 4.2 -> 4.9 | 1.00 -> 1.00 |
| toms | not measurable | | | | | | | |
| oh | -17.1 | -20.8 | -11.4 | -10.8 | 0.2 | 15.9 -> 15.6 | 14.1 -> 15.7 | 0.27 -> 0.66 |
| drums | -12.1 | -15.8 | -5.8 | -5.8 | 0.7 | 15.2 -> 14.0 | 17.6 -> 19.4 | 0.87 -> 0.90 |
| bass | -21.6 | -21.9 | -11.1 | -11.9 | 0.2 | 7.8 -> 8.2 | 5.8 -> 2.5 | 1.00 -> 1.00 |
| gbase | -13.2 | -15.7 | -6.3 | -5.7 | 1.2 | 12.4 -> 12.1 | 8.3 -> 6.2 | -0.00 -> 0.27 |
| riffs | -16.2 | -13.1 | -4.0 | -3.1 | 1.5 | 12.6 -> 11.4 | 4.5 -> 4.2 | 0.62 -> 0.67 |
| solo | -20.3 | -14.2 | -5.1 | -4.2 | 0.3 | 13.2 -> 13.4 | 15.4 -> 13.8 | 1.00 -> 0.94 |
| clean | n/a | -25.6 | -16.1 | -15.6 | n/a | n/a -> 11.5 | n/a -> 13.9 | n/a -> 1.00 |
| vlead | -14.6 | -12.3 | -2.2 | -2.3 | 0.0 | 12.6 -> 13.9 | 15.5 -> 10.0 | 1.00 -> 0.94 |
| vback | -21.0 | -28.4 | -18.8 | -18.4 | 0.0 | 20.0 -> 17.8 | 25.6 -> 20.4 | 0.92 -> 0.99 |
| keys | -12.7 | -14.5 | -3.2 | -4.5 | 0.3 | 9.4 -> 11.1 | 3.3 -> 3.6 | 1.00 -> 0.99 |

### Table B. Level re full mix per section, linear chain (Main bypassed) / Main active, LU

| role | quiet 115-130 | riff 132-148 | full 150-170 |
|---|---|---|---|
| snare | silent | -5.9 / -7.4 | -5.3 / -6.7 |
| kick | silent | -13.0 / -11.9 | -12.5 / -11.0 |
| toms | silent | silent | silent |
| oh | -19.1 / -21.1 | -13.3 / -14.1 | -9.8 / -9.1 |
| drums | -19.1 / -21.0 | -7.6 / -8.2 | -4.7 / -5.0 |
| bass | -10.6 / -11.4 | -10.2 / -11.1 | -12.0 / -13.1 |
| gbase | -8.6 / -7.6 | -4.3 / -4.1 | -6.7 / -6.4 |
| riffs | silent | -4.4 / -4.1 | -4.3 / -3.5 |
| solo | -4.7 / -3.3 | silent | silent |
| clean | -15.7 / -14.9 | silent | silent |
| vlead | silent | silent | -3.0 / -3.3 |
| vback | silent | silent | -19.6 / -19.4 |
| keys | -2.7 / -3.6 | -7.0 / -8.4 | silent |

### Table C. Tone delta by broad band (finished minus raw, both normalised to the same total power 20 Hz-16 kHz), dB; Main active, window 115-170

| role | sub 20-60 | bass 60-150 | lowmid 150-400 | mid 0.4-2k | pres 2-6k | air 6-16k |
|---|---|---|---|---|---|---|
| snare | 4.7 | 5.2 | 3.4 | -3.0 | 4.1 | 4.8 |
| kick | -1.0 | 0.5 | 6.6 | 6.3 | 8.2 | 10.2 |
| toms | n/a |
| oh | -17.3 | -0.5 | 2.5 | -4.6 | 0.1 | -1.6 |
| drums | -2.4 | -0.9 | 5.0 | -1.3 | 3.8 | 0.2 |
| bass | 14.5 | -0.7 | 2.7 | 8.7 | -0.1 | -7.9 |
| gbase | 6.8 | -0.6 | 3.4 | -0.9 | -0.4 | -1.0 |
| riffs | 5.6 | 10.6 | 9.4 | 0.6 | -3.5 | -8.1 |
| solo | 2.5 | 1.9 | 2.1 | -1.1 | 1.4 | -13.6 |
| clean | n/a |
| vlead | -4.0 | 2.5 | 1.0 | -2.5 | 9.8 | 4.9 |
| vback | -7.4 | -16.6 | -0.0 | -3.1 | 7.8 | 3.8 |
| keys | -14.8 | -21.2 | 6.0 | 1.1 | 3.9 | 1.9 |

### Table D. Same, linear chain (Main chain bypassed): the part the role strips and buses did

| role | sub 20-60 | bass 60-150 | lowmid 150-400 | mid 0.4-2k | pres 2-6k | air 6-16k |
|---|---|---|---|---|---|---|
| snare | 1.1 | 3.8 | 2.1 | -1.2 | 2.4 | 2.5 |
| kick | -2.6 | 1.7 | 7.2 | 8.0 | 7.9 | 10.6 |
| toms | n/a |
| oh | -19.3 | -0.3 | 1.2 | -3.7 | -1.1 | 0.5 |
| drums | -6.0 | -1.5 | 4.5 | 2.0 | 3.2 | 1.4 |
| bass | 9.0 | -0.1 | -1.0 | 9.3 | -3.1 | -11.2 |
| gbase | 4.1 | -0.3 | 2.0 | 0.4 | -2.1 | -2.5 |
| riffs | -4.1 | 10.6 | 8.8 | 2.3 | -5.2 | -10.1 |
| solo | -34.3 | 1.6 | 2.0 | -0.1 | -0.2 | -16.1 |
| clean | n/a |
| vlead | -8.1 | 0.6 | 0.2 | -1.3 | 7.2 | 5.3 |
| vback | -27.9 | -22.1 | -0.4 | -1.5 | 5.8 | 3.3 |
| keys | -68.7 | -22.8 | 5.4 | 1.5 | 0.3 | -1.6 |

### Table E. Tone delta per section (Main active), bands as above

| role | section | sub 20-60 | bass 60-150 | lowmid 150-400 | mid 0.4-2k | pres 2-6k | air 6-16k |
|---|---|---|---|---|---|---|---|
| snare | riff | 5.8 | 5.0 | 3.0 | -3.1 | 3.9 | 4.6 |
| snare | full | 4.4 | 5.3 | 3.6 | -3.0 | 4.2 | 5.0 |
| kick | riff | -1.0 | 0.9 | 7.2 | 7.7 | 7.2 | 7.3 |
| kick | full | -0.9 | 0.3 | 6.1 | 5.5 | 8.3 | 10.6 |
| oh | quiet | -15.0 | 1.4 | 3.6 | -3.5 | 1.9 | -1.2 |
| oh | riff | -16.9 | -0.2 | 2.7 | -4.5 | 0.1 | -3.0 |
| oh | full | -17.4 | -0.7 | 2.3 | -4.7 | 0.1 | -1.3 |
| drums | quiet | -19.2 | 0.4 | 3.7 | -3.5 | 1.9 | -1.0 |
| drums | riff | -2.2 | -0.3 | 5.5 | -0.0 | 5.3 | -0.1 |
| drums | full | -2.3 | -1.1 | 4.7 | -1.7 | 3.4 | 0.2 |
| bass | quiet | 15.1 | -0.5 | 3.6 | 10.4 | 1.1 | -6.9 |
| bass | riff | 10.0 | -0.6 | 2.7 | 9.7 | 2.1 | -7.2 |
| bass | full | 16.1 | -0.9 | 2.5 | 9.6 | 1.0 | -6.9 |
| gbase | quiet | 6.8 | -1.0 | 3.3 | -1.6 | -0.9 | -1.0 |
| gbase | riff | 6.3 | -1.9 | 2.7 | 0.1 | 0.8 | 0.6 |
| gbase | full | 7.0 | 1.4 | 3.6 | -1.0 | -0.3 | -0.8 |
| riffs | riff | 4.0 | 8.2 | 5.2 | 1.1 | -2.8 | -7.6 |
| riffs | full | 6.9 | 11.7 | 13.2 | 0.5 | -3.7 | -8.2 |
| solo | quiet | 2.4 | 1.8 | 2.0 | -1.1 | 1.3 | -13.7 |
| vlead | full | -3.4 | 4.1 | 0.9 | -2.7 | 9.5 | 4.5 |
| vback | full | -7.0 | -16.7 | -0.3 | -3.1 | 7.6 | 3.6 |
| keys | quiet | -14.9 | -20.9 | 6.2 | 1.2 | 4.0 | 1.9 |
| keys | riff | -16.6 | -24.8 | 5.4 | 0.3 | 2.9 | 0.7 |

### Table F. Width: side/mid (dB) per band, raw -> finished (window 115-170)

| role | <150 | 150-400 | 0.4-2k | 2-8k | >8k |
|---|---|---|---|---|---|
| snare | -22.3 -> -18.4 | -19.4 -> -16.1 | -24.5 -> -13.3 | -22.4 -> -18.1 | -23.1 -> -14.7 |
| kick | mono -> -40.2 | mono -> -27.3 | mono -> -22.8 | mono -> -24.9 | mono -> -27.1 |
| oh | -3.4 -> -3.7 | -2.9 -> -7.0 | -0.5 -> -4.6 | -1.2 -> -5.3 | -2.7 -> -5.6 |
| drums | -22.4 -> -21.8 | -6.2 -> -11.2 | -11.8 -> -11.3 | -3.5 -> -9.3 | -2.8 -> -5.7 |
| bass | mono -> mono | mono -> mono | mono -> mono | mono -> mono | mono -> -74.8 |
| gbase | -0.1 -> -8.9 | 0.1 -> 1.2 | 0.0 -> -2.7 | 0.3 -> -2.1 | 0.1 -> -2.4 |
| riffs | -6.3 -> -10.6 | -6.3 -> -7.5 | -6.5 -> -6.6 | -6.2 -> -5.9 | -6.4 -> -7.6 |
| solo | mono -> -17.6 | mono -> -15.8 | mono -> -15.5 | mono -> -14.3 | mono -> -16.9 |
| vlead | -61.5 -> -21.6 | -50.7 -> -17.4 | -57.3 -> -16.2 | -51.7 -> -21.3 | -58.4 -> -23.8 |
| vback | -16.9 -> -20.6 | -13.6 -> -21.1 | -12.0 -> -23.0 | -17.6 -> -25.0 | -13.0 -> -31.0 |
| keys | mono -> -31.2 | mono -> -23.6 | mono -> -23.6 | mono -> -18.8 | mono -> -30.4 |

### Table G. Tone delta at 1/3-octave centres (finished minus raw, equal total power, Main active), dB

| Hz | snare | kick | toms | oh | drums | bass | gbase | riffs | solo | clean | vlead | vback | keys |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 20 | -2.8 | -23.4 | n/a | -21.8 | -24.3 | -2.4 | 0.7 | 19.9 | 19.5 | n/a | -4.0 | -10.6 | -15.4 |
| 25 | 0.5 | -14.1 | n/a | -23.6 | -15.1 | 4.1 | 1.8 | 20.3 | 18.2 | n/a | -4.3 | -7.7 | -19.6 |
| 32 | 4.1 | -5.7 | n/a | -23.4 | -6.8 | 16.7 | 5.5 | 21.0 | 15.2 | n/a | -5.1 | -4.1 | -19.1 |
| 40 | 5.5 | 0.9 | n/a | -21.4 | -0.7 | 21.8 | 8.6 | 17.0 | 9.9 | n/a | -6.0 | -6.7 | -11.7 |
| 50 | 6.3 | 3.1 | n/a | -15.9 | 1.6 | 11.9 | 7.0 | 3.8 | -2.5 | n/a | -2.5 | -8.9 | -7.2 |
| 64 | 8.3 | 2.5 | n/a | -4.3 | 1.1 | 1.9 | 4.4 | -1.8 | -11.4 | n/a | 1.4 | -9.3 | -12.8 |
| 80 | 0.5 | -2.6 | n/a | -0.5 | -4.1 | -1.1 | 1.4 | 9.2 | -6.3 | n/a | -12.2 | -18.8 | -18.0 |
| 101 | 3.4 | -0.5 | n/a | -0.5 | -1.9 | 1.2 | -0.5 | 12.1 | 3.0 | n/a | -6.7 | -21.3 | -21.8 |
| 127 | 5.7 | 4.3 | n/a | -0.6 | 2.3 | -0.4 | -1.3 | 9.8 | 2.6 | n/a | 0.8 | -16.4 | -20.3 |
| 160 | 7.9 | 6.8 | n/a | 3.6 | 5.3 | 2.8 | 4.3 | 11.8 | 5.0 | n/a | 8.4 | -2.0 | -3.8 |
| 202 | 7.0 | 7.6 | n/a | 1.5 | 5.4 | 5.2 | 4.0 | 10.2 | 4.0 | n/a | 5.8 | -9.1 | 4.5 |
| 254 | 2.6 | 6.2 | n/a | 0.1 | 4.2 | -2.0 | 2.6 | 11.8 | -0.8 | n/a | 0.2 | -8.6 | 6.0 |
| 320 | 1.5 | 7.8 | n/a | 0.3 | 3.5 | 3.0 | 2.2 | 8.8 | 3.0 | n/a | 1.1 | 7.0 | 5.0 |
| 403 | -1.5 | 8.8 | n/a | -2.6 | 0.2 | 6.3 | 3.0 | 3.2 | 3.9 | n/a | 4.2 | -1.8 | 4.0 |
| 508 | -3.2 | 5.7 | n/a | -7.2 | -1.7 | 7.1 | -1.5 | 2.0 | -3.1 | n/a | -4.1 | -12.4 | 0.3 |
| 640 | -4.0 | 4.2 | n/a | -8.4 | -2.2 | 10.3 | -0.8 | 5.8 | -1.9 | n/a | 4.1 | 6.5 | 1.8 |
| 806 | -3.7 | 4.0 | n/a | -9.5 | -1.9 | 11.8 | -0.7 | 1.7 | -4.0 | n/a | 2.7 | -4.8 | 1.7 |
| 1016 | -3.3 | 2.5 | n/a | -9.9 | -1.6 | 10.7 | -2.5 | -3.6 | -6.7 | n/a | 0.5 | -6.2 | 1.0 |
| 1280 | -1.3 | 2.9 | n/a | -6.3 | 0.3 | 10.0 | -1.1 | -2.9 | -1.9 | n/a | 6.5 | -0.4 | 2.8 |
| 1613 | -0.7 | 2.7 | n/a | -3.5 | 0.2 | 7.7 | -0.9 | -2.5 | 1.7 | n/a | 9.1 | 0.9 | 3.9 |
| 2032 | 0.3 | 4.4 | n/a | -0.9 | 1.5 | 3.4 | -0.8 | -3.7 | 0.8 | n/a | 6.1 | 6.6 | 2.1 |
| 2560 | 4.0 | 6.1 | n/a | 1.2 | 4.8 | 0.9 | -0.1 | -0.8 | 2.2 | n/a | 12.6 | 7.5 | 4.4 |
| 3225 | 6.0 | 8.2 | n/a | 1.8 | 5.5 | -0.2 | 0.1 | -2.3 | 1.8 | n/a | 16.9 | 9.0 | 6.4 |
| 4064 | 4.7 | 8.1 | n/a | -0.4 | 3.4 | -3.6 | -0.8 | -4.9 | -1.0 | n/a | 9.5 | 10.9 | 5.9 |
| 5120 | 5.1 | 9.3 | n/a | -0.7 | 2.9 | -5.5 | 0.0 | -8.7 | -7.0 | n/a | 13.5 | 11.3 | 7.5 |
| 6451 | 5.6 | 11.2 | n/a | -0.4 | 2.0 | -8.2 | -0.6 | -8.8 | -13.4 | n/a | 3.3 | 8.8 | 5.3 |
| 8128 | 1.4 | 6.5 | n/a | -1.9 | -0.5 | -13.4 | -3.5 | -22.3 | -7.4 | n/a | 5.6 | 2.3 | -6.4 |
| 10240 | -0.4 | 2.5 | n/a | -3.0 | -1.6 | -19.3 | -4.2 | -26.3 | -3.8 | n/a | 4.0 | -4.3 | -20.0 |
| 12902 | -0.9 | 1.9 | n/a | -3.3 | -1.9 | -23.2 | 1.0 | -25.9 | -1.4 | n/a | -6.1 | -0.5 | -31.4 |

### Table H. Parallel-path tests (path removed in a copy of the finished session; stem LUFS with and without; estimated path level re stem, incoherent subtraction)

| role | path removed | stem LUFS with | without | drop (LU) | path re stem (dB, est) | section |
|---|---|---|---|---|---|---|
| snare | Caixa Verb | -16.5 | -16.4 | -0.10 | n/a | window |
| snare | Caixa Verb | -15.7 | -15.9 | 0.20 | -13.5 | full 150-170 |
| snare | Caixa Punch | -16.5 | -16.9 | 0.40 | -10.6 | window |
| snare | Caixa Punch | -15.7 | -16.0 | 0.30 | -11.8 | full 150-170 |
| snare | Sala return (bus muted) | -16.5 | -16.5 | -0.00 | n/a | window |
| snare | Sala return (bus muted) | -15.7 | -15.7 | -0.00 | n/a | full 150-170 |
| drums | Bateria Smash | -15.8 | -16.3 | 0.50 | -9.6 | window |
| drums | Bateria Smash | -14.0 | -14.6 | 0.60 | -8.9 | full 150-170 |
| drums | Sala return (bus muted) | -15.8 | -15.8 | -0.00 | n/a | window |
| drums | Sala return (bus muted) | -14.0 | -14.1 | 0.10 | -16.4 | full 150-170 |
| bass | Baixo Sub | -21.9 | -23.8 | 1.90 | -4.5 | window |
| bass | Baixo Sub | -22.1 | -23.7 | 1.60 | -5.1 | full 150-170 |
| bass | Baixo Grit | -21.9 | -21.4 | -0.50 | n/a | window |
| bass | Baixo Grit | -22.1 | -21.8 | -0.30 | n/a | full 150-170 |
| gbase | Gtr Sub | -15.7 | -16.0 | 0.30 | -11.8 | window |
| gbase | Gtr Sub | -15.4 | -15.6 | 0.20 | -13.5 | full 150-170 |
| gbase | Gtr Punch | -15.7 | -16.7 | 1.00 | -6.9 | window |
| gbase | Gtr Punch | -15.4 | -16.5 | 1.10 | -6.5 | full 150-170 |
| gbase | Gtr Body | -15.7 | -15.8 | 0.10 | -16.4 | window |
| gbase | Gtr Body | -15.4 | -15.5 | 0.10 | -16.4 | full 150-170 |
| gbase | Gtr Presence | -15.7 | -16.1 | 0.40 | -10.6 | window |
| gbase | Gtr Presence | -15.4 | -15.9 | 0.50 | -9.6 | full 150-170 |
| gbase | Sala return (bus muted) | -15.7 | -15.7 | -0.00 | n/a | window |
| gbase | Sala return (bus muted) | -15.4 | -15.4 | -0.00 | n/a | full 150-170 |
| riffs | Sala return (bus muted) | -13.1 | -13.3 | 0.20 | -13.5 | window |
| riffs | Sala return (bus muted) | -12.5 | -12.6 | 0.10 | -16.4 | full 150-170 |
| solo | Sala return (bus muted) | -14.2 | -14.2 | -0.00 | n/a | window |
| vlead | Voz Smash | -12.3 | -15.4 | 3.10 | -2.9 | window |
| vlead | Voz Smash | -12.3 | -15.4 | 3.10 | -2.9 | full 150-170 |
| vlead | Sala return (bus muted) | -12.3 | -12.6 | 0.30 | -11.8 | window |
| vlead | Sala return (bus muted) | -12.3 | -12.6 | 0.30 | -11.8 | full 150-170 |
| vback | Voz Smash | -28.4 | -34.0 | 5.60 | -1.4 | window |
| vback | Voz Smash | -28.4 | -34.0 | 5.60 | -1.4 | full 150-170 |
| vback | Sala return (bus muted) | -28.4 | -28.5 | 0.10 | -16.4 | window |
| vback | Sala return (bus muted) | -28.4 | -28.5 | 0.10 | -16.4 | full 150-170 |
| keys | Sala return (bus muted) | -14.5 | -14.4 | -0.10 | n/a | window |

### Table I. Extra windows (Main active). verse = 30-75 s music time (vocals, keys, solo, drums present); toms = 5-75 s (the only part with real tom hits)

| role | window | raw LUFS | finished LUFS | crest400 raw->fin | LRA raw->fin | corr raw->fin | sub 20-60 | bass 60-150 | lowmid 150-400 | mid 0.4-2k | pres 2-6k | air 6-16k |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| vlead | @verse | -11.1 | -12.3 | 11.4 -> 11.1 | 13.6 -> 11.8 | 1.00 -> 0.93 | -4.7 | -16.4 | 1.1 | -1.9 | 8.4 | 6.6 |
| vback | @verse | -17.6 | -25.8 | 12.2 -> 13.1 | 17.5 -> 16.9 | 0.93 -> 0.98 | -0.6 | -4.5 | -0.4 | -1.7 | 7.9 | 6.2 |
| keys | @verse | -15.2 | -21.3 | 11.1 -> 12.3 | 12.1 -> 9.4 | 1.00 -> 0.99 | -37.8 | -22.6 | 8.1 | 5.4 | 8.9 | 5.0 |
| solo | @verse | -26.5 | -25.9 | 14.6 -> 13.7 | 23.7 -> 16.8 | 1.00 -> 0.94 | -8.6 | 1.5 | 3.1 | -1.5 | 2.9 | -15.1 |
| drums | @verse | -12.8 | -16.7 | 16.8 -> 13.8 | 2.2 -> 2.8 | 0.88 -> 0.90 | -1.9 | -1.4 | 5.2 | -0.7 | 3.7 | -0.4 |
| toms | @toms | -27.3 | -28.5 | 12.6 -> 16.9 | 11.5 -> 5.0 | 0.45 -> 0.34 | -8.1 | 0.5 | -0.8 | 1.5 | -5.3 | -7.4 |

## 5. What each number depends on

- Depends on the Main chain being nonlinear (compressor, clip at -10.2, limiter with +7.5 dB input, tape, EQs): every "Main active" number, i.e. Table A column 5, the second figure in Table B, Tables C, E, F, G, H, I, the JSON `main` and `tone_main_*`. A stem alone through the chain is not what that role does inside the full mix: the clip/limiter engage on the full mix and not on a quiet stem, so Main-active stem levels read 0-2 LU higher or lower than the linear ones (riffs -4.0 linear vs -3.1; snare -5.1 vs -6.5; bass -11.1 vs -11.9; keys -3.2 vs -4.5). Table D and the `nomain` fields remove the Main chain (strips and buses only): use them for what the role's own processing did, Table C for the whole finished sound. Where C and D differ strongly (riffs sub +5.6 vs -2.1; solo sub +1.8 vs -34.5), the Main chain is what put energy there; with a near-empty raw band, treat as unreliable.
- Estimated, not measured: toms level re mix; every "path re stem" figure and the per-band path spectra (energy subtraction of two renders, assumes the path is incoherent with the dry stem; a negative difference, e.g. Baixo Grit LUFS, means it is not valid); the Sala return shares (0.1 LU resolution, so values under 0.2 LU are noise); the sections of the vocal stems (only S3 has singing in the window); `full_minus_rest_dLUFS` is measured but at 0.1 LU.
- Measured on this machine only with the fake audio backend (offline renders), engine and plug-ins as installed in /usr/bin on 2026-12-20; the renders ran while other builds were using the host, which affects only speed.

## 6. Could not measure / not done

- The brief's windows (100-130, 150-190 s) were cut to 115-130 and 150-170 s, and the whole-song integrated values were not rendered; the window start is cold. Verse-section behaviour exists only for vocals, keys, solo and drums (30-75 s, raw and finished, no full mix, so no level re mix).
- Toms: no joint window with hits and the full mix; guitar clean: finished only; Guit Corpo/Guit Presenca sends, the Baixo bus EQ and the Sala return for snare/gbase/solo/keys (below noise) were not isolated; Caixa Estalo is muted in the session, so unmeasured; no per-track split inside a role; no comparison with the reference spectra (`plot/spec.json` was not used, the brief allowed it).
- The "level in the full mix by muting the role" was done as `source=tracks` of all other tracks (solo copy), not as a mute in the document; equivalent for routing, but the Sala/Smash buses then carry only the others' sends.
- Nothing was listened to. Whether the numbers sound right, in particular the +10..+14 dB riff low-mids, the bass +22 dB at 40 Hz and the vocal +15 dB at 3 kHz (large because the raw tracks are quiet there), was not judged.

## 7. Engine observations worth a bug check (measured, cause unknown)

- A session file whose strip filters were all switched `on=false` (tracks 4-7 lp, 33 hp, edited in the JSON only) loaded without error and every `mix.bounce` returned a silent file (peak 0.0); keeping `on=true` and moving the corner freq (hp 80 -> 20 Hz) restored audio. Verified with bisection copies (t1..t5, one at a time: bypass-only, sends/automation-only, gain/pan-only all fine).
- The first bounce after loading a session with plug-ins was nearly silent (peak 0.0019) and the same bounce repeated gave 0.237 (peak): a short warm-up bounce is needed before measuring. All runs here did one.
- `sonora-ui --open <scratch>.sonora` is "refused" on the headless engine, which loaded the folder session by itself.

## 8. Commands

`python3 -B mk.py; python3 -B mk2.py` (session variants), `python3 -B run.py <session> <roles>` (boot, warm-up, bounce each, analyse in a separate process), `run2.py` with `WIN=a:b WINTAG=@x` for extra windows, `rep2.py` (derived JSON), `rep3.py` (tables); all under `/tmp/claude-1000/s/750174306856/scratchpad/roles/`. 48 renders in the window plus 12 extra; everything deleted afterwards; processes stopped by pid. Output file counts: raw 13 renders, main 14 + 12 rest, nomain 14, v1 5, v2 3, v3 2, v4 1, nosala 8, extras 12.
