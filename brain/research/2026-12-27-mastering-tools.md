# Mastering tools today, our own inventory, and the owner's mix measured (2026-12-27)

Written for plan `planning/plans/native-mastering-v2.md`. Three parts: what
modern mastering tools publicly say they do, what each of our
mastering-related plugins does today, and what the owner's mix measures
against one reference song.

Boundary (ADR-0004, ADR-0011 section 5): everything about third-party
products below comes from their public pages, manuals and press reviews.
Nothing was decompiled, nulled, fitted or trained on. Product names appear
here as citations only; none goes into a product, preset or parameter name.
What the vendors do not publish (the algorithms) is marked "not published"
and is not guessed.

## 1. What modern mastering tools publicly do

### 1.1 Assistant-style "one button" masters

| Tool | Publicly documented behaviour | Source |
|---|---|---|
| LANDR Mastering Plugin | Listens during playback (the loudest part), reports frequency response, dynamics and stereo width, builds a per-track target "by comparing the track against its reference library", then a chain. Runs locally. Controls: a Master button that re-runs the analysis; three styles (Warm, Balanced, Open); EQ of three gain-only bands (low shelf, broad mid bell near 400 Hz, high shelf); Presence (2.5 to 5 kHz); De-esser (frequency, amount); Stereo Field (Focus to Wide); Compression, Character, Saturation (one knob each); Loudness with LUFS and true-peak meter; Gain Match and Bypass. Review: on a good mix it "mostly applied gain and small EQ changes"; true peaks measured -0.1 dBFS; rock/pop came out around -8 to -9 LUFS short-term. | SOS review, MusicRadar review |
| LANDR engine (online) | "Trained on the adjustments human mastering engineers make"; analyses a whole track or album; reference-track mastering; styles vary in intensity and loudness; volume-matched preview. Processing stages: **not published**. Time-varying or source-aware behaviour: **not published**. | landr.com/tonic |
| iZotope Ozone 11 Master Assistant | Analyses the audio and proposes a visible module chain with tonal balance, width and impact targets; a Vocal Balance slider adds a stem rebalance only when the vocal is off. Everything it sets is an ordinary module the user can open. | SOS review, vendor "what's new" |
| sonible smart:EQ 4 / smart:comp 2 / smart:limit | EQ that analyses the material and equalises toward a profile, with reference-track profiles; a "spectro-dynamic" compressor that also evens how much each frequency region sticks out after compression; a content-aware limiter with loudness and dynamics guidance for publishing. | retailer pages |

What matters for us: the assistant model that reviewers trust is the one
whose result is ordinary, visible settings with gain-matched bypass, which is
already our rule (ADR-0011 section 4.1). The few-knob surface (low, mid,
high, presence, de-ess, width, compression, saturation, loudness) is the
whole LANDR plugin surface; the "surgery" the owner heard is therefore not a
user control, it is what the chain does by itself.

### 1.2 Source-aware and time-aware modules (the "surgery")

| Technique | Publicly documented behaviour | Source |
|---|---|---|
| Stem focus | Any module can be applied to the drums, the vocal or the bass only, in real time, "by digging into the spectral data"; the rest of the mix is untouched. | SOS review of Ozone 11 |
| Stem rebalance | Splits a stereo master into vocals, drums, bass and other, and moves their levels. | same |
| Transient / sustain split | Modules process the attack part and the sustain part separately, also per mid/side; with stem focus, "EQ only a snare's transients". | same |
| Low-end contrast | A low-end module with a boundary region that "adds or removes contrast" in the lows, with a delta (hear what changed) button and transient/sustain modes. | vendor feature page, SOS |
| Multiband micro-dynamics | One control per band that raises or lowers the short-term dynamics of that band, with auto gain so the band's level stays put. | vendor engineering blog (via search summary) |
| Adaptive tonal balance | A module that "dynamically adjusts the tonal balance above 300 Hz", tames resonances and moves the average toward a pink-noise slope, with tilt, attack and release; a second module in "cut" mode does automatic resonance suppression, in "shape" mode adaptive tonal balancing. | SOS review, product pages |
| Dynamic resonance suppression | Detects resonances over the whole range and reduces only those areas; soft and hard modes; attack and release; a delta output; an external side-chain. Works down to 20 Hz. | oeksound soothe2 manual |
| Unmasking EQ | Two main controls: one lifts content that is about to be masked, one pulls down the dominant content doing the masking; a bias between them, a preference for lower or higher frequencies, and a tilt applied outside the main process. The curve moves continuously. The auditory model itself: **not published**. | Soundtheory Gullfoss manual, SOS, MusicTech |
| Side-chained dynamic bands | A multiband dynamics processor with dynamic-phase and linear-phase crossovers; a band can be keyed from a filtered side-chain so it reacts to kick hits only. | Mix tutorial on FabFilter Pro-MB |
| Upward compression in the maximiser | Raises quiet passages inside the loudness stage; a reviewer used about 3 dB on a rock mix "without hurting loudness or transients". | SOS review of Ozone 11 |
| True-peak limiting | Several limiting characters, true-peak limiting with oversampling up to 32x. | FabFilter Pro-L 2 listing and manual |
| Psychoacoustic bass | Generates upper harmonics of the bass fundamental so that small speakers convey the low end (the missing-fundamental effect); warning from 1998: a mix tuned this way for small speakers can sound tubby on full-range ones. | Waves MaxxBass pages, SOS 1998 review |

### 1.3 What this says about the owner's description

"More weight on kick and toms without harming the other frequencies" is what
the published feature set predicts when several of these act together:

1. the lift is applied to the hits (transient/sustain split, or a band keyed
   to the kick), not to the band all the time, so the sustained bass and the
   guitars' low end do not rise with it;
2. the low end is levelled in time (contrast or micro-dynamics per band with
   auto gain), so it reads as constant weight;
3. the loudness stage does not pay for the lift with pumping (split or
   bass-protected detection, clip before limit);
4. harmonics make the weight audible where the fundamental cannot be
   reproduced.

Which of these LANDR actually does is **not published** and we will not try
to find out. We build the four from the open literature:

- transient/sustain and harmonic/percussive split: D. Fitzgerald,
  "Harmonic/Percussive Separation using Median Filtering", DAFx-10, 2010;
  envelope-ratio transient shaping (already in AS Transient);
- onset detection: J. P. Bello et al., "A Tutorial on Onset Detection in
  Music Signals", IEEE TSAP 13(5), 2005 (spectral flux, band-limited);
- dynamic range control: D. Giannoulis, M. Massberg, J. Reiss, "Digital
  Dynamic Range Compressor Design", JAES 60(6), 2012 (already our gain
  computer);
- look-ahead limiting: DAFX 2nd ed. ch. 4 and Reiss and McPherson ch. 6
  (already `common/dsp/limiter.h`); true peak per ITU-R BS.1770-5 Annex 2;
- virtual bass: E. Larsen and R. M. Aarts, "Audio Bandwidth Extension",
  Wiley, 2004; N. Oo and W.-S. Gan, "Harmonic analysis of nonlinear devices
  for virtual bass system", ICASSP 2008;
- masking and unmasking: ISO/IEC 11172-3 psychoacoustic model 1 and
  B. C. J. Moore's ERB scale (already Tonal Trim's 24 ERB bands);
- antiderivative anti-aliasing for the clipper and the harmonic generator:
  J. Parker, V. Zavalishin, E. Le Bivic, DAFx-16 (already `adaa.h`).

Neural stem separation in the real-time path is out: our own research
(`2026-12-16-stem-separation-state-of-the-art.md`) measured about 5 minutes
per minute of audio for per-piece drum stems, and the good models are
non-commercial. Source awareness in the plugin is classical DSP (onset
keying, harmonic/percussive split). A separation-assisted offline analysis
is a later, optional slice behind ADR-0011 section 4.6.

## 2. What each of our mastering-related plugins does today

From the source, the help files and the 2026-12-27 plugin audit
(`planning/reviews/2026-12-27-audit-plugins.md`).

| Plugin | What it does | Limits for this goal |
|---|---|---|
| AS Mastering (`mastering`) | A console of our stages: EQ (low shelf fixed at 100 Hz, two bells at Q 0.7, high shelf at 10 kHz), one wideband compressor, eco saturator, mid/side width, gain, limiter; optional auto-level, a trim of +-12 dB at 0.9 dB/s toward a short-term loudness. Class D. | All static and wideband. The shelf lifts 20-100 Hz all the time, including what the owner asked never to boost (ADR-0356 section 9). Default is the zero-latency mode: an instant sample-peak limiter, no look-ahead, no true peak. `latency` needs a re-activation (audit row 1). No analysis of the song. |
| AS Limiter | Look-ahead limiter, 4x true-peak detection, sliding-minimum gain, a second true-peak guard (8x, 1 ms). Holds its ceiling on a 16x reference. | One band: a louder low end drives the gain of everything. One release time, no clip stage ahead, look-ahead off by default and `true_peak` does nothing at look-ahead 0 (audit row 11). |
| AS Clip | Soft peak clipper, exact below the knee. | Static; no oversampling by default; set by hand. |
| AS Multiband | 3 or 4 downward compressors, minimum- or linear-phase crossover, side-chain high-pass, auto make-up. | Downward only: it can hold a band down, it cannot lift or level one. Crossovers and band count need a re-activation; 12 parameters have no control on the faceplate (audit row 14). No keying to hits. |
| AS Tonal Trim, Adaptive | 24 ERB bands, +-3 dB toward a target on the 3 s average shape; a cuts-only peak corrector; linear-phase FIR per hop; play equals bounce bit for bit. | Its bands are about a third of an octave wide in the lows and it follows a 3 s average: it moves tone, not a kick hit. Not a level tool. Not installed (EXPERIMENTAL). |
| AS Tonal Trim, Match | One fixed 8192-tap linear-phase FIR toward a reference file, at equal loudness. | Static by design: it cannot change how the low end varies in time. |
| AS Finisher (Master) | Target spectrum, side/mid correction, peak hold, ceiling, a Loudness macro (clip plus make-up). | Controls that do nothing (audit row 6); the owner judges it unused. |
| AS Imager, AS Bass Mono, AS Stereo Lock | Width per band; side removed below a frequency; balance and correlation correction per band. | Work as measured. Separate inserts, set by hand. |
| AS Sub | A sine one octave under the detected note. | Adds sub, which the owner does not want on the master; it is a track tool. |
| AS Transient, AS De-esser, AS Saturator (exciter mode) | Attack/sustain shaper (wideband); one sibilance band; waveshaper above a focus frequency. | Wideband or one band; nothing detects cymbal resonances. |
| Master Assistant (`sonora-analyze master`, ADR-0318) | Offline search of static settings of `eq -> multiband -> imager -> mastering` until integrated loudness, true peak and the third-octave long-term balance are in tolerance. | Its metric is the long-term average and it accepts a crest loss of up to 6 dB at -12 LUFS or louder. Section 3 shows the owner's mix already matches the reference on that average, so it finds little to fix. |

### Why today's chain cannot do what the owner heard

1. **Everything we have is static or wideband.** More bass means a shelf or a
   band gain that is on all the time, into a single-band limiter.
2. **The mix arrives with no room.** -8.4 LUFS at -0.3 dBTP: every dB added
   at 60-100 Hz is a dB of limiting on the whole mix. That is the "crushed"
   result.
3. **Nothing knows where the kick is.** No stage separates a hit from the
   sustained bass, so nothing can add weight to one without the other.
4. **Our analysis looks at the wrong thing.** Long-term third-octave balance
   is within about 2 dB of the reference already. The difference is in time
   and in fine structure (section 3), which no tool of ours measures.
5. **The loudness stage is basic.** One band, one release, no clip-then-limit,
   true peak off by default.

## 3. The owner's mix against the reference, measured

- Mix: `uofend-sonora-os -0547 Bounce 00m04s465-03m33s802_02.wav`, 48 kHz, 24
  bit, 209 s.
- Reference: the Psychosocial file in `/mnt/dados/gravacoes/referencias/`, an
  MP3 at 264 kbit/s (lossy: its true peak and its content above 16 kHz are
  the codec's; one song, not a genre average).
- Method: `ffmpeg ebur128` for loudness; numpy for the rest (linear-phase FFT
  band split, Hann STFTs of 1024 to 32768), only the frames within 8 dB of
  the 95th-percentile level. Machine: the dev host, 2026-12-27. Scripts were
  scratch and are described in the plan, section 7, to be rebuilt as a tool.

### 3.1 Loudness and headroom

| | Mix | Reference |
|---|---|---|
| Integrated | -8.4 LUFS | -6.9 LUFS |
| True peak | -0.3 dBTP | +2.3 dBTP (codec overshoot) |
| Sample peak | -1.7 dBFS | +2.3 dBFS |
| Loudness range | 4.5 LU | 3.1 LU |
| Peak to loudness | 8.1 dB | 9.2 dB (inflated by the codec) |
| Sample-peak crest, loud frames | 10.1 dB | 12.6 dB (inflated by the codec) |
| 400 ms level, p95 - p10 | 4.8 dB | 2.9 dB |

The mix is 1.5 LU quieter than the reference and has less crest. It was
already limited or clipped on the way out: 0.3 dB of headroom and 1.4 dB of
inter-sample overshoot. **A master cannot give back the punch a limiter
already removed.** The first thing mastering needs is the bounce before any
master limiter or clip.

### 3.2 Tonal balance: already close

Third-octave long-term level, each file relative to its own total: within
+-1.7 dB of the reference from 50 Hz to 16 kHz except 160-200 Hz (mix 2.1 dB
low), 806 Hz (mix 3.1 dB high), 40 Hz (mix 3.5 dB high) and under 32 Hz (mix
3 to 7 dB low, which is what the owner wants). The 40-100 Hz band holds the
same share of the energy in both: -7.9 dB (mix), -8.1 dB (reference).

So the mix does not lack bass on average. A static EQ has nothing to match.

### 3.3 Low end: the difference is uniformity

| Measure (mono sum) | Mix | Reference |
|---|---|---|
| 60-250 Hz, 1/6-octave long-term levels, standard deviation | 2.3 dB | 1.3 dB |
| same, highest minus lowest band | 9.8 dB | 4.6 dB |
| 30-250 Hz, 2.9 Hz bins against their half-octave mean, std / max / min | 2.5 / +5.0 / -6.3 dB | 1.5 / +3.5 / -3.6 dB |
| 40-100 Hz envelope (20 ms), median minus 5th percentile | 27.4 dB | 10.8 dB |
| 40-100 Hz envelope, 95th percentile minus median | 9.8 dB | 10.9 dB |
| 3 s mean level, p95 - p5: 50 / 63 / 80 / 100 Hz third-octaves | 20.3 / 22.3 / 7.0 / 14.4 dB | 5.1 / 3.6 / 3.8 / 4.6 dB |
| 126 / 159 / 200 / 252 Hz third-octaves | 9.5 / 14.2 / 14.7 / 10.4 dB | 6.3 / 5.7 / 3.3 / 4.8 dB |
| 100-250 Hz over 40-100 Hz | -0.9 dB | +1.3 dB |
| Side minus mid, 40-100 Hz | -17.4 dB | -10.5 dB |

Reading:
- Across frequency the mix has an 85 Hz band 4.7 dB over the 60-250 Hz mean
  and a hole at 151 Hz (-5.1 dB) and 214 Hz (-3.1 dB). The reference stays
  inside +-2.7 dB.
- Over time the mix's low end comes and goes: between hits and between
  sections it falls 27 dB under its median, where the reference falls 11 dB.
  The 3 s averages of the 50 and 63 Hz bands move over 20 dB through the
  song, against 4 to 5 dB.
- The hits themselves stand as far above the median as the reference's (9.8
  against 10.9 dB). The kick is not weak; the floor under it is missing.
- The reference carries 2.2 dB more upper bass (100-250 Hz) relative to its
  fundamental band: that is the part a small speaker can play.

This agrees with the owner's reading: the reference's lows and sub-lows are
uniform, in frequency and in time.

**What is the mix and what is the master.** A 20 dB drift of the 50-63 Hz
band over sections is arrangement and mix (which bass note is played, where
the bass and the kick drop out; see
`2026-12-20-bass-level-in-metal-mixes.md`: the bass has little above
160 Hz). A master leveller can move a band by about +-4 dB before it is heard
as a new instrument. The master can close the frequency unevenness (9.8 dB
toward 6 dB or less), raise the floor under the hits by a few dB, fill
100-250 Hz with harmonics, and report the rest as "fix in the mix" with the
band and the time.

### 3.4 Top end: cymbals, harshness, the phone

| Measure | Mix | Reference |
|---|---|---|
| 2-12 kHz, 1/12-octave levels over their octave mean: std / max | 1.8 / +2.6 dB at 9.2 kHz | 1.2 / +1.9 dB at 2.2 kHz |
| Band crest (99.9th percentile over RMS): 5-10 kHz / 10-16 kHz | 17.9 / 20.3 dB | 15.3 / 16.4 dB |
| Short-time bursts, p95 - p50 (mono): 2-5 / 8-12 / 12-16 kHz | 6.5 / 9.4 / 13.8 dB | 4.0 / 7.9 / 8.6 dB |
| 5-8 kHz against 400 Hz-2 kHz (mono) | -9.2 dB | -7.9 dB |
| 8-12 kHz against 400 Hz-2 kHz (mono) | -10.7 dB | -12.4 dB |
| Mono-sum loss, 2-5 kHz; correlation there | -2.0 dB; 0.23 | -1.6 dB; 0.37 |
| Phone simulation (mono, 4th-order high-pass 400 Hz, low-pass 9 kHz): level left | -3.65 dB | -3.58 dB |
| Phone simulation, share of 4-6 kHz / 9-16 kHz | -11.4 / -18.9 dB | -10.0 / -20.8 dB |

Reading:
- The cymbal range is spikier than the reference by 2.5 to 4 dB of crest and
  by up to 5 dB of burst size, with a narrow peak at 9.2 kHz. On a phone,
  which plays little under 400 Hz and distorts on peaks, that is what
  "screams".
- "No definition": the mix has 1.3 dB less 5-8 kHz (stick and attack) and
  1.7 dB more 8-12 kHz (wash) than the reference, relative to the body; on
  the phone simulation 1.4 dB less at 4-6 kHz and 1.9 dB more above 9 kHz.
- The mono sum costs the mix 0.4 dB more than the reference at 2-5 kHz: the
  guitars are wider there. Small, not the cause.
- On the phone both lose the same 3.6 dB of level, but the reference has more
  100-250 Hz for the phone's lowest octave to hint at.

**What is the recording and what is the master.** A master can hold the
9 kHz peak and the cymbal bursts down dynamically (2 to 4 dB at the moments
they happen), shift a dB from wash to attack, and add low harmonics. It
cannot separate hi-hat from crash or repair an overhead that was recorded
harsh: if the tamer has to work more than about 4 dB for most of the song,
that is a mix job (overhead EQ, de-essing the cymbal bus), and the plugin
says so.

## 4. Comparing the LANDR master when it arrives

It is treated as a reference recording, like the song above. We measure
outputs only and compare descriptive figures. We do not null against it,
estimate its gain over time, fit our settings to it or train on it
(ADR-0004, ADR-0011 section 5).

1. Confirm it is the same programme: length, start offset by
   cross-correlation of the mono envelopes, sample rate. Note the format (a
   lossy file changes true peak and the top octave).
2. Loudness: integrated, short-term maximum, range, true peak, peak to
   loudness.
3. Run every table of section 3 on three files: the bounce, the LANDR
   master, our master; all compared at matched integrated loudness.
4. Long-term curve at 1/3 and 1/6 octave, each relative to its own total, and
   the difference to the bounce.
5. Crest per band (99.9th percentile over RMS) and the two envelope spreads
   (hits over median, median over floor) per band.
6. Low end: the uniformity figures of 3.3, the 100-250 over 40-100 Hz ratio,
   side minus mid under 120 Hz.
7. Width and correlation per band, mono-sum loss per band.
8. Top end and the phone simulation of 3.4.
9. The owner listens to the three at matched loudness, blind if possible, on
   speakers, headphones and the phone.

The figures become targets for our acceptance criteria where the owner
prefers the LANDR master ("at least this uniform, with no more crest loss").
They never become a transfer function to copy.

## Sources

- Sound On Sound, LANDR Mastering Plugin review: https://www.soundonsound.com/reviews/landr-mastering-plugin
- MusicRadar, LANDR Mastering Plugin review: https://www.musicradar.com/reviews/landr-mastering-plugin
- LANDR, the mastering engine page: https://landr.com/tonic
- Sound On Sound, iZotope Ozone 11 Advanced review: https://www.soundonsound.com/reviews/izotope-ozone-11-advanced
- iZotope, why upgrade to Ozone 11: https://www.izotope.com/en/learn/why-upgrade-to-ozone-11.html
- iZotope, Ozone features (read through search summaries only; the page itself returned HTTP 429): https://www.izotope.com/en/products/ozone/features
- iZotope, behind the technology of Ozone 10 (search summary): https://shopify.izotope.com/community/blog/behind-the-technology-of-izotope-ozone-10
- MusicTech, Ozone 11 review: https://musictech.net/reviews/plug-ins/izotope-ozone-11-review/
- oeksound, soothe2 manual: https://oeksound.com/manuals/soothe2/
- Soundtheory, Gullfoss operation manual: https://www.soundtheory.com/static/Gullfoss%20Operation%20Manual.pdf
- Sound On Sound, Soundtheory Gullfoss review: https://www.soundonsound.com/reviews/soundtheory-gullfoss
- MusicTech, Gullfoss review: https://musictech.com/2018/06/soundtheory-gullfoss-review/
- Mix, LANDR Mastering Plug-in real-world review: https://www.mixonline.com/technology/landr-mastering-plug-in-a-mix-real-world-review
- FabFilter Pro-L 2 manual (retailer copy): https://www.fullcompass.com/common/files/33736-FabFilterProL2LimiterManual.pdf
- Waves, bass plugins and sub enhancers compared: https://www.waves.com/bass-plugins-and-sub-enhancers-compared
- Sound On Sound, Waves MaxxBass review (1998): https://www.soundonsound.com/reviews/waves-maxxbass
- sonible bundle, retailer page: https://www.pluginboutique.com/products/11794-smart-essentials-Bundle

## Not verified

- The vendor feature pages for Ozone returned HTTP 429; the module
  descriptions rest on the Sound On Sound review and search summaries.
- The Mix and MusicRadar reviews and the FabFilter manual were read through
  search summaries, not in full.
- The reference is one lossy file. A second reference and a lossless copy
  would firm up every "reference" column.
- The mix figures come from one bounce that already passed a limiter; the
  premaster will measure differently, mostly in crest.
- Nothing here was listened to. These are measurements, not a judgement of
  how either file sounds.
