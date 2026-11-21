# 2026-11-21 Anatomy of a dense rock/metal mix (ambience and "heavy, compact, dense")

Desk research for `planning/plans/ai.mix_space.md` (PR #1137) and the ambience presets
(`ai.presets_agent`). Era/style descriptors only (early-90s grunge, pop-punk, post-grunge,
nu-metal, modern metal, alt-rock); no artist, album, producer, studio or product is named
(ADR-0011). Sources are public mix-engineering articles; text is summarised, not copied.
Products that appear in the sources are replaced by their function.

## How to read this note

- **VERIFIED** = a fetched page says it (URL given). Most of these are ONE engineer's
  account of ONE mix, or a tutorial: they are practice, not a measured law. Read "verified"
  as "the source says so", and the confidence column as how general it is.
- **ASSUMED** = our reading, an inference, or a search snippet whose page I could not open.
- **MEASURED here** = nothing. No audio was run for this note. Every number is a starting
  point for an agent target, to be checked on our own renders (section 9).
- Era caveat: nearly all technique sources describe modern metal (2010s tools). The 90s
  rock sources are mostly loudness statistics, not technique. Era-specific differences
  (section 7) are therefore ASSUMED unless a source says otherwise.

## 1. Where "dense" comes from (the central finding)

VERIFIED (several sources agree): density in heavy guitar mixes is mostly built at
tracking and in the bus, not in a reverb.

- Quad-tracking: two separate performances hard left/right as the main pair, two more
  performances tucked inside (about 70-85 % pan) and lower in level. Copying one take four
  times mostly raises level and adds phasing; the parts must be separate performances,
  ideally with a slightly different tone (pickup, gain, cab/IR midrange).
  https://www.nailthemix.com/quad-tracking-guitars ,
  https://www.soundonsound.com/techniques/making-modern-metal-part-3 (outer pair hard, inner
  pair about 85 % and lower in level), https://www.nailthemix.com/stereo-vs-mono (second
  pair 80-90 %, small EQ dips at different frequencies per side, source suggests the
  2.5-3 kHz area, so the sides do not fight).
- All four go to one stereo guitar bus: high-pass about 100-150 Hz (higher on low tunings),
  room made around 300-500 Hz for snare and vocal, light tape/tube-type saturation, a
  slow-attack/fast-release compressor if any (no ratio given). Quad nailthemix link above.
- One mix-breakdown (modern metal) did not compress the rhythm guitars at all, and used
  a bus high-pass near 85 Hz, a low-pass near 7.5 kHz, broad cuts near 260 Hz and 1.3 kHz,
  and a fast dynamic cut near 131 Hz to tame palm-mute thump. Solos got about 6 dB of
  gain reduction (medium attack, fast release) and were sent to the vocal effects at similar
  levels. https://www.soundonsound.com/techniques/making-modern-metal-part-3
- Distortion fizz: notch narrow peaks from about 8 kHz up on high-gain guitars; clear
  clashes between low-tuned guitars and bass around 80-200 Hz first.
  https://nailthemix.com/loudness-definition
- Confidence: panning/quad structure HIGH (3 sources agree). Exact EQ numbers LOW-MED (one
  or two mixes; tuning dependent).

### 1.1 Amp, cab and mics (positions)

VERIFIED:
- Position is a tone control: dust-cap centre is brightest, toward the cone edge is darker,
  off-axis darkens more; distance adds room. https://www.soundonsound.com/techniques/guitar-amp-recording-audio-files
- Two-mic recipe: both close mics at equal distance (equal distance avoids phase trouble); one
  on the cone centre, one adjacent angled about 55 degrees inward for mid/low weight; a second
  position about 30 cm back aimed at the top edge; a rear mic on an open-back cab needs
  polarity flipped; a distant room mic gives stronger comb filtering than a second close mic.
  https://www.soundonsound.com/techniques/two-mic-guitar-tracking
- Starting point "halfway between centre and edge" is from a search snippet of a retail blog
  (ASSUMED, page not opened).

### 1.2 Mono vs stereo, Haas, widening, mono compatibility

VERIFIED:
- Wide heavy guitars are almost always stereo from two (or four) real takes, not a stereo
  effect on one take. https://www.nailthemix.com/quad-tracking-guitars
- One mix-breakdown kept the main double-tracked pair "fairly wide but not at the extremes"
  to protect mono, put a secondary layer near centre, and added a 25 ms Haas delay on the
  secondary guitars, each delay return panned to the opposite side; secondary layers sit at a
  subtle level. https://www.soundonsound.com/techniques/mix-rescue-mixing-metal-media
- Haas region is 5-35 ms; outside it the delay is heard as an echo; inside it, summing to mono
  causes comb-filter cancellation. Advice: use it on non-essential layers (extra guitar doubles,
  backing vocals, a delay/reverb return that can drop out in mono). Mono-friendlier options:
  LCR panning, early-reflection reverb, chorus-type modulation, real or artificial double
  tracking, M/S width. https://www.soundonsound.com/sound-advice/q-can-haas-delays-be-mono-compatible
- Haas works best with roughly 5-30 ms, used sparingly; check mono often; a correlation meter
  that dips deeply negative flags the problem. https://www.nailthemix.com/stereo-vs-mono
- Widening should be applied to individual tracks or sub-buses, not the master; boosting the
  highs of the Side signal widens without changing pans. https://www.nailthemix.com/panning
- Panning table of one source (elements to percentage): rhythm guitars 100 % L/R, guitar
  layers about 80 %, clean/secondary about 60-80 %, overheads 100 %, room hard L/R, lead vocal
  centre, vocal doubles 10-15 %, harmonies 40-60 %, kick/snare/bass centre, solo centre or
  10-20 % off. https://www.nailthemix.com/panning

### 1.3 Short reverbs, ambience, delays

- VERIFIED: raising reverb level while shortening decay makes a source feel placed without
  flooding the mix; rolling bass off the return reduces mud (can sound cold if overdone); cut
  below about 150 Hz when adding reverb to an already processed mix.
  https://www.soundonsound.com/techniques/reverb-psychoacoustics
- VERIFIED: reverb return high-pass about 200 Hz and low-pass about 10 kHz (12 or 18 dB/oct);
  delay repeats that feed a reverb rolled off below about 300 Hz and above about 1.2 kHz.
  https://www.soundonsound.com/techniques/how-optimise-your-reverb-treatments
- VERIFIED: one rock/metal breakdown used nine sends: three reverbs, five delays, one stereo
  widener; each with its own job. https://www.soundonsound.com/techniques/mix-rescue-mixing-metal-media
- ASSUMED: for rhythm guitars of a dense mix the ambience is small. No source gave a decay or
  wet level for rhythm-guitar reverb; the breakdowns above send solos to the vocal effects and
  leave rhythm parts dry or near dry. Our default must be "dry or very short" until measured.

### 1.4 Harmonizer / pitch shift on guitars: what is real

VERIFIED:
- Pitch-shift doubling is a known shortcut: duplicate the track, detune each copy by a few
  cents (one source: +/-1-5 cents, not above 10; another: about 3-6 cents, one side sharp,
  one flat), often plus a few ms of delay without feedback.
  https://www.soundonsound.com/techniques/how-optimise-your-reverb-treatments (3-6 cents);
  the +/-1-5 cents figure is from a search snippet of a retail blog (ASSUMED).
- Practitioners say it does not reproduce a real second performance (timing, pitch and
  dynamics differ; natural chorus/phasing of two takes). https://www.nailthemix.com/panning
  (real double beats duplicate-and-pan; modulation-based fakes for single tracks) and the search
  snippets of retail/forum pages on doubling (ASSUMED, opinion).
- One mix-breakdown used a "harmonizer-style" stereo widener as a send, next to Haas-style
  delay, on a rock mix. https://www.soundonsound.com/techniques/mix-rescue-mixing-metal-media
- NOT FOUND: any source that sends rhythm guitars to a musical-interval harmonizer
  (third/fifth) as mix ambience. Octave/interval harmony on guitar is a tone/arrangement
  effect chosen by the player, not a standard mixing space tool. Treat as rare (ASSUMED,
  absence of evidence).

## 2. Drums

VERIFIED (one modern-metal breakdown, https://www.soundonsound.com/techniques/making-modern-metal-part-3):
- Drum reverbs: plate-type 10 ms pre-delay, 850 ms decay; room-type 15 ms pre-delay, 1.4 s
  decay with a high shelf (+7.5 dB near 11 kHz) BEFORE the reverb. Sends: snare (samples,
  bottom mic), toms (less floor tom), a touch of kick samples, metalwork, and the parallel
  compressor. (Kick mostly absent, matches our "kick out of big reverb" default.)
- Room mics: a coincident figure-8 pair printed compressed, low-pass at 2 kHz (6 dB/oct) to
  tame cymbals, high-pass at 185 Hz to restore kick punch, panned hard.
- Parallel drum compression: 6:1, 100 ms release, limiter 2 ms attack / 50 ms recovery,
  about 18 dB of gain reduction on the parallel channel, fed from kick group, snare, toms, not
  cymbals. Group bus: 2:1, 10 ms attack, 3-4 dB gain reduction on the master bus compressor.
- Samples: multi-velocity snare hits from spot/overhead/room mics with a library snare behind
  for point; kick single-velocity hits randomised, cut near 400 Hz and boost near 3.8 kHz,
  a library kick behind for density; metalwork high-passed near 550 Hz.
- Other sources: kick layering is subtle, cut the acoustic layer below about 110 Hz when a
  synthetic sub is added, a kick may need "click" in a dense arrangement, keep kick/snare
  layers mono; full replacement is common in the most extreme styles.
  https://www.nailthemix.com/drum-mixing-faqs (via search snippet; page not opened), 
  https://musicradar.com/how-to/how-to-layer-acoustic-and-electronic-kick-drums-for-a-perfect-hybrid-sound
  (snippet), https://www.izotope.com/en/learn/layering-drums-benefits-pitfalls-and-techniques
  (snippet). Align and phase-sum samples against the raw drums first
  (https://www.soundonsound.com/techniques/mixing-metal, snippet).
  Sample replacement/blend is a decision of the owner: keep it a suggestion, never automatic.
- Compression per piece (one drum-compression article): snare close mic about 5:1, fast
  attack, medium release, 4-5 dB GR; kick inside mic slow attack/fast release; kick outside
  mic over 6 dB GR; a mono room "character" mic 8:1 fast/fast pushed into distortion; layered
  light stages (3-4 dB close mics, a bit on the drum bus, a bit on the mix bus).
  https://www.soundonsound.com/techniques/drum-compression . That article gave NO parallel
  blend numbers.
- Drum bus for loudness: slow attack/fast release, 2-4 dB GR, plus heavily compressed parallel
  blend; clip 1-3 dB off the sharpest kick/snare peaks before the master limiter.
  https://nailthemix.com/loudness-definition
- Gated reverb: long loud reverb into a gate; a medium room preset; gate after the reverb
  (or across its returns), instant attack, near-instant release, hold to taste, threshold set
  so the tail end does not flutter; key the gate from the drums, not from the reverb.
  https://www.soundonsound.com/sound-advice/q-how-do-set-gated-reverb . Hold about 0.25 s for a
  gated snare (https://www.soundonsound.com/techniques/how-optimise-your-reverb-treatments)
  or about 0.5 s of passing reverb (https://www.soundonsound.com/techniques/reverb-psychoacoustics).
  Search-snippet figures (pre-delay 20-50 ms, decay 1.8-2.4 s) are ASSUMED. Era: gated
  reverb belongs mainly to 80s pop/rock; for 90s+ rock it is a sound effect, not default
  (ASSUMED, history only partly sourced).
- Kick gate example (rock mix): lookahead 3 ms, attack 3 ms, release 68 ms; room mic high-pass
  40 Hz plus a notch for a pitched resonance clashing with the bass.
  https://www.soundonsound.com/techniques/mix-rescue-mixing-metal-media

## 3. Bass

VERIFIED:
- One modern-metal breakdown split the bass into four paths: DI low band (high-pass 96 Hz,
  low-pass 285 Hz), amp/cab low-mid band (305-900 Hz), DI high band (950 Hz-4.5 kHz) and a
  distortion path keeping only 600 Hz, 900 Hz, 2 kHz; the low band compressed fast before EQ.
  Emphasis on low-mids to avoid masking by the guitars.
  https://www.soundonsound.com/techniques/making-modern-metal-part-3
- Sidechain: a second bass compressor keyed from the kick ducks the bass on each kick hit
  (5:1 soft knee, 4-5 dB for the bass itself) to cut low-end build-up.
  https://www.soundonsound.com/techniques/mix-rescue-mixing-metal-media . Alternatives (dynamic
  EQ band around 60-120 Hz keyed by the kick; duck only the sub) from search snippets
  (ASSUMED) and a warning that narrow-band ducking is pointless if the kick has no energy there.
- Low end mono: keep bass body mono below roughly 100-150 Hz; the 120 Hz M/S low cut figure is
  a snippet (ASSUMED). https://www.nailthemix.com/stereo-vs-mono
- Saturation to bring the bass up on small speakers is standard (the distortion path above);
  no source gave a "drive" number (ASSUMED value: light).

## 4. Vocal

VERIFIED:
- Vocal reverbs of one mix: plate 1.2 s, no pre-delay; room 1.6 s with an eighth-note pre-delay
  (159 ms at about 189 BPM). https://www.soundonsound.com/techniques/making-modern-metal-part-3
- Return filtering: high-pass about 200 Hz, low-pass about 10-12 kHz; damp highs to around
  3 kHz or lower for a sibilant vocal; long decay makes one line's tail pile into the next, high
  reverb level makes the vocal sound distant even with pre-delay. Slapback/short delay on its own
  aux that then feeds the plate is common. https://www.soundonsound.com/techniques/reverb-psychoacoustics ,
  https://www.soundonsound.com/techniques/how-optimise-your-reverb-treatments ; plate decay about
  2-2.5 s and pre-delay 20-100 ms are search-snippet ranges (ASSUMED, wide spread between sources).
- Layers (panning): vocal doubles 10-15 % L/R tucked under the lead; harmonies 40-60 % (stacked
  at about 30 % and 70 %); backing groups at 50 % and 75 %.
  https://www.nailthemix.com/panning
- Send the dry centred vocal to stereo reverb/delay buses: wet adds width without moving the dry.
  https://www.nailthemix.com/stereo-vs-mono
- Ducking the reverb/delay return by the vocal ("clean while singing, bloom between phrases")
  is described as a technique by a search snippet only (ASSUMED); no attack/release numbers
  in the page opened ("by ear").

## 5. Mix bus, loudness, spectrum, width

VERIFIED:
- Master-bus glue: 2:1, 10 ms attack, programme-dependent release, 3-4 dB GR on peaks, left in
  while printing. https://www.soundonsound.com/techniques/making-modern-metal-part-3
- Final stage of modern metal (order): clear arrangement/EQ clashes, tame fizz, drum bus 2-4 dB
  GR, clip 1-3 dB of peaks, then a final limiter raised to the LUFS target until pumping or
  loss of kick impact; true peak about -1 dBTP. Modern metal masters land around -8 to -5 LUFS
  integrated. https://nailthemix.com/loudness-definition . Another page: -10 to -8 is
  "not uncommon" for aggressive genres (snippet). Streaming normalisation targets (Spotify -14,
  Apple -16, others) turn loud masters down; they do not raise quiet ones on all services.
  https://en.wikipedia.org/wiki/Loudness_war
- Trend data: about 4,500 pop/rock tracks 1969-2010; simplified crest factor rises to 1980,
  stable 1980-90, falls sharply 1990-2010 (about 3 dB lower than the early 1980s); RMS about 5 dB
  higher than in the 1970s; loudness range (EBU 3342) did NOT fall; limiting reduces crest,
  not macro-dynamics. https://www.soundonsound.com/sound-advice/dynamic-range-loudness-war ;
  peer-reviewed companion: Deruty and Tardieu, "About dynamic processing in mainstream music",
  JAES 62(1/2), 42-55, 2014 (only abstract-level coverage read; ASSUMED the numbers match).
- Era levels (Wikipedia page, secondary): 1980s rock average about -16.8 dBFS RMS; early-1990s
  CD peaks often about -3 dB; mid-1990s hot rock at about -8 dBFS RMS on many tracks ("rare for
  its time"); a clipping-heavy late-1990s master; the trend peaked around 2005 and eased
  afterwards. https://en.wikipedia.org/wiki/Loudness_war . No LUFS values for old eras there.
- A vendor-site reading of two rock/alternative masters: -6.3 LUFS with LRA 4.3 LU and -9.3 LUFS
  with LRA 4.7 LU (snippet only, ASSUMED representative of the post-2005 era).
  https://www.izotope.com/en/learn/rock-alternative-analysis
- Spectrum: pink noise (about -3 dB/oct) is a balancing reference "starting point", not a target;
  no rock LTAS slope was found. https://www.soundonsound.com/techniques/diy-mastering-made-easy ,
  https://www.soundonsound.com/node/4910349 . AES paper on LTAS of popular music exists
  (https://www.aes.org/e-lib/browse.cfm?elib=18638) but values were not retrievable.
- Correlation meter: +1 in phase, 0 widest-without-cancellation, -1 cancels in mono; NO source
  gave a target range for a finished mix. https://www.soundonsound.com/sound-advice/q-what-are-my-phase-correlation-meters-telling-me
  (snippet). Our mastering analysis already reports correlation and side/mid; use it as
  a "do not go negative" guard, not as a number to hit.
- Early-90s grunge-style loudness/crest: NOT FOUND in a source. Interpolate between the two
  era statements above (ASSUMED).

## 6. Measurable targets for an agent (starting points, not laws)

Source tags s1..s5 = the section of this note that cites the URL. Confidence: H = 2+ independent sources agree, M = one named mix or one article, L = snippet,
interpolation or our judgement. Every row is to be checked by section 9.

| Element | Target | Conf | Source |
|---|---|---|---|
| Quad rhythm guitars | outer pair 100 % L/R, inner pair 70-85 %, inner lower in level | H | s1 |
| Guitar bus HPF | 85-150 Hz (higher for low tunings) | M | s1 |
| Guitar bus LPF | about 7.5 kHz (one mix); fizz notches > 8 kHz | L-M | s1 |
| Guitar clash zone | cuts around 260 Hz, 300-500 Hz for snare/vocal | M | s1 |
| Haas on a secondary layer | 5-30 ms (25 ms in a breakdown), opposite-side returns, subtle level | M | s1.2 |
| Pitch-doubler detune | +/-3-6 cents per side (never over 10) plus few ms | M | s1.4 |
| Rhythm guitar reverb | none or very short; solo to vocal effects at similar send | L-M | s1 |
| Return high-pass | 150-200 Hz generic; 250+ Hz when fed by bass/kick (our plan) | H generic / L ours | s1.3 |
| Return low-pass | about 10-12 kHz | M | s1.3 |
| Snare plate | pre-delay about 10 ms, decay about 0.85 s | M | s2 |
| Drum room reverb | pre-delay about 15 ms, decay about 1.4 s, HF boost before | M | s2 |
| Gated tail | hold 0.25-0.5 s, attack instant, release near instant, keyed from drums | M | s2 |
| Room mics | LPF about 2 kHz, HPF about 185 Hz (processed room, hard pan) | M | s2 |
| Parallel drums | 6:1, release 100 ms, GR about 18 dB on the parallel path, kick/snare/toms in, cymbals out | M | s2 |
| Drum bus | 2-4 dB GR, slow attack fast release; clip 1-3 dB peaks | M | s2, s5 |
| Mix-bus glue | 2:1, 10 ms, 3-4 dB GR | M | s5 |
| Bass low end | mono below 100-150 Hz; sidechain 4-5 dB from kick | M | s3 |
| Vocal plate | 1.2-2.5 s, pre-delay 0-100 ms (tempo-synced optional) | L (wide spread) | s4 |
| Vocal room | 1.6 s, eighth-note pre-delay | M | s4 |
| Vocal doubles / harmonies pan | doubles 10-15 %, harmonies 40-60 % | M | s4 |
| Integrated loudness | modern metal -8 to -5 LUFS; post-2005 rock -9 to -6 LUFS (examples); 90s rock about -8 dBFS RMS on hot tracks; 80s about -16.8 dBFS RMS | M-L | s5 |
| True peak | about -1 dBTP | H | s5 |
| Crest | about 3 dB lower than early 80s by 2010; absolute value NOT sourced | L | s5 |
| Wet level vs dry | NO source gave a wet-to-dry ratio for any element | open | - |
| M/S ratio, correlation target | NOT sourced; guard "correlation never below 0 on average" is ours | L | s5 |
| Per-band balance | NOT sourced for rock; use the existing mastering target curve | open | s5 |

Our plan's hard limits (wet <= -10 dB under the dry, power sum <= -8 dB) are engineering
choices, not source numbers: label them so in the ADR.

## 7. Era/style differences (ASSUMED unless noted)

- Early-90s grunge / alt-rock: lower loudness (peak about -3 dB, less clipping, per era
  statistics VERIFIED), more room sound and less sample reinforcement (ASSUMED), guitars
  often fewer layers (ASSUMED). Space = real room/ambience mics and a medium plate, not
  big halls.
- Pop-punk / post-grunge: tighter and louder; doubled rhythm guitars hard L/R, short ambience,
  vocal reverb short with a delay; hot masters (mid-90s to 2000s statistics VERIFIED).
- Nu-metal: low tunings, so bass/guitar clash zone 80-200 Hz is the main job (VERIFIED for
  low-tuned guitar/bass clash, from a modern metal source); mono bass, drums reinforced,
  vocal contrast (dry verse, effects on chorus) (ASSUMED).
- Modern metal: quad guitars, samples blended with room mics, 4-path bass, loudest masters
  (VERIFIED, sections 1-5).
No source separated these eras by space numbers. Do not encode per-era wet/decay tables from this
note; encode the sections 6 starting points and let the reference song's `SpaceMeasure` decide.

## 8. Mapping to our tools

On main (checked in this tree today, see also `brain/research/2026-11-21-mix-space-inventory.md`):

| Technique | Sonora today | Gap |
|---|---|---|
| Drum parallel | "Drums Parallel" bus (Sonora Compressor 8:1, 5/80 ms), one send for all drums | per-piece send, cymbals out, higher GR figure ok; sub-roles missing |
| Drum room / ambience | "Drum Room" (Reverb, <= 1.2 s) | plate for snare, bigger room, kick out; room as own role |
| Gated tail | Sonora Gate with key filters and `external_sc` (`plugins/native/gate/src/gate.cpp:31-36`); SDK `render` takes a sidechain input (`plugins/native/sdk/include/sonora/native/processor_base.h:87`) | the session model has no sidechain route, so gating the reverb from the drums, or ducking returns, is impossible today (inventory); the gate would run on the reverb signal itself (not keyed) |
| Vocal reverb / delay | "Vocal Reverb", "Vocal Delay" buses (decay/pre-delay from the reference) | return ducking; lead vs backing sub-role; double bus |
| Bass sat | "Bass Saturation" bus | bass-from-kick duck (needs sidechain route); mono-low via Imager `width_low`/`low_xover` (`plugins/native/imager/src/imager.cpp:18-22`) is possible as a track insert |
| Guitar bus (HPF/LPF/saturation/width) | EQ, Saturator, Imager exist as plugins; no planner step | "Guitar bus" step: all guitar tracks to a stereo bus with EQ + light saturation; quad pan check |
| Haas / doubler | Chorus (`plugins/native/chorus/src/chorus.cpp:19-30`: delay 1-30 ms, depth, voices, spread) can do a short-delay widener on a return; Delay plugin for a plain Haas tap | no detune doubler (pitch shifter is offline only, `common/pitch/.../shifter.h`); no real-time harmonizer |
| Plate | Reverb has width/low_cut/high_cut; no plate algorithm choice | a plate preset (pre-delay 10 ms, decay 0.85 s) is only a parameter set if the Reverb's character allows; unverified |
| Mix-bus glue | Compressor, Saturator, Mastering console, Limiter, Multiband (owned by `ai.master`) | not in `ai.mix_space` by plan; keep |
| Loudness / true peak | Master limiter + BS.1770 meter (`ai.master` note) | targets in section 6 |

Missing, ranked by weight in this research: (1) guitar bus step; (2) sub-roles
(snare/room/kick, rhythm/solo, lead/backing); (3) sidechain/duck routing in the model
(contract); (4) a real-time detune doubler plugin (micro pitch shift, +/-3-6 cents: far cheaper
than a formant-preserving harmonizer because no key detection or formant work is needed;
ASSUMED, needs measurement); (5) plate-style algorithm if the Reverb cannot reach a short plate.

### 8.1 The owner's idea: "a bus/aux for the guitars with a harmonizer, like the vocal"

Honest answer.
- A guitar bus/aux is real practice (VERIFIED: all four guitars go to one bus; a rock mix used
  nine sends with jobs). Sends to a reverb/delay aux for solos: real (VERIFIED).
- A harmonizer on rhythm guitars is NOT standard practice as an ambience tool. What is real:
  (a) a micro-detune doubler or modulation-based widener on a send, a few cents either way
  (VERIFIED as a technique, 3-6 cents; practitioners say a real second take is better);
  (b) a short Haas tap on a secondary layer (VERIFIED, 25 ms example);
  (c) a "harmonizer-style" widener send in one rock mix (VERIFIED, one source).
  A musical-interval harmonizer on rhythm guitars: no source; rare (ASSUMED).
- On the vocal it is real as a widener/doubler or as sung harmony layers; harmony layers are
  already planned as offline renders (ADR-0313), the detune widener would be a future plugin.
- For the drums: a "harmonizer" is not used; what the sources show is parallel compression, a
  snare plate/room send, room mics, and optional gating.
- Recommended default: our Space should build guitar width from real doubles and bus processing,
  and offer an OPTIONAL "Guitar Widener" send (Chorus short delay or Haas tap on the secondary pair,
  25 ms, hard to the opposite side, wet low), with a mono-fold check, rather than a harmonizer.

### 8.2 Working with buses the user created (design recommendation, ASSUMED: no source)

No public source covers this; these are our design rules.
1. Detect before creating: scan aux/buses for an existing bus that receives the sends/outputs
   of the guitar (or drum, vocal) tracks, matching by routing first and by name second
   (case/accents-insensitive: "guitars", "gtr", "drums"). A bus the planner made carries a
   marker (name prefix or plan id) so the two can be told apart.
2. Ownership: a user bus is READ-ONLY by default. The agent proposes only what is missing:
   a send from a track that has none, an insert in an empty slot. It never replaces, reorders,
   disables or removes the user's inserts, and never renames the bus.
3. No duplicates: if the bus already holds a plugin of the same kind (a reverb, a delay),
   propose parameter changes only inside the hard limits and show them in the diff; if the
   plugin is not ours or unknown, leave it untouched and say so in notes.
4. Scope follows the request: Mix Assistant "Space" scope may touch space returns only; anything
   the user did not ask for (their faders, pans, EQ) stays as is.
5. Everything in the diff with a reason; one accept = one undo; a skipped item says why
   ("bus 'Guitars' exists and has a reverb: proposed pre-delay 10 ms to 15 ms").
6. If two candidate buses match, ask in notes; do not guess.

## 9. Open questions (to measure, not guess)

1. Wet-to-dry and decay numbers for rhythm guitars, snare and room, per era: no source. Measure
   on our own reference renders with `SpaceMeasure` and the `sonora-analyze` reports; owner
   listens (FINAL-ACCEPTANCE).
2. Crest/LUFS/spectrum targets per era: only trend statements exist. Measure from owner-supplied
   reference songs, not from a table here.
3. Whether our Reverb can sound like a short snare plate at 0.85 s/10 ms; whether the Gate can
   clean the tail without the sidechain route (offline render test, plan section 12).
4. CPU of 4-6 reverb instances (plan section 12).
5. Mono fold of a 25 ms Haas widener and of the Chorus on a return: measure correlation and
   mid-band loss on the synthetic session.
6. The AES LTAS paper and the JAES dynamic-processing paper were not opened in full; read them
   before turning any slope or crest figure into a target.
7. Pages not opened (snippets only), marked ASSUMED above: pitch-correction doubling cents,
   plate decay ranges for vocals, kick/bass sidechain alternatives, drum-layering pages,
   a retail guide's mic position starting point.
