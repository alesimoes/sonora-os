# Modern master spectral targets for the Finisher profiles

Date: 2026-12-06. Question (owner): the Finisher's master targets are Pestana-style
averages of 1950-2010 recordings and read too dark for modern masters (audit:
Balanced cuts about 1.8 dB at 8 kHz on a -1.5 dB/oct source). What do published
numbers and a freely licensed corpus say, and what should the six targets be?

Code and data: `plugins/native/finisher/data/profiles_master.json`,
`plugins/native/finisher/tools/gen_master_profiles.py`, band grid
`plugins/native/tonaltrim/src/bands.cpp`. Provenance rule: ADR-0011 section 4.6
(training/reference data only if owned or under a licence that allows the use;
"unclear" means excluded). Supporting files in
`brain/research/modern-master-spectral-targets/`: `manifest.tsv` (the 102 tracks:
URL, licence, artist), and the scripts `dl_pass1.py`, `dl_pass2.py`, `ltas.py`, `agg.py`,
`model.py`, `slopes.py`, `rec.py` (paths point at the session scratchpad; run with `python3 -I`).

## Summary (read this first)

1. Published numbers are thin and old. The only open-access table of slopes is
   Pestana et al. 2013 (772 songs, 1950-2010, only 127 after 2000). The newer
   papers that would answer "modern masters" (Elowsson and Friberg 2017, 12345
   tracks; Tamer 2021, streaming playlists) are paywalled at AES: I read only
   abstracts via search snippets, no numbers. Unverified.
2. The current generator has a method inconsistency worth about 0.5 dB/oct of
   darkness, independent of era. Pestana's "spectral slope" is a regression over
   linearly spaced FFT bins (4096-pt), which puts most points above 3 kHz, where
   spectra steepen. The generator equates it with a regression over log-spaced
   (1/6 octave) points. On the 102 tracks measured here the linear-bin slope is
   darker than the log-spaced one by 0.47 dB/oct on average (std 1.6 across tracks).
3. Measured on a free CC corpus (102 tracks, 6 genre groups, 30 s clips, mean
   -12.6 LUFS), slopes re pink agree with Pestana's genre ordering. The loudest
   tracks are brighter: +0.13 dB/oct per LU louder (95% bootstrap CI +0.05 to
   +0.20), and loud masters carry less 80-700 Hz and more 3.6-16 kHz (about
   -0.3 and +0.25 dB per LU, relative to the band mean). The corpus does not show a
   large brightening: the proposed shifts are +0.5 to +0.65 dB/oct for Balanced,
   Rock, Bright, small for the others. That moves Balanced at 7.7 kHz from -6.7 to
   -5.3 dB (+1.4 dB), about the size of the audit's 1.8 dB cut.
4. Caveat that matters most: CC-licensed music skews independent and quieter than
   chart masters (corpus mean -12.6 LUFS, loudest track -5.0). The loudness
   extrapolation to -9 LUFS is a regression inside the data, not a measurement of
   2020s chart masters. Owner-supplied references would settle it (section 8).

## 1. Published numbers (part A)

Only numbers are quoted; no text or figures copied.

### 1.1 Pestana, Ma, Reiss, Barbosa, Black, AES 135, paper 8960 (2013)

Source: https://joshreiss.github.io/documents/2013/Pestana%20Ma%20Reiss%20-%20AES135.pdf
(author-hosted PDF; AES copyright "all rights reserved"; reading the paper and
citing figures is what we do, redistribution is not). I read the PDF text locally.

- Dataset: 772 songs, "uncompressed", chart-based (Anglo-Saxon bias admitted). Per decade (Table 1): 50s 71, 60s 156, 70s 129, 80s 193,
  90s 96, after 2000 127.
- Method: mono (L+R)/2, 4096-sample window, 44.1 kHz; averaged magnitude spectra by
  a "cumulative distribution" averaging method; slope = regression of the log-log
  data points between 100 Hz and 10 kHz (bins, not octaves).
- Table 2, spectral slope (log-log, magnitude): Pop -0.9433, Rock -0.9793,
  Elect. -0.7461, Hip-hop -0.8141, Jazz -1.2929, Folk -1.1824, Disco -0.8042,
  R&B -1.0336, Soul -1.0303. Spectral centroid in Hz: 868, 858, 845, 662, 785, 603,
  963, 811, 760 in the same order. Pink noise is -0.5 in this unit; the conversion
  to dB/oct re pink is slope x 6.0206 + 3.0103 (this is what the generator uses).
- Conclusion: roughly 5 dB/oct decay (magnitude) between 100 and 4000 Hz, steeper
  above, and a severe low cut around 60 Hz.
- Time trend: only plotted (Fig. 2 and 4); the text says the spectrum "tends to become
  flatter (partly due to compression)" and the presence region slope gets shallower
  with later decades. No per-decade slope numbers are printed. Unverified beyond that.

### 1.2 Elowsson and Friberg, AES 142, paper 9762 (2017)

"Long-term Average Spectrum in Popular Music and its Relation to the Level of the
Percussion". AES e-library id 18638. Abstract (via search snippet; the page and the
DiVA full text were not reachable from this machine, ResearchGate returned 403,
and I did not try to get around that): 12345 tracks; mean LTAS approximated by two
quadratic fits from which a slope is derived; tracks with more percussion have
relatively higher bass and high-frequency LTAS; genre differences in LTAS are
mainly a side effect of percussive prominence. Numbers: not obtained. Unverified.
My inference, not from the paper: if percussion explains the genre differences, six
genre slopes are partly a proxy for percussive content.

### 1.3 Tamer, JAES 69(5), 309-322 (2021)

"Spectral and Dynamic Analyses of Popular Music Playlists: The Concept of Presence
Optimization for Digital Music Streaming Playback". AES e-library id 21036. From the
abstract (search snippet): loudness and LTAS of streaming playlists; compared with
earlier large LTAS studies, an increase in the slope of the presence band was
observed. The direction (steeper or shallower in dB terms) and the numbers are not
in what I could read. Paywalled. Unverified.

### 1.4 "Target Spectrums For Mastering" (DiVA thesis)

https://www.diva-portal.org/smash/get/diva2:1557981/FULLTEXT01.pdf. Per-genre target
spectra from averaged LTAS of commercial masters, with reference to Pestana et al.;
one search excerpt mentions a slope of about 5 dB/oct between 100 Hz and 4 kHz (the
same magnitude unit as Pestana's conclusion). Author, year, sample size and licence:
not obtained (host unreachable from here). Unverified; do not cite numbers from it.

### 1.5 Not found

No open-access paper with per-band LTAS levels of masters by decade after 2010.
Loudness-war sources found are blogs and encyclopedias with conflicting numbers
(for example average -16 LUFS in 1980 to -8 by 2010 in one timeline,
https://scrollchart.com/diagram/loudness-war-timeline/; Wikipedia,
https://en.wikipedia.org/wiki/Loudness_war, says critics date it from the CD era);
not used as evidence here.

## 2. Corpus (part B)

Source: Free Music Archive dataset (FMA), Defferrard, Benzi, Vandergheynst, Bresson,
"FMA: A Dataset for Music Analysis", ISMIR 2017, https://github.com/mdeff/fma.
Metadata `fma_metadata.zip` (https://os.unil.cloud.switch.ch/fma/fma_metadata.zip,
CC-BY 4.0 as I recall from the dataset repository, not re-verified). Audio from `fma_small.zip` and `fma_medium.zip` (same host), fetched one
track at a time with HTTP range requests; these are 30 s MP3 clips taken from the
middle of each track. Every track carries its own licence set by the artist on FMA;
FMA's licence labels are the artists' and are not independently verified.

Selection (`dl_pass1.py`: first pass at 256 kb/s or more; `dl_pass2.py`: second pass at
192 kb/s or more for folk, pop and soul; both read the FMA metadata CSV): licence title must be Attribution, Attribution-ShareAlike,
CC0 or Public Domain, any version; every NonCommercial and NoDerivatives track was
excluded (the task asked for CC0/BY/BY-SA/PD only). Final licence URLs in the
manifest: by/3.0 (20), by/4.0 (44), by-sa/3.0 (18), by-sa/4.0 (17), PD or PD mark
(3). Bit rate at least 256 kb/s where possible, relaxed to at least 192 kb/s for the
small genres; MP3 bit rates in the manifest: 64 at 320, 18 at 256, 5 at 192, rest
variable 198-293. Distinct artists inside a genre group; seeded random pick (seed
20261206). Genre labels are FMA's `genre_top`.

| Group (target profile) | FMA genre_top | n |
|---|---|---|
| rock (Rock) | Rock | 20 |
| electronic (Electronic) | Electronic | 20 |
| folk (Acoustic) | Folk | 18 |
| pop (Balanced) | Pop | 10 |
| soul (Warm) | Soul-RnB, Jazz, Blues, Easy Listening (mixed) | 14 |
| hiphop (Bright) | Hip-Hop | 20 |

Pop (10) and Soul/Jazz/Blues (14) are small because FMA has few eligible tracks
(Pop 36 and Soul-RnB 14 before the distinct-artist filter, at 256 kb/s or more).
Not downloaded, and why: MUSDB18-HQ (its terms are research-use; I did not verify
them here, so excluded under the ADR-0011 rule "unclear means excluded"); Jamendo,
Musopen, Internet Archive netlabels (not needed once FMA covered the groups; open
for a second pass). No commercial, streaming or store audio was used. Audio is not
in the repository: each file was downloaded into its own new directory under the
session scratchpad and read with `python3 -I` and ffmpeg.

## 3. Method

Machine: the dev workstation, Linux, Python 3.14 with numpy 2.5.5, ffmpeg for
decoding and loudness. Not an audio-interface measurement. Scripts: `ltas.py`.

Per track: decode to 44.1 kHz stereo float; mono = (L+R)/2 (as Pestana, and as a
mid-only reference for the master spectral target).
1. Welch periodogram, Hann 8192, 50% overlap, arithmetic mean of power over the 30 s.
2. The Finisher's band grid: 24 centres equally spaced on the ERB-number scale
   from 30 Hz to 16 kHz (`erb = 21.4 log10(1 + 0.00437 f)`), triangular weights on
   the ERB distance to the centre, one grid step wide on each side. Band level =
   weighted mean periodogram over the band's bins divided by the same weighted mean
   of a pink density 1/max(f, 10 Hz): dB re pink. Check: synthetic pink noise gives
   a flat 12.1 dB in every band (bands 1-23) and slope 0.00; its Pestana-style log-log
   slope is -0.502 (expected -0.5). The window-leakage kernel of `bands.cpp`
   (`pink_bin`) was not reproduced; with 8192 points the lowest band (30 Hz, under
   6 bins) is the only one affected, and band 0 is outside most profiles' range.
3. Shape = band dB minus its mean over bands 1-23 (40 Hz up to 16 kHz): the way
   `gen_master_profiles.py` and the profile matcher normalise (mean removed over the
   profile's `band_hz`). The generator's script was not run on the corpus: it goes
   from slope to points, not from audio to points; its `shape()` normalisation was
   reused.
4. Slope re pink = regression of band dB against log2(f) over bands with centres in
   100 Hz-10 kHz (ERB-centre regression; 1/6-octave regression and Pestana-style
   linear-bin regression also recorded, see section 5).
5. Loudness: ffmpeg `ebur128` integrated LUFS of the 30 s clip.
6. Group statistics: mean and standard deviation (n-1) across tracks of the shape in
   dB. Standard error of a band mean is std/sqrt(n): about 1 dB in the middle for
   n = 20, 1.3 dB for n = 10-14.

Stereo side/mid was computed but is not reported: many clips are mono (side
-60 dB or lower) and the stereo statistic cannot be separated from that here.

## 4. Results

### 4.1 Slopes

| Group | n | slope re pink dB/oct (ERB-centre regression): mean, std, median | Pestana-style log-log mean, std | LUFS mean, std |
|---|---|---|---|---|
| rock | 20 | -2.66, 1.54, -2.14 | -1.021, 0.402 | -11.8, 4.3 |
| electronic | 20 | -3.16, 2.65, -2.34 | -1.062, 0.580 | -11.8, 4.1 |
| folk | 18 | -4.49, 1.89, -4.01 | -1.327, 0.334 | -15.3, 3.9 |
| pop | 10 | -2.48, 0.79, -2.51 | -0.971, 0.183 | -12.7, 5.2 |
| soul/jazz/blues | 14 | -4.17, 3.35, -3.96 | -1.173, 0.773 | -12.7, 4.9 |
| hiphop | 20 | -1.59, 0.96, -1.59 | -0.743, 0.200 | -11.5, 4.0 |
| all | 102 | -3.06, 2.25, -2.45 | -1.044, 0.485 | -12.6, 4.4 |
| loudest: LUFS >= -11 | 45 | -2.16, 1.55, -1.97 | -0.868, 0.312 | -8.6, 1.7 |
| quieter: LUFS < -11 | 57 | -3.78, 2.46, -3.29 | -1.184, 0.550 | -15.7, 3.3 |

Against the published table (Pestana, same log-log unit): pop corpus -0.97 vs
published -0.94; rock -1.02 vs -0.98; electronic -1.06 vs -0.75 (FMA Electronic is
heavy in ambient and experimental material; its median is -2.34 dB/oct); folk
-1.33 vs -1.18; soul/jazz/blues -1.17 vs soul -1.03 and jazz -1.29; hip-hop -0.74 vs
-0.81. The genre ordering matches (hip-hop and electronic/disco brightest, folk and
jazz darkest); every group is within 0.15 of the published value except electronic
(0.3 darker).
The agreement says the measurement is sound; it does not say the corpus is modern.

Per-track spread is wide: 10/25/50/75/90 percentiles of slope (dB/oct re pink)
for all tracks: -5.8, -3.9, -2.5, -1.6, -0.9; hip-hop -2.7, -2.1, -1.6, -0.9, -0.5;
rock -3.9, -3.2, -2.1, -1.9, -1.3; pop -3.2, -3.0, -2.5, -2.2, -1.4.

### 4.2 Per-band mean and spread

Shape in dB re pink, mean removed over 40-16000 Hz; each cell is mean / std across
tracks. The top two bands (11.1 and 13.3 kHz up to 16 kHz) include MP3 encoder
low-pass effects (not separately measured); treat the top band with care.

| band | Hz | rock | electronic | folk | pop | soul | hiphop | all |
|---|---|---|---|---|---|---|---|---|
| 0 | 30 | -1.0 / 5.9 | +6.9 / 10.4 | -8.4 / 11.9 | -0.6 / 5.3 | +5.2 / 8.3 | +3.1 / 6.9 | +0.9 / 9.9 |
| 1 | 81 | +8.6 / 5.0 | +13.8 / 8.8 | +6.5 / 7.7 | +9.2 / 4.2 | +13.6 / 7.8 | +9.4 / 4.7 | +10.1 / 7.1 |
| 2 | 142 | +8.7 / 4.4 | +10.9 / 8.3 | +11.0 / 5.7 | +9.0 / 2.4 | +11.8 / 7.7 | +6.9 / 3.8 | +9.6 / 6.0 |
| 3 | 215 | +8.1 / 4.0 | +8.9 / 7.9 | +13.9 / 5.7 | +7.6 / 2.0 | +11.3 / 8.1 | +5.6 / 3.5 | +9.2 / 6.3 |
| 4 | 303 | +6.9 / 4.4 | +7.6 / 7.7 | +13.1 / 4.9 | +6.4 / 3.4 | +10.7 / 7.6 | +4.3 / 2.9 | +8.1 / 6.1 |
| 5 | 408 | +6.3 / 4.3 | +7.0 / 6.7 | +12.6 / 5.1 | +6.5 / 3.2 | +11.1 / 9.4 | +4.6 / 3.1 | +7.9 / 6.2 |
| 6 | 533 | +5.5 / 4.4 | +6.3 / 5.7 | +11.4 / 4.7 | +5.4 / 3.0 | +10.1 / 8.6 | +4.6 / 3.2 | +7.1 / 5.7 |
| 7 | 683 | +5.4 / 4.5 | +5.6 / 5.3 | +10.4 / 4.7 | +4.7 / 2.6 | +7.5 / 8.0 | +2.9 / 2.3 | +6.0 / 5.3 |
| 8 | 863 | +4.0 / 4.3 | +4.8 / 4.6 | +7.9 / 4.8 | +3.4 / 2.7 | +5.8 / 7.8 | +0.7 / 1.8 | +4.4 / 5.1 |
| 9 | 1078 | +3.3 / 4.7 | +3.5 / 4.0 | +5.5 / 3.8 | +2.4 / 2.4 | +5.0 / 8.2 | +0.4 / 2.1 | +3.3 / 4.8 |
| 10 | 1336 | +3.3 / 4.2 | +2.1 / 3.2 | +4.0 / 3.9 | +2.1 / 2.5 | +3.2 / 7.3 | +0.2 / 1.6 | +2.5 / 4.1 |
| 11 | 1644 | +2.7 / 3.1 | +1.3 / 3.0 | +2.8 / 3.0 | +1.1 / 2.6 | +1.2 / 6.4 | +0.3 / 1.5 | +1.6 / 3.5 |
| 12 | 2014 | +2.2 / 3.0 | +0.9 / 2.7 | +0.7 / 4.1 | +1.4 / 3.4 | -1.2 / 6.4 | -0.2 / 2.0 | +0.7 / 3.7 |
| 13 | 2456 | +1.4 / 3.1 | -0.5 / 2.7 | +0.6 / 5.5 | +0.8 / 3.5 | -2.2 / 5.4 | -0.5 / 2.9 | -0.1 / 4.0 |
| 14 | 2985 | +0.1 / 3.1 | -2.0 / 2.9 | -1.1 / 3.9 | -0.9 / 2.6 | -4.5 / 6.0 | -0.8 / 2.5 | -1.4 / 3.8 |
| 15 | 3618 | -0.4 / 2.9 | -2.9 / 2.9 | -2.9 / 4.4 | -1.5 / 2.0 | -4.6 / 5.2 | -0.9 / 2.8 | -2.1 / 3.7 |
| 16 | 4377 | -1.8 / 3.4 | -4.1 / 3.0 | -4.0 / 4.9 | -2.5 / 2.0 | -5.0 / 4.5 | -1.4 / 2.9 | -3.1 / 3.8 |
| 17 | 5285 | -3.6 / 3.8 | -5.0 / 4.7 | -5.6 / 5.1 | -2.9 / 2.2 | -7.2 / 6.3 | -1.9 / 2.4 | -4.3 / 4.6 |
| 18 | 6372 | -5.5 / 3.9 | -5.9 / 6.6 | -8.0 / 5.9 | -3.5 / 2.0 | -7.6 / 8.7 | -1.7 / 2.5 | -5.4 / 5.8 |
| 19 | 7673 | -6.9 / 5.0 | -7.1 / 8.0 | -10.9 / 6.3 | -5.3 / 3.5 | -9.0 / 9.9 | -2.0 / 2.3 | -6.8 / 6.8 |
| 20 | 9231 | -8.3 / 5.8 | -8.2 / 8.5 | -12.2 / 6.9 | -7.0 / 3.8 | -9.8 / 13.0 | -3.2 / 2.6 | -8.1 / 7.8 |
| 21 | 11095 | -10.4 / 6.2 | -10.3 / 10.2 | -14.7 / 6.6 | -8.8 / 5.1 | -10.9 / 13.5 | -4.9 / 3.2 | -10.0 / 8.4 |
| 22 | 13328 | -13.0 / 7.2 | -11.9 / 10.2 | -18.4 / 6.8 | -11.7 / 5.0 | -12.9 / 13.0 | -8.1 / 4.1 | -12.6 / 8.6 |
| 23 | 16000 | -16.6 / 8.0 | -14.9 / 12.4 | -22.7 / 7.2 | -16.1 / 6.1 | -16.2 / 12.7 | -14.1 / 6.9 | -16.7 / 9.6 |

### 4.3 Loudness dependence (model)

Within the corpus, per-track slope and per-band shape were regressed on integrated
LUFS with a genre fixed effect (`model.py`; 2000-sample bootstrap over tracks):

- slope re pink: +0.126 dB/oct per LU louder (95% CI +0.05 to +0.20); the Pestana-style
  log-log slope +0.019 per LU (CI 0.00 to +0.04).
- Louder masters have less low-mid and more top: per-band coefficients (dB per LU
  louder, mean-removed shapes) are about -0.25 to -0.41 for bands 0-6 (30-533 Hz),
  near zero for 683-2985 Hz, +0.16 to +0.31 above 3.6 kHz (last column below).
- Genre-by-genre values extrapolated to -9 LUFS (the table below, the same
  regression evaluated at -9): slope re pink rock -2.31, electronic -2.81, folk -3.70,
  pop -2.02, soul -3.70, hip-hop -1.28 dB/oct; bootstrap 95% half-widths 0.7, 1.1, 0.8,
  0.6, 1.7, 0.5. Directly measured on the loudest half of each group: rock (n=10,
  -8.6 LUFS) -2.28; electronic (10, -9.1) -2.51; folk (9, -12.5) -4.09; pop (5, -8.6)
  -2.15; soul (7, -8.9) -2.59; hip-hop (10, -8.5) -1.55.
- Confounding: loudness correlates with production style and, possibly, with the
  FMA uploaders' mastering habits. This is an association inside 102 clips, not a
  causal effect. The -9 LUFS value is my assumption for "modern master"; no
  peer-reviewed source for the level was found (the only figures found are
  blog or encyclopedia numbers, about -8 LUFS by 2010, see 1.5).

Predicted shape at -9 LUFS (dB re pink, mean removed over 40-16000 Hz) and the
loudness coefficient:

| band | Hz | rock | electronic | folk | pop | soul | hiphop | coef dB/LU |
|---|---|---|---|---|---|---|---|---|
| 0 | 30 | -1.7 | +6.2 | -9.9 | -1.5 | +4.3 | +2.4 | -0.25 |
| 1 | 81 | +7.6 | +12.8 | +4.3 | +7.9 | +12.3 | +8.6 | -0.35 |
| 2 | 142 | +7.5 | +9.8 | +8.5 | +7.5 | +10.3 | +5.9 | -0.41 |
| 3 | 215 | +7.1 | +7.9 | +11.6 | +6.2 | +9.9 | +4.7 | -0.37 |
| 4 | 303 | +6.0 | +6.7 | +11.2 | +5.3 | +9.5 | +3.6 | -0.30 |
| 5 | 408 | +5.4 | +6.0 | +10.4 | +5.3 | +9.8 | +3.7 | -0.35 |
| 6 | 533 | +4.8 | +5.5 | +9.8 | +4.5 | +9.1 | +4.0 | -0.26 |
| 7 | 683 | +4.7 | +5.0 | +9.0 | +3.9 | +6.6 | +2.4 | -0.22 |
| 8 | 863 | +3.7 | +4.5 | +7.3 | +3.1 | +5.4 | +0.4 | -0.10 |
| 9 | 1078 | +3.3 | +3.5 | +5.5 | +2.4 | +5.0 | +0.4 | +0.00 |
| 10 | 1336 | +3.4 | +2.2 | +4.2 | +2.2 | +3.3 | +0.3 | +0.03 |
| 11 | 1644 | +2.7 | +1.4 | +3.0 | +1.2 | +1.3 | +0.3 | +0.02 |
| 12 | 2014 | +2.3 | +1.1 | +1.0 | +1.6 | -1.0 | -0.1 | +0.04 |
| 13 | 2456 | +1.6 | -0.4 | +0.8 | +0.9 | -2.1 | -0.4 | +0.04 |
| 14 | 2985 | +0.2 | -1.8 | -0.9 | -0.7 | -4.3 | -0.7 | +0.04 |
| 15 | 3618 | +0.1 | -2.4 | -1.9 | -0.9 | -4.0 | -0.5 | +0.16 |
| 16 | 4377 | -1.2 | -3.5 | -2.6 | -1.7 | -4.2 | -0.9 | +0.22 |
| 17 | 5285 | -2.9 | -4.4 | -4.2 | -2.0 | -6.3 | -1.3 | +0.23 |
| 18 | 6372 | -4.8 | -5.2 | -6.5 | -2.6 | -6.7 | -1.1 | +0.25 |
| 19 | 7673 | -6.2 | -6.3 | -9.3 | -4.4 | -8.0 | -1.4 | +0.26 |
| 20 | 9231 | -7.6 | -7.5 | -10.6 | -6.1 | -8.8 | -2.6 | +0.25 |
| 21 | 11095 | -9.6 | -9.5 | -12.7 | -7.7 | -9.8 | -4.2 | +0.31 |
| 22 | 13328 | -12.2 | -11.1 | -16.6 | -10.6 | -11.9 | -7.4 | +0.29 |
| 23 | 16000 | -16.0 | -14.3 | -21.3 | -15.3 | -15.3 | -13.5 | +0.22 |

## 5. Comparison with the current targets

Current targets, evaluated on the same 24-band grid and the same regression
(ERB centres, 100 Hz-10 kHz): balanced -2.77, warm -3.30, bright -1.94, acoustic
-4.22, electronic -1.59, rock -3.00 dB/oct re pink. By the generator's own 1/6-octave
method they are -2.66, -3.19, -1.83, -4.11, -1.48, -2.88 (the published values).

Corpus mean shape minus target shape, rms and max over the profile's range
(both mean-removed): rock 1.33 / 3.73 dB; electronic 3.73 / 7.19 (the corpus is darker
and has more bass); folk vs acoustic 3.00 / 8.62 (the corpus has -8.6 dB at 81 Hz and +3 to +4 dB at
300-700 Hz); pop vs balanced 1.10 / 3.88; soul vs warm 2.03 / 3.97
(corpus warmer at 300-400 Hz by 4 dB, darker by 2 to 3 dB between 1.6 and 4.4 kHz); hip-hop vs
bright 1.72 / 4.54. At 16 kHz every group is 2 to 7 dB below its target; that band is the band most affected by MP3 low-pass, by the 22.05 kHz
Nyquist (no energy above) and by real source roll-off, and the corpus cannot
separate them. Low-confidence: do not change the 8-16 kHz contour shape on this
evidence; only the slope.

Method bias (section "Summary" 2): over the 102 tracks, mean slope re pink is -2.81
by 1/6-octave log regression, -3.06 by ERB-centre regression, -3.28 by Pestana-style
linear bins (loud subset: -2.07, -2.16, -2.21). So taking a published linear-bin slope
as a log-spaced slope makes the target darker by about 0.5 dB/oct for the full
corpus and by 0.15 for the loud subset (the bias depends on how much the spectrum
steepens above 4 kHz, which is larger on dark material). The sign is robust on this
data; its size depends on the corpus.

## 6. Recommended targets

Rule used: the slope of each profile is moved toward the corpus value at -9 LUFS
(converted to the generator's 1/6-octave regression: +0.25 dB/oct over the ERB-centre
number), shrunk 70/30 toward the current value; where the corpus is not
representative for the profile (electronic, warm, acoustic) the value is a judgement
and flagged. Only slope changes; the contour shape, the low-end points and `side`,
`tonal`, `air_max_db` and `dynamics` stay as they are, because the corpus does
not constrain them. Points above 100 Hz move by delta x log2(f/100); points under
100 Hz are unchanged.

| Profile | slope now (1/6-oct, re pink, dB/oct) | proposed | change | evidence | confidence |
|---|---|---|---|---|---|
| Balanced | -2.66 | -2.00 | +0.66 | pop at -9 LUFS -2.02 (+0.25), n=10, +-0.6; loud half -2.15; Pestana -2.67 includes the 0.5 dB/oct method bias | medium |
| Rock | -2.88 | -2.40 | +0.48 | rock at -9 LUFS -2.31, n=20, +-0.7 | medium |
| Bright | -1.83 | -1.30 | +0.53 | hip-hop at -9 LUFS -1.28 (n=20, +-0.5); Disco (Pestana) not re-measured | medium |
| Acoustic | -4.11 | -3.90 | +0.21 | folk at -9 -3.70 (+-0.8) but folk clips are 6 LU quieter than the rest, and loudness extrapolation to acoustic material is not justified; measured -4.49 at -15.3 LUFS | low-medium |
| Warm | -3.19 | -3.20 | 0 | soul/jazz/blues -3.70 +-1.7 (n=14, std 3.4): too wide to move it | low |
| Electronic | -1.48 | -1.60 | -0.12 | corpus says -2.4 to -2.8 (n=20, median -2.34) but FMA Electronic is mostly ambient/experimental; kept near Pestana so it stays distinct from Bright and Balanced | low |

Proposed `spectrum` points (hz grid unchanged; db re 100 Hz):

| id | points |
|---|---|
| balanced | [-14.0, -5.0, -1.0, 0.0, -2.3, -5.8, -7.5, -9.3, -13.8, -18.3] |
| warm | [-12.0, -4.0, -1.0, 0.0, -3.9, -9.7, -12.7, -15.7, -21.4, -27.2] |
| bright | [-14.0, -5.0, -1.0, 0.0, -1.4, -3.4, -4.5, -5.6, -9.3, -13.2] |
| acoustic | [-12.0, -7.0, -2.0, 0.0, -4.8, -12.1, -15.7, -19.4, -25.8, -32.3] |
| electronic | [-6.0, -2.0, 0.5, 0.0, -1.8, -4.5, -5.8, -7.1, -11.2, -15.4] |
| rock | [-14.0, -5.0, -1.0, 0.0, -2.9, -7.1, -9.2, -11.4, -16.3, -21.3] |

(The existing grids are 40/60/80/100/250/1000/2000/4000/8000/16000 Hz, except
acoustic 50/... and electronic 30/40/60/100/....) Effect: Balanced at 7.7 kHz moves
from -6.7 to -5.3 dB in the mean-removed shape, a +1.4 dB change of what the
Finisher pushes toward on a given source. The numbers were computed with `rec.py`
from the file's current points, with the generator's convention; the generator's
`BELOW`/`ABOVE` offsets are not re-derived. If adopted, change the
generator to take a slope per profile (log-spaced definition) rather than a Pestana
Table 2 value, record the corpus and this note as source, and say the low end and
side are still "ours".

### 6.1 Proposed regression threshold for "profiles differ"

There is no such test on main yet (grep of `plugins/native/finisher/tests`). Measure
distinctness as the pairwise difference between mean-removed target shapes on the
24-band grid, over the intersection of the two profiles' `band_hz` (the metric of the
audit script):

| | current | proposed |
|---|---|---|
| smallest pair rms | 0.47 dB (balanced-rock) | 0.75 dB (bright-electronic) |
| smallest pair max | 0.90 dB | 1.51 dB (balanced-electronic) |
| number of pairs with rms < 1.0 dB | 3 (balanced-rock 0.47, warm-rock 0.65, bright-electronic 0.68) | 3 (bright-electronic 0.75, balanced-electronic 0.80, balanced-rock 0.84) |

Proposed test: for every pair, rms >= 0.5 dB and max >= 1.0 dB. Both the current
(0.47 fails) and the proposed sets can be judged against it; the proposed set passes
with 0.25 dB of margin on rms and 0.5 dB on max. Why 0.5 dB: it is about half the
standard error of one corpus band mean (about 1 dB) and roughly 0.3 dB/oct of slope
difference between two profiles (over the 1.8 octave rms spread of band positions), so
the test fails only when two profiles are practically the same target; this is an
engineering choice, not a perceptual threshold, and I did not find a source for a
tonal-balance just-noticeable difference. The test should not assert the absolute
values of the six slopes (the corpus does not pin them within less than 0.5-1 dB/oct).
I would not assert an order of slopes: the current set has Electronic brighter than
Bright (-1.48 vs -1.83), the proposal reverses it (-1.60 vs -1.30), and the corpus
cannot decide it.

## 7. Representativeness

- FMA is a free-music archive: independent artists, netlabels, radio-session uploads.
  Mean -12.6 LUFS, a long tail of quiet tracks (min -23.6), loudest -5.0. Chart
  masters of 2010-2025 are, by non-peer-reviewed sources, around -6 to -10 LUFS
  (unverified); only 45 of 102 clips here are at -11 LUFS or louder.
- Few clips come from major-label mastering chains; the genre labels are
  uploader-applied; the 30 s clip is from the middle of the track (a chorus or a
  breakdown) so it is not an integrated whole-track LTAS; MP3 encoding (192-320
  kb/s) cuts the top band and loses a few dB above 16 kHz.
- Group sizes are small (10 to 20); the standard error of a group mean slope is
  about 0.2-0.9 dB/oct.
- A Finisher user is mixing, not choosing among released masters: the targets are
  "what a finished master tends to sound like", and the owner's taste matters
  as much as the corpus.
- What owner-supplied reference tracks would add: whole tracks in lossless format
  from actual 2015-2025 releases the owner considers right, per genre (20 per genre
  is enough), measured with `ltas.py` at the same band grid, would give targets at
  the loudness and mastering style the owner wants, without the MP3 and 30 s
  limits; the licence question changes (analysis of statistics, no audio shipped
  or redistributed; ADR-0011 4.6 is about models and shipped data, and only the
  derived numbers would go in the repository, but the owner should confirm this
  reading of the rule).

## 8. Unverified and open

- Elowsson and Friberg 2017 and Tamer 2021 numbers: abstracts only; both paywalled.
  The DiVA thesis: not fetched (host unreachable here). Ask the owner whether
  there is AES access, or try from another network.
- The loudness of "modern" (-9 LUFS here): assumption.
- The 8-16 kHz contour, side-channel targets, and low-end points (below 100 Hz):
  not constrained by this corpus; the low end is shown in the table but 30-60 Hz is
  rolled off differently by FMA clips (MP3 and mono sources).
- Whether the audit's 1.8 dB cut at 8 kHz is the slope alone: not re-run against the
  Finisher itself; I did not build or run the plugin.
- Window leakage of `bands.cpp` not reproduced; only matters for band 0.
- MUSDB18-HQ, Jamendo, Musopen, Internet Archive netlabels: not used (time, and
  MUSDB18 terms unverified).
- Bootstrap intervals assume tracks are independent; several FMA tracks come from the
  same label compilations.
