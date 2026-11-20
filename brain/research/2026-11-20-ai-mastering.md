# 2026-11-20 AI mastering (ai.master) - desk research

Short note for `planning/plans/ai.master.md` (ADR-0318 reserved). Verified =
read on a primary or vendor page today; assumed = secondary source or our
own engineering judgement, to be measured.

## Verified

- Spotify's artist help page asks for a master at **-14 LUFS integrated**
  and, for masters louder than that, a true peak **below -2 dBTP** (an older
  copy of the page said -1 dBTP). Source: support.spotify.com, "Loudness
  normalization".
- On main: the mastering console (ADR-0046) = EQ, compressor, saturator
  (eco), M/S width, gain, true-peak limiter, BS.1770 meter; the rule pass
  `sonora-analyze mastering` measures integrated/short-term LUFS, LRA, true
  peak, crest, PLR, correlation, side/mid and a 10-band octave spectrum
  against a target curve (Pestana/Reiss/Barbosa AES 135, 2013; Katz).
- On main: bounce normalise is one gain to a LUFS target capped at -1 dBFS
  sample peak (`contracts/api/include/sonora/api/bounce.h`); the Bounce
  window opens with Normalise on at **-12 LUFS** (owner choice).
- On main: Master and aux insert chains exist (`insert_strips.h`,
  `StripKind::Master`); the imager has three width bands (low/mid/high
  with two crossovers), so "mono bass" is a parameter, not a new DSP.

## Assumed (secondary sources, not read at the primary)

- Apple Music Sound Check about -16 LUFS; YouTube about -14 LUFS (blog
  tables, 2026). AES TD1008 music about -16 LUFS, -1 dBTP (secondary; the
  primary document was not retrieved). EBU R128 broadcast -23 LUFS, -1 dBTP
  is long-standing and treated as known.
- Services that normalise only turn loud masters down; a -12 LUFS master
  on a -14 service loses 2 dB of level and keeps the dynamics it paid.

## Unmeasured (hand to researcher)

1. Whether a CMA-ES search over ~20 parameters of eq+multiband+imager+console
   converges within 300 renders of a 30 s excerpt in under 60 s on the dev
   host (Release). Measure: `sonora-analyze master --quick` on the §7
   synthetic mixes, wall time and evaluations to tolerance.
2. Whether the 1/3-octave target curve tolerance (+-1.5 dB in 125 Hz-8 kHz)
   agrees with the owner's ear on real mixes (FINAL-ACCEPTANCE ABX).
3. Whether the excerpt result (default 30 s loudest section) predicts
   whole-song integrated LUFS within 0.5 LU; measured on 10 own mixes.
4. True-peak overs after lossy encoding at -1 vs -2 dBTP (needs an encoder
   in the image; out of this item, noted).

Sources: [Spotify loudness normalization](https://support.spotify.com/artists/article/loudness-normalization/),
[Production Advice on TD1008](https://productionadvice.co.uk/td1008/),
[LUFS targets per platform 2026 (secondary)](https://www.forasoft.com/learn/audio-for-video/articles-audio/lufs-targets-per-platform-2026).
