# Reference gear per plugin, presets, and what is missing (2026-12-27)

Study only: no code, no build, nothing listened to. It answers the owner's
request that every plugin be based on the best equipment of the best studios.
For each plugin: what to model it on, what the reference publicly does, what
ours lacks, a first preset set, and a priority.

**Boundary** (ADR-0004, ADR-0011 section 5, `.claude/rules/design-faceplates.md`).
Reference units are named **only in this file**. None of these names may reach
a product, panel, preset, string or asset. Everything here comes from public
manuals, published papers or free software. No null, fit or capture against a
product, and no vendor preset copied: the vendor settings read for this note
are quoted as behaviour, not as values to ship.

## How to read it

| Mark | Meaning |
|---|---|
| [spec] | Published by the maker, or in the cited paper. Source key in section 9 |
| [impl] | What a named software implementation or its manual does, not the hardware |
| [review] | Second-hand: a press review, dealer or search summary; the original was not opened |
| [ours] | Measured on our installed build of 2026-12-24, in the `planning/reviews/2026-12-27-usability-*.md` files. Older than main |
| [calc] | Computed for this note from published component values; method given |
| [proposal] | Our design choice. Not a claim about the reference |
| [U] | General knowledge, no source opened. Settle it before it becomes a requirement |

**All preset values are [proposal]**: starting points inside our present
parameter ranges, never listened to or measured. A preset ships only after a
listening pass and a level check (output within 1 dB of input, except where
the effect is the level). Values that need a control we do not have are
marked "new".

## 1. Already planned: not repeated here

| Topic | Where |
|---|---|
| Mastering console, limiter, multiband on the master | `planning/plans/native-mastering-v2.md`, `2026-12-27-mastering-tools.md` |
| De-esser, gate, compressor, AS-1176, AS-2A, AS-436, bus compressor, AS Tube EQ | `planning/plans/native-dynamics-tube-eq-review.md` |
| Stereo Lock, Bass Mono | `planning/plans/native-stereo-lock-bass-mono-v2.md` |
| Finisher, Track Finisher, Tonal Trim | `planning/plans/native-finishers-v2.md` |
| Dynamic EQ, M/S and linear-phase EQ, reference player, spectrum analyser | dynamics plan, section 5.6 |
| Per-note vocal editing | `planning/plans/time.pitch.vocal_editor.md` |

Presets for those plugins are in section 7, because no plan lists them.

## 2. Priority list

Order = how far the plugin is from usable, times how often a mix needs it.

| # | Item | Why now | Size |
|---|---|---|---|
| 1 | **Preset store and picker for the whole suite** | No plugin has presets [ours]. Every list below depends on it | L |
| 2 | **AS Amp + AS Cab: real voices, tone stack, cab and mic choice** (section 3) | One sound, no tone controls, no cabinet choice | L, sliced |
| 3 | **AS Reverb: space types** (section 4) | One algorithm for every space; the tail rings | L, sliced |
| 4 | **AS Echo: tape, bucket-brigade and digital voices** (section 5) | A clean delay under a tape panel | M |
| 5 | **AS Saturator, AS Transformer**: gain law, then real voices | Turning Drive up turns the track down [ours] | M |
| 6 | AS Chorus (spread collapse, bass notch), AS Sub (kick mode), AS Transient (level, meter) | Small DSP defects, big audible result | S-M |
| 7 | AS EQ workflow (band listen, band types); new **AS Console EQ** | The EQ on every track | M |
| 8 | New: **AS Drum Trigger**, **AS Channel**, **AS Micro Pitch** | Classic pieces absent (section 8) | M-L |
| 9 | AS Tuner display, AS Imager meters, tempo sync on modulation | Works, but blind | S-M |
| 10 | Remaining new units | After the above | - |

Cheapest large gain: item 2 **does not have to wait for hardware captures**.
See 3.3.

## 3. Amp and Cab, in depth

### 3.1 What a leading amp suite offers

- [impl] The current commercial pattern, from one public manual [N1]: input
  **gate**, **transpose** (+/-12 semitones), a stereo **doubler** (3 to 20 ms spread), pedals
  before the amp, several amps with their own panels, a cabinet section, an EQ
  per amp with high- and low-pass, delay and reverb after, a tuner.
- [impl] Its cabinet section [N1][N2]: microphones moved on a picture of the
  speaker; **position** (centre to edge of the cone), **distance** (close to
  far), level, phase invert and a **room send** per microphone; position and
  distance switch off when the user loads his own response.
- [ours] AS Amp has INPUT, OUTPUT, MIX, NORMALISE and one sound. AS Cab has
  OUTPUT, MIX, TRIM, NORMALISE and one response (after #1400). No tone stack,
  gate, cabinet list, microphone, high- or low-cut. Stereo in leaves mono.

### 3.2 The voices to have

Seven circuit classes cover the studio staples. The reference column is for
engineers only.

| Our voice [proposal] | Circuit class | Reference, research only | Use |
|---|---|---|---|
| Glass | American clean, stack B below, 6L6-class push-pull [U] | 1960s blackface 2x12 combo | Clean, funk, pads |
| Tweed | Stack A after a cathode follower, early breakup | 1959 4x10 combo [T1] | Edge of breakup |
| Chime | Cathode-biased EL84-class, little negative feedback, bright [U] | 1960s British 2x12 combo | Jangle, indie |
| Crown | Stack C, EL34-class, cold-biased second stage [U] | 1980s British 100 W head | Rock crunch |
| Molten | Stack D, extra gain stages, stiff or saggy supply | 1990s American three-channel head | Metal rhythm |
| Razor | Cascaded gain, low end cut **before** the distortion, restored after [U] | 1990s high-gain head | Fast palm mutes, leads |
| Anvil (bass) | High-power bass amp, switched midrange | 300 W bass head [B1] | Bass |

[spec] What the bass reference publishes, and enough to build our bass tone
section [B1]: Bass +/-12 dB at 40 Hz; Midrange +10/-20 dB at 220, 450, 800,
1.6 k or 3 kHz; Treble +15/-20 dB at 4 kHz; a low switch (+2 dB at 40 Hz,
-10 dB at 500 Hz) and a high switch (+9 dB at 8 kHz). That low switch is
mostly a **midrange cut**, not a bass boost: name and draw it as such.

### 3.3 Two routes to a voice, and which to build first

| | Circuit model | Neural capture |
|---|---|---|
| State here | `common/dsp` already has a triode stage, pentode output stage, supply sag, output transformer and oversampling (`triode.h`, `pentode.h`, `supply.h`, `transformer.h`, `valve_stage.h`) | Player works; `ampcab.captures` waits for the owner to name hardware (`ampcab-capture-rig.md` section 2) |
| Controls | Gain, tone and presence behave like controls | One snapshot; gain is only input level |
| Risk | Voicing takes work and ears | Needs owned or rented amps and signed terms |
| Aliasing | Oversampling exists | None in the player: -28 dBc at +12 dB input [ours] |

**Recommendation: ship circuit-model voices first**, captures as an extra slot
on the same panel. This removes the hardware blocker from the feature.

**Third-party captures are not a shortcut.** [spec] The terms of the largest
sharing site forbid packaging, bundling or redistributing its captures, and
commercial distribution needs written permission of both creator and site
[N3]. ADR-0011 section 4.6 excludes them anyway. Users may load their own.

### 3.4 Tone stack: values, equations, computed behaviour

[spec] The classic passive treble/middle/bass network is solved in closed form
by Yeh and Smith, DAFx-06 [T1]; figure 1 gives the 1959 values
(R1 250k, R2 1M, R3 25k, R4 56k, C1 0.25 nF, C2 = C3 20 nF), linear treble and
middle, logarithmic bass, 1 k source and 1 M load. The controls **interact**;
three independent EQ bands are not this circuit.

[impl] Other component sets as listed in a free implementation [T2]. Its code
is GPL-3; implement from the paper, and check each set against a schematic
before shipping it (not done here).

| Set | R1 treble | R2 bass | R3 mid | R4 | C1 | C2 | C3 |
|---|---|---|---|---|---|---|---|
| A tweed | 250k | 1M | 25k | 56k | 250p | 20n | 20n |
| B glass | 250k | 250k | 10k | 100k | 120p | 100n | 47n |
| C crown | 220k | 1M | 22k | 33k | 470p | 22n | 22n |
| D molten | 250k | 1M | 25k | 47k | 600p | 20n | 20n |

[calc] Response in dB, treble 0.5, bass track at 0.1 of its resistance (a log
pot near noon), ideal source, 1 M load. Nodal solution of the figure's circuit
in a throwaway script. **Candidate reference values for a unit test**, once
recomputed from the paper's closed form.

| Set | Middle | Deepest point, 150 Hz-2.5 kHz | 100 Hz | 400 Hz | 1 kHz | 3 kHz | 8 kHz |
|---|---|---|---|---|---|---|---|
| A | noon | 759 Hz, -12.9 | -6.5 | -10.8 | -12.4 | -7.3 | -5.3 |
| A | 0 | 856 Hz, -21.4 | -7.0 | -13.0 | -20.6 | -9.8 | -7.1 |
| A | 10 | 708 Hz, -9.7 | -6.1 | -8.8 | -9.4 | -5.9 | -4.3 |
| B | noon | 616 Hz, -24.1 | -15.8 | -22.4 | -21.7 | -12.6 | -7.7 |
| C | noon | 708 Hz, -9.5 | -4.5 | -8.0 | -8.9 | -5.4 | -4.5 |
| C | 0 | 856 Hz, -15.7 | -4.9 | -9.6 | -15.2 | -8.2 | -6.7 |
| D | noon | 537 Hz, -9.6 | -5.6 | -9.2 | -8.0 | -5.3 | -4.8 |

Three things an implementer would otherwise get wrong:

1. Even at Middle 10 there is a mid dip. A flat "noon" is wrong for this class.
2. Set B loses about 14 dB more than set C at 400 Hz. Each voice needs its own
   level trim, or changing voice is a jump in loudness and in drive.
3. The stack's **place** matters: before or after the main distortion gives
   different amps from the same values.

### 3.5 Cabinets, speakers, microphones

[spec] Published speaker figures:

| Speaker (research only) | Range | Resonance | Sensitivity | Power | Source |
|---|---|---|---|---|---|
| Modern British 12" | 70-5000 Hz | 75 Hz | 100 dB | 60 W | [C1] |
| Vintage British 12", 25 W | 75-5000 Hz | 75 Hz | 98 dB | 25 W | [C2] review-level |

A guitar speaker is therefore already a low-pass near 5 kHz: a direct amp
without a cabinet is full of fizz by design, and the default path must always
include one. The makers' ranges are one line each, not curves: they do **not**
define an impulse response.

[spec] Microphones: moving-coil cardioid, 40 Hz-15 kHz with a presence rise
[M1]; ribbon figure-of-eight, 30 Hz-15 kHz +/-3 dB [M2, review];
large moving-coil cardioid, 30 Hz-17 kHz [M3].
[review] Placement: centre of the cone is brighter, the edge darker; off axis
is darker and has less proximity effect [M4].

First set [proposal]: 6 cabinets x 3 microphones x 3 positions.

| Cabinet name | Class | Goes with |
|---|---|---|
| 1x12 Open | Open-back combo | Tweed, Glass |
| 2x12 Open | Open-back combo | Glass, Chime |
| 4x10 Open | Open-back combo | Tweed |
| 4x12 Vintage | Closed-back, 25 W speakers | Crown |
| 4x12 Modern | Closed-back, 60 W speakers | Molten, Razor |
| 8x10 Bass | Sealed bass cabinet | Anvil |

Microphones: **Dynamic**, **Ribbon**, **Large Dynamic**. Positions: **Cap,
Cap Edge, Cone**. 54 mono responses of 2048 float samples (43 ms at 48 kHz)
are about 440 kB [calc], far under the 100 MB bound.

Source of the responses, in order:

1. Synthesised, as #1400 already does for one (closed-box high-pass, cone
   break-up peaks, roll-off). Ships now; say so honestly in the help.
2. Recorded on owned or rented cabinets with the sweep procedure in
   `ampcab-capture-rig.md` section 7. Replaces the synthesised set in place.
3. Not a downloaded pack: no licence permitting redistribution was found.

Two-microphone blending is where users go wrong. [calc] A 5 cm path difference
puts the first cancellation at 343 / (2 x 0.05) = 3.4 kHz. So: responses
**time-aligned by default**, a separate Time control (0 to 2 ms) for anyone who
wants the comb, and a phase switch per microphone.

### 3.6 The unit to build

**One product, AS Amp**, with the cabinet as a section that can be switched
off; AS Cab stays as the cabinet alone; AS Neural Tube is retired as the
usability review recommends (its id stays loadable). Panel, left to right:

1. **Input**: gate (threshold, release), input trim with a level lamp.
2. **Pre**: tight (high-pass 20-300 Hz before the distortion), boost.
3. **Amp**: voice selector; Gain, Bass, Middle, Treble, Presence, Depth,
   Master; Bright switch; Sag. Capture slot as an extra voice.
4. **Cab**: on/off; cabinet; microphone A and B with position, distance,
   level, phase; blend; low cut, high cut; room.
5. **Output**: level, matched to the bypassed level by default.

Faceplate traits by class [U]: tweed cloth and brown control plate; black
plate with silver lettering and skirted numbered knobs; gold plate with
domed knobs; brushed plate with toggle switches. Redrawn, own names, no logo.
The panel colour follows the voice.

Slices: A tone stack + tests (S-M, `dsp-engineer`); B two voices, Crown and
Glass, through the existing stages (L); C cabinet picker with 6 x 1 x 3
synthesised responses, cuts, NORMALISE on (M); D gate and tight (S); E
panel (M); F remaining voices (M each); G two microphones and room (M);
H captures when hardware exists.

Acceptance worth writing down: stack within 0.5 dB of the paper's equations;
aliasing under -60 dBc at full gain at 4x; no DC on silence; voice change under
2 dB in loudness; stereo in stays stereo; CPU class measured per voice (the
circuit stages' cost in series is **not known**).

### 3.7 Presets

| Preset | Voice, G/B/M/T/P (0-10) | Cabinet, mic, position | Notes |
|---|---|---|---|
| Clean Glass | Glass 3/4/5/6/5 | 2x12 Open, Dynamic, Cap Edge | Low cut 80 |
| Funk Snap | Glass 2/3/6/7/6 | 2x12 Open, Dynamic, Cap | Low cut 120 |
| Breakup Room | Tweed 6/4/6/6/4 | 4x10 Open, Ribbon, Cap Edge | Room 15 % |
| Jangle | Chime 5/3/5/7/6 | 2x12 Open, Ribbon, Cap | |
| British Crunch | Crown 6/5/7/6/5 | 4x12 Vintage, Dynamic, Cap Edge | |
| Rhythm Wall L / R | Molten 6/5/5/6/5 | 4x12 Modern, Dynamic + Ribbon, Cap Edge | Tight 90, gate -55, high cut 9 k; two variants for a double |
| Drop Tune Tight | Razor 6/4/6/6/6 | 4x12 Modern, Dynamic, Cap Edge | Tight 140, gate -50 |
| Singing Lead | Razor 7/5/7/5/4 | 4x12 Vintage, Ribbon, Cone | |
| Bass Studio | Anvil 3/6/5 at 450/4 | 8x10 Bass, Large Dynamic, Cone | Mix 60 % |
| Bass Grit | Anvil 7/5/7 at 800/6 | 8x10 Bass, Dynamic, Cap Edge | Low path kept clean under 120 Hz (new) |

## 4. Reverb, in depth

### 4.1 What the references do

**Plate** [spec, R1], the maker's 1971 brochure:

- Decay about **5 s at 500 Hz** undamped, **rising** to the lows and falling to
  about **1.5 s at 10 kHz**; the damping plate brings it down to about **1 s at
  500 Hz**. One control, the damper distance (about 1:30 travel).
- One driver, two pickups at **unequal distances**, whose signals are "entirely
  uncorrelated". So it is mono in and true stereo out, and left and right
  differ in arrival time.
- Echo density rises in proportion to **time**; in a room it rises with time
  **squared**. The brochure says the ear cannot tell the two apart.
- Panel: a large decay meter with "more" and "less" buttons.

**Digital hall/plate, 1986 class** [spec, R2], pages 3-3 to 3-14:

- RT mid, Shape, Spread, Size, high-frequency cutoff, pre-delay; bass multiply,
  crossover, high-frequency decay cut, diffusion, decay optimisation, mix;
  then level and time of up to six pre-echoes.
- **Shape and Spread** set how energy builds and holds before the decay. That
  is the "size" the ear hears. We have nothing like it.
- Size is a **master** for decay and spread, in metres.
- Bass multiply: 1.2 for an ideal hall, rarely above 1.5; many good recording
  rooms are **1.0 or less**.
- The manual calls the value of discrete early reflections a **"myth"**: the
  same tap pattern on every instrument colours each the same way; it uses
  **diffused clusters** and advises caution. **#1389 added seven early taps a
  side: check them on a snare for that colour before building on them.**
- Its five plates: high diffusion (75-99), bass multiply 0.6 or 1.0, and in four
  of the five no build-up shape.
- Its mix is a sine/cosine law, near-constant level. Ours is a linear crossfade
  that loses 2.4 dB at the default [ours].
- Panel: a small remote with six sliders and page buttons; few controls visible
  at a time.

**Modern algorithmic flagship** [spec, R3], pages 3-1 to 3-3: groups Halls,
Rooms, Plates, Ambience, Spaces, Chambers. Reverb time 0.1-30 s, size 1-24,
pre-delay 0-500 ms, diffusion and density 1-9, **modulation off, 1-9**, roll-off
80 Hz-28 kHz, high-frequency decay 0.2-1.0x (200 Hz-16 kHz), low-frequency decay
0.2-4.0x (80 Hz-4.8 kHz), very-low cut 0 to -18 dB, **early/late balance 0-20
each**, early roll-off, early select.

**1980s digital with non-linear programs** [spec for the program notes, R4]:
Ambience (between hall and plate, less coloured than a plate), Room (deliberately
coloured; best at 1-2 s with strong high damping), Halls with strong or weak
early energy, Plate (smooths percussion quickly), a randomised five-voice chorus,
Reverse, and the **gated** program, which [review, R5] holds level for the set
time and then falls fast. Pre-delay to 200 or 300 ms.

**Spring, studio type** [spec, R6]: two isolated torsional springs, more than
60 dB apart, 1.5-3.5 s, bass and treble controls, a **limiter before the
springs**, added reflections 6-60 ms. [review] The older model is given as
2-4.5 s.

**Echo chamber** [impl, R7]: what users move is the **microphone position**
relative to the speaker; the other known chain feeds the chamber through a
delay with filtering before it.

### 4.2 What ours lacks

| Reference | Ours [ours] |
|---|---|
| Separate spaces | One 16-line network; the panel says "Plate & Chamber" |
| Modulation | None; tail peak over median 17.4 dB against 10.9 for ideal decaying noise |
| Size changes the space | First arrival and decay are the same at Size 0 and 100 |
| Early/late balance, build-up shape | None |
| Dry held at unity | -2.4 dB at the default mix |
| Ducking | None |
| Good already | Decay accuracy, pre-delay, decay ratios, freeze, width |

### 4.3 The unit to build

**Type switch: Plate, Chamber, Room, Hall, Ambience, Gated.** Spring is its own
small unit (section 8). The type changes the algorithm **and** what the panel
shows; common controls stay put.

| Type | Build [proposal] |
|---|---|
| Plate | Mono drive, no early taps, very high input diffusion, uncorrelated outputs with different first arrival. Damper law from [R1]: decay 1-5 s at 500 Hz, about 0.3x at 10 kHz when open, bass rise |
| Chamber | Short diffuse early clusters, 1-3 s, high density, Position control (direct-to-late balance and first arrival) |
| Room | 0.2-1.5 s, clear early pattern scaled by Size, strong high damping |
| Hall | Build-up shape, 1.5-6 s, bass multiply 1.2 default, modulation on |
| Ambience | Early energy only, 0.2-1 s, no audible tail |
| Gated | Flat hold 50-600 ms, then a release of 5-100 ms; Reverse as the mirrored envelope |

Literature to implement from: Dattorro, JAES 45(9), 1997 (plate-class tank with
modulated all-passes) [R8]; our network's own Jot and Schlecht references
(`fdn.h`); Abel, Berners and Greenblatt, JAES 58(7/8), 2010, for springs [R9].
Only the first's abstract-level description was read here.

Controls to add: Type, Modulation depth and rate, Early/Late, Shape, Duck
(amount, release), Dry held at unity to 50 %. Panel: type buttons and the large
decay meter as the centre; the rest in two rows; the decay curve stays.

Order: mix law (S), modulation (M), Size (M), then types Plate, Room, Hall,
Chamber, Gated, Ambience, each measured on its own.

Acceptance: T60 per band within 10 % of the control; tail peak-over-median under
13 dB; late correlation within +/-0.1 at width 100; level change on insert under
0.5 dB; for Plate the two outputs' first arrivals differ.

### 4.4 Presets

Fields: decay s, pre-delay ms, size %, low x, high x, low cut, high cut. For a
send: mix 100 %.

| Preset | Type | Values |
|---|---|---|
| Vocal Plate | Plate | 1.8, 40, 60, 0.8, 0.45, 180, 9 k |
| Vocal Plate Long | Plate | 3.0, 80, 70, 0.9, 0.4, 200, 7 k, duck 4 dB |
| Vocal Close | Ambience | 0.5, 0, 30, 0.8, 0.6, 200, 10 k |
| Backing Halo | Hall | 3.5, 30, 85, 1.0, 0.45, 250, 8 k |
| Snare Plate | Plate | 1.4, 0, 45, 0.6, 0.7, 200, 14 k |
| Snare Gate | Gated | hold 220 ms, release 30 ms, low cut 150 |
| Kick Air | Room | 0.4, 0, 25, 0.5, 0.5, 120, 6 k |
| Tom Chamber | Chamber | 1.6, 10, 60, 0.9, 0.5, 90, 8 k |
| Drum Room Tight | Room | 0.5, 0, 35, 0.9, 0.6, 80, 9 k |
| Drum Room Big | Room | 1.2, 8, 75, 1.0, 0.5, 60, 8 k |
| Guitar Room | Room | 0.7, 5, 40, 0.8, 0.45, 150, 6 k |
| Lead Hall | Hall | 2.4, 60, 70, 0.9, 0.4, 250, 6 k |
| Piano Chamber | Chamber | 2.0, 15, 65, 1.0, 0.5, 120, 9 k |
| String Hall | Hall | 2.8, 25, 85, 1.2, 0.45, 60, 9 k |
| Mix Glue Room | Ambience | 0.4, 0, 30, 0.7, 0.6, 200, 10 k, mix 8 % |

## 5. Delay (AS Echo), in depth

### 5.1 What the references do

**Tape echo, multi-head, 1974 class.** [spec, D1, p. 19] Erase head, record head
and **three playback heads equally spaced**; a mode selector combines them; a
spring reverb on its own path. [spec, D1, p. 18] The maker's modern digital
version: heads 2 and 3 at 2x and 3x head 1; positions 1-4 echo only, 5-11 echo
plus reverb, 12 reverb only; time to 1 s for head 1 (2 s long mode).
[spec, D2] The later one: separate **Saturation** and **Wow & Flutter** knobs, a
**new or used tape** switch, a fourth head the original did not have, Repeat
Rate, Intensity, Bass, Treble.
[review, D3] The original publishes no delay time. The 69-177 ms quoted for head
1 is one emulation's figure. Do not write it down as the hardware's.
[proposal] Bass and Treble there are ordinary tone controls on the echo; the
knobs people actually ride are Repeat Rate and Intensity: make those two large.

**Studio slap** [impl, D4]: the delay of a tape machine between record and
playback heads, saturated by hitting the tape; more saturation gives odd
harmonics and high-frequency compression, "a bit of automatic de-essing" on the
echo. The same manual groups styles as studio tape, solid-state tape echo, tape
echo with spring, cheap tape, bucket-brigade with chorus, diffuse, and
band-limited radio; stereo modes are narrow, wide (a small left-right offset)
and ping-pong; **gliding** the time changes pitch, as on tape.

**Digital studio delay, 1980s** [U beyond the search summaries]: clean, limited
bandwidth, time modulation by an oscillator and an envelope, hold.
[review, D5] Maximum time is quoted as 2.4 s.

### 5.2 What ours lacks

[ours] The fourth repeat is only quieter, never darker or dirtier; no wow; the
loop reaches +10.9 dBFS at 95 % feedback; Sync ignores the session's tempo; the
dry falls 4.4 dB at the default; no ducking or modulation. Times, ping-pong and
filters are exact.

### 5.3 The unit to build

Voice switch, changing panel mood and loop:

| Voice | In the loop, each pass [proposal] |
|---|---|
| Tape | `common/dsp/tape` hysteresis, head bump, high loss per pass, wow 0.5-1 Hz and flutter 5-10 Hz, glide on time change, tape age, **three heads** at 1x/2x/3x with on/off buttons |
| Bucket | Low-pass that falls as time rises, companding noise, light chorus |
| Digital | Today's exact path; optional reduced bandwidth |
| Slap | One head, 60-180 ms, no feedback by default |

Common: a soft limiter **inside** the loop, so 100-110 % feedback self-oscillates
at a bounded level instead of clipping; Duck; Width offset; Bass and Treble per
pass; dry at unity; host tempo (`plugin-engineer`, the time-position message);
the tempo in use shown.

Cost warning: hysteresis inside a feedback loop runs per sample and cannot be
block-oversampled across the loop shorter than its latency. The shortest delay
must be longer than the oversampler's latency, or the loop uses an un-oversampled
law with a low-pass after it. Decide it in the plan; **CPU not measured**.

Panel [U for the original's look]: dark plate, one large Repeat Rate, one large
Intensity, a chunky rotary head selector, a level meter. Our rack art already shows the deck and head names; the
new heads should match it.

Acceptance: each repeat 1.5-3 dB darker at 8 kHz than the last in Tape; peak
never above 0 dBFS at any feedback; Digital voice nulls with today's output at
the same settings; tempo follows a session tempo change.

### 5.4 Presets

| Preset | Voice | Values |
|---|---|---|
| Vocal Slap | Slap | 110 ms, feedback 0, HPF 200, LPF 5 k, mix 18 % |
| Vocal Quarter | Tape | 1/4, feedback 25 %, HPF 250, LPF 4 k, duck 6 dB |
| Vocal Eighth Wide | Digital | 1/8 and 1/8 D, feedback 20 %, HPF 300, LPF 6 k |
| Phrase Throw | Tape | 1/2, feedback 55 %, LPF 3 k, for automation |
| Lead Guitar | Bucket | 420 ms, feedback 30 %, light chorus, mix 22 % |
| Dotted Guitar | Digital | 1/8 D, feedback 35 %, LPF 7 k, mix 35 % |
| Clean Swirl | Tape | heads 1+2, 160 ms, feedback 35 %, wow high |
| Dub Spin | Tape | heads 1+3, 1/8, feedback 80 %, HPF 200, LPF 2.5 k |
| Snare Dub | Tape | 1/8, feedback 40 %, HPF 400, LPF 3 k |
| Key Ping-Pong | Digital | 1/8, ping-pong, feedback 35 %, LPF 8 k |
| Width Doubler | Digital | 12 / 19 ms, feedback 0, mix 30 %; mono-check warning |
| Old Radio | Tape | 250 ms, feedback 30 %, HPF 600, LPF 2.5 k, saturation high |

## 6. The other plugins

Format: model on; reference facts; gap; panel; presets; priority.

### AS EQ (P7)
- **Model on**: the leading transparent parametric. [impl, E1] Bell and shelf
  bands dynamic (range +/-30 dB), spectral dynamics, per-band stereo or mid/side placement,
  solo of the region being changed, auto gain, EQ match from a key input, slopes
  to 96 dB/oct.
- **Lacks**: band listen, a type per band, mid/side, dynamic band, auto gain;
  the HP and LP knobs do nothing until IN [ours]. Dynamic and M/S are in the
  dynamics plan, 5.6.
- **Panel**: graph first; not a hardware copy.
- **Presets**: Vocal Clear (HP 90, -2 at 300, +2 at 4 k, shelf +2 at 12 k); Kick
  Weight (+4 at 60, -5 at 350, +3 at 4 k); Snare Crack (HP 90, +3 at 200, -3 at
  500, +3 at 5 k); Bass Seat (HP 35, +2 at 80, -3 at 250, +2 at 900); Guitar
  Pocket (HP 90, -2 at 400, LP 10 k); Overhead Clean (HP 250, -2 at 3.5 k); Room
  Mud Cut; Phone Check (HP 300, LP 4 k).

### AS Tape (P: fixes only)
- **Model on**: a 2-inch multitrack for tracks, a 1/2-inch two-track for the bus.
  [impl, K1] Four tape formulas, alignment +3, +6, +9 matched to the formula,
  7.5/15/30 in/s, NAB and CCIR at 7.5 and 15 and AES at 30, paths Input / Sync /
  Repro, auto calibration.
- **Lacks** [ours]: a line-up level, an audible EQ standard, a drive/output link.
  Add **Alignment** (+3/+6/+9) and **Formula** (three own names) in place of the
  inert switch's prominence.
- **Panel**: transport mood, two meters, few controls.
- **Presets**: Drum Bus 15; Drum Smash 7.5; Bass Thick 15; Guitar Bus Smooth;
  Vocal Warm 15; Mix 30 Clean; Mix 15 Glue; Worn Machine (wow, flutter).

### AS Tube (P5 with Saturator)
- **Model on**: a studio valve distortion unit. [review, K2] One valve switched
  between triode (even harmonics) and two pentode modes (odd; the second harsher
  at high bias), a **bias** control with a current meter, an overdrive switch of
  about +20 dB, a low-pass at 5 or 9 kHz.
- **Lacks**: auto level that holds above drive 12, quality on the panel, SAG that
  acts [ours]. Add **Valve mode** (Triode, Pentode, Hard) and **Bias**: our
  triode and pentode stages exist.
- **Presets**: Vocal Line; Bass Growl; Drum Parallel Dirt (mix 25 %); Snare Edge;
  Synth Fatten; Mix Triode 1 %.

### AS Saturator (P5)
- **Model on**: two units in one is the trouble. Keep saturation here and give
  the exciter its own product (section 8). Character set [proposal]: Warm (even),
  Soft (odd), Hard, Tape-like, with a **frequency split** so lows stay clean.
- **Lacks**: a compensation law; output cannot exceed minus Drive [ours].
- **Presets**: Kick Body; Snare Fat; Bass Harmonics (audible on a phone); Vocal
  Forward; Parallel Grit; Bus 2 %.

### AS Transformer (P5)
- **Model on**: input and output transformers of discrete British and American
  consoles. [U] Distortion rises gradually, most at low frequency.
- **Lacks**: 3 dB of knob between nothing and broken; thins bass; no MIX [ours].
- **Presets**: Kick Iron; Bass Weight; Tom Mass; Drum Bus Iron; Mix Touch.

### AS Clip (P: default 4x)
- **Model on**: overdriven converter and mastering clipper practice [U].
- **Lacks**: 4x by default, match switch, delta, wider SOFTNESS [ours].
- **Presets**: Kick Shave 3 dB; Snare Shave 4 dB; Tom Safe; Drum Bus 2 dB; Master
  1 dB (8x).

### AS Transient (P6)
- **Model on**: the threshold-free envelope unit. [spec, X1] Attack +/-15 dB,
  sustain **+/-24 dB**, level-independent, two envelope followers per section
  whose difference drives the gain; newer model adds **Mix** and **Output**.
- **Lacks**: sustain to 24 dB and acting on close mics, mix, meter, level
  compensation (attack +6 lifts a kick 4.5 dB RMS) [ours].
- **Panel**: two large knobs per channel, nothing else prominent.
- **Presets**: Kick Click (+5/-3); Kick Short (0/-8); Snare Snap (+4/0); Snare
  Ring (0/+5); Tom Dry (+2/-8); Room Grow (-4/+9); Pick Attack (+3/0); Loop Soften.

### AS Sub (P6)
- **Model on**: the subharmonic synthesiser. [review, X2] Two bands with a level
  each, an octave below the input. Exact band edges were not confirmed.
- **Lacks**: weight on a kick (+1.5 dB at 20-60 Hz), a floor (writes 20.6 Hz),
  a gate for unpitched input [ours].
- **Add** [proposal]: two bands (Low 28-40, High 40-60 Hz) with their own level
  and meter; **Kick mode**: trigger, tuned sine 35-70 Hz, decay 40-400 ms.
- **Presets**: Kick Weight 50; Kick Long 42; Tom Floor; Bass Octave; Drop Hit;
  Synth Bass Under.

### AS Gate (planned; presets only)
- Kick Tight (-32, hold 40, release 90, key LP 200); Snare Clean (-30, 30/120, key
  HP 180); Snare Ghosts (expander 1:2, range 12); Tom Ring (-34, 120/350, key HP 60,
  LP 400); Guitar Amp Noise (-55, 60/150); Voice Room (expander 1:1.5, range 10).

### AS Multiband
- **Model on**: a mastering multiband with a reduction bar per band; bass
  levelling is what the owner asks for and band 1 can already do [ours].
- **Lacks**: band meters, crossovers in Hz, sane AUTO.
- **Presets**: Bass Leveller (band 1 at 120 Hz, 4:1, 10/120); Vocal Harsh Hold
  (band 3, 2.5-6 k); Drum Bus Low Hold; Guitar Palm Mute Hold (90-200 Hz, 3:1,
  15/100); Mix Gentle (1.5:1); De-Boom Acoustic.

### AS Chorus (P6)
- **Model on**: two units. (a) [review, O1] the four-button stereo widener: two
  synchronised delay lines and a **trapezoidal** oscillator, little pitch warble,
  buttons that combine; (b) the bucket-brigade ensemble: [spec, O2] one chorus
  Intensity knob, separate vibrato with Depth and Rate.
- **Lacks**: spread collapses to correlation +1.00; -8 dB at 60 Hz [ours].
- **Add**: a mode switch **Dimension 1-4 / Ensemble / Free**, low cut on the wet.
- **Panel**: four square buttons, almost no knobs, in the first mode.
- **Presets**: Vocal Width 1; Vocal Width 3; Clean Guitar; Bass Wide Top (low cut
  250); Pad Ensemble; Vibrato Slow.

### AS Phaser (good)
- **Model on**: [spec, O3 listing] four-stage one-knob pedal; dual six-stage unit
  with two oscillators.
- **Add**: tempo sync; a second phaser in series (M).
- **Presets**: One Knob Slow; Guitar Swirl; Drum Room Flange; Synth Deep 12; Key
  Drift; Tape Flange (flanger mode).

### AS Tremolo (good)
- **Model on**: amp tremolo (bias and optical types), panning tremolo [U].
- **Add**: tempo sync first; an "Optical" uneven shape.
- **Presets**: Amp Slow; Amp Fast; Chop 1/8 (sync, new); Key Pan; Pad Drift.

### AS Imager (P9)
- **Model on**: mastering width section with correlation and per-band meters.
- **Lacks**: any meter, transparency at 100 %, widening of a mono source [ours].
- **Presets**: Low Mono Mid Wide; Drum Overheads Open; Guitar Bus Wide; Pad Wide;
  Mix Air Wide (high 115 %); Narrow for Vocal.

### AS Tuner (P9)
- **Model on**: the standard pitch corrector. [spec contents page / review, V1]
  Retune speed, flex tolerance, humanise (slower on held notes), natural vibrato,
  formant, key, scale, input type, and a pitch display with a change meter.
- **Lacks**: display; **Humanise** and **Tolerance**; formant [ours].
- **Presets**: Natural (80 ms, 70 %); Firm (30 ms); Hard Effect (0 ms, 100 %);
  Backing Tight (15 ms); Low Voice; High Voice.

### AS Vocal Balance (decide: replace)
- **Model on**: the spectral resonance suppressor. [spec, V2] Depth, sharpness,
  selectivity, soft/hard mode, attack, release, stereo link and mid/side,
  sensitivity curve with typed bands, **delta**, mix, and a live graph of the
  reduction.
- **Lacks**: it does not find resonances: +12 dB at 660 Hz is cut 0.0 dB [ours].
- **Do**: build **AS Resonance** (section 8); keep this as Vocal Glue's processor.

### AS De-Hum
- **Model on**: restoration practice; there is no classic unit. Priority is the
  review's defect (hum under playing is not removed).
- **Presets**: Guitar 60 Notch; Guitar 50 Notch; Bass Light; Vocal Room 60.

### AS Utility
- No reference needed. Hide stereo controls on mono, add meter and mute.
- **Presets**: Mono Check; Side Only (new); Polarity Flip; Gain Stage -18.

### AS Tone Match, AS Drum Match
- **Model on**: profiling amps and match EQs. The assistant is the product; the
  insert only plays its result. Needs a "no model" state, unity gain.
- No factory presets until captures or our own voices exist: a preset would
  otherwise promise a sound the empty plugin cannot make.

### AS Limiter, AS Mastering, AS Finisher, AS Track Finisher
- Plans in section 1. No new work proposed.

### Assistants (`plugins/analyze`)

| Assistant | Reference class | What to take from it [proposal unless marked] |
|---|---|---|
| Master | One-button mastering services | In `2026-12-27-mastering-tools.md`; reference file first, stop on a plateau |
| Mix Balance | Balance assistants that set levels by role; also the vocal rider | Propose **fader levels**; it moves none today [ours] |
| Vocal Glue | A vocal chain engineer | Show each step with its reason |
| Tone Match, Timbre, Guitar Rebuild | Match EQ and profilers | Start from the 3.2 voices as candidates before a neural fit |
| Drum Match | Sample-replacement tools | Offer replacement (AS Drum Trigger) when a match is refused |
| Sync Tracks | Multitrack drum alignment | Own definition exists; no reference change |
| Separate, Key, Beat, Guitar Layer | None is a studio unit | Nothing proposed |

The assistants themselves were not re-reviewed; statements marked [ours] come
from `2026-12-27-usability-eq-assist.md`.

## 7. Presets for the dynamics already in a plan

| Plugin | Presets [proposal] |
|---|---|
| AS Compressor | Vocal Even 3:1; Bass Hold 4:1; Kick Punch (30 ms attack); Snare Body; Acoustic Even; Bus 2:1 |
| AS-1176 | Vocal Forward 4:1; Snare Smack; Room Crush (all buttons, if offered); Bass Grip 8:1; Parallel Drums |
| AS-2A | Vocal Smooth; Bass Steady; Guitar Lead Hold; Backing Ride |
| AS-436 | Vocal Density; Drum Bus Pump; Bass Thick; Mix Slow |
| AS Bus Compressor | Mix Glue 2:1 (30 ms, auto); Drum Bus 4:1 (10 ms, 0.1 s); Parallel 10:1; Guitar Bus Glue |
| AS Tube EQ | Kick 60 Push-Pull (boost and cut together); Bass Round 100; Vocal Air 12 k; Mix Sheen 16 k; Snare 5 k |
| AS De-esser | Voice Low; Voice High; Bright Vocal; Cymbal Tame; Backing Group |
| AS Limiter | Drum Safe; Bass Peak; Bus Catch; Master -1 true peak |

## 8. Classic pieces we do not have

Names are proposals; the owner picks. Checked by listing `plugins/native`; no
BACKLOG line was found by a keyword search for them.

| Proposed | Reference class (research only) | Public facts | Why | Size, order |
|---|---|---|---|---|
| **AS Console EQ** | British three-band module | [spec, E2] High shelf +/-16 dB at 12 k; mid at 0.36, 0.7, 1.6, 3.2, 4.8, 7.2 k; low shelf +/-16 at 35, 60, 110, 220; high-pass 18 dB/oct at 50, 80, 160, 300 | The most used track EQ colour. EQ + our transformer | M, 1st |
| **AS Channel** | Large-format console strip | [spec, E3] Filters 20-500 Hz and 3-16 k; four bands 30-450, 200-2.5 k, 600-7 k, 1.5-16 k, +/-15 or +/-18 dB, Q 0.5-2.5 or 0.5-4; compressor 1:1-inf, attack 30 or 3 ms per 20 dB, release 0.1-4 s, soft or hard knee, log or linear release; expander-gate 0-40 dB, 1.5 ms or 100 us | One panel per track: gate, compressor, EQ, order switch. Mostly existing DSP | L, 2nd |
| **AS Drum Trigger** | Drum replacement | [review, X3] Layered samples, blend, leakage rejection, velocity, latency modes, MIDI out | Owner mixes metal; Drum Match refuses double kick. **Needs our own samples** | L, 3rd |
| **AS Micro Pitch** | Dual detune | [review, O4] Two voices, up to +/-50 cents, short delays, hard panned; rackmount origin | Standard vocal and guitar width. Beats mono Haas tricks | M, 4th |
| **AS Resonance** | Spectral suppressor | [spec, V2] section 6 | Replaces Vocal Balance; harsh guitars and cymbals | L, 5th |
| **AS Stepped EQ** | American discrete EQ | [review, E4] Four bands, seven frequencies each, +/-12 dB, bandwidth narrows as gain rises, outer bands peak or shelf | Drums and guitars; the Q law is the point | M |
| **AS Punch** | Digitally controlled analogue compressor | [review, X4] Attack 50 us-50 ms, release 0.05-3.5 s (20 s in the 10:1 optical mode), ratio-dependent curves, two distortion modes, all-buttons mode | The missing drum and vocal workhorse | M |
| **AS Air** | Fixed-band EQ with an ultra-high shelf | [spec, E5] Bands at 10, 40, 160, 650 Hz, shelf 2.5 k, +15/-4.5 dB; boost-only shelf 2.5, 5, 10, 15, 20, 40 k | Vocal and mix top without harshness | S-M |
| **AS Exciter** | Harmonic enhancer | [review, X5] High side tuned 600 Hz-5 kHz, low side 50-200 Hz, drive, mix | Takes EXC out of the Saturator, where it is inaudible | S-M |
| **AS Spring** | Studio and amp spring | [spec, R6] section 4 | Guitars, snare, dub; also inside AS Echo | M |
| **AS Rotary** | Rotating speaker | [spec, O5] split at 800 Hz; [review] horn about 48 and 400 rpm, drum about 40 and 340 | Organ, guitar, vocals | M |
| **AS Filter** | Ladder filter with envelope | [review, O6] cutoff over 8 octaves, resonance to oscillation, envelope to 5 octaves, 2 or 4 poles, smooth/fast | Creative; synths, drums | M |
| **AS Vocal Rider** | Automatic fader | [review, V3] Target, range min and max, attack fast or slow, idle level, writes automation | Fits our automation; natural companion to Mix Balance | M |
| **AS Doubler** | Tape double tracking | [U] | Could be a mode of Micro Pitch; do not make two products | - |

Not proposed: a vocoder, a guitar pedalboard as separate products (put boost,
tight and gate in AS Amp first), a convolution room reverb (needs a licensed
or recorded library).

## 9. Sources

Opened and read (document text): R1, R2, R3, R4, R6, D1, D2, D4, N1, B1, T1,
C1, E1, E2, E3, E5, X1. Read through a page-summary tool: T2, N3, V2. All
others are search-result summaries: treat as [review] even where the publisher
is the maker.

- [T1] Yeh, Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06: https://ccrma.stanford.edu/~dtyeh/papers/yeh06_dafx.pdf
- [T2] CAPS `ToneStack.cc`, GPL-3 or later: https://sources.debian.org/src/caps/0.9.23-1/ToneStack.cc/
- [N1] Morgan Amp Suite manual: https://images.equipboard.com/uploads/item/manual/129290/neural-dsp-morgan-amp-suite-manual.pdf
- [N2] Archetype manual (cabinet section): https://manuals.plus/m/132edabf945d495bfb96cc0fd753ee78ef2eceb97ce631517086dd2f313dbc1b
- [N3] Terms of use: https://www.tone3000.com/terms
- [B1] SVT-CL owner's manual, technical specifications: https://ampeg.com/pdf/SVTCL_OM.pdf
- [C1] Vintage 30 data sheet: https://www.farnell.com/datasheets/2623806.pdf
- [C2] G12M: https://celestion.com/productpdf.php?id=899
- [M1] SM57: https://www.shure.com/en-in/products/microphones/sm57
- [M2] R-121: https://media.sweetwater.com/store/media/r121_R-121cutsheet.pdf
- [M3] MD 421-II: https://www.sennheiser.com/globalassets/digizuite/41804-en-sp_1314_v1.0_md_421-ii_product_specification_en.pdf
- [M4] Placement: https://www.sweetwater.com/insync/how-to-mic-a-guitar-amplifier/ , https://blog.zzounds.com/2018/03/30/guitar-amp-microphone-placement/
- [R1] EMT 140 TS brochure, April 1971: https://www.barryrudolph.com/recall/manuals/emt140ts.pdf
- [R2] Lexicon 480L owner's manual, pp. 3-3 to 3-14: https://freeverb3-vst.sourceforge.io/doc/Lexicon/lexicon_480l.pdf
- [R3] Bricasti M7 manual, pp. 3-1 to 3-3: https://www.decibel.ch/upfiles/documents/M7-man-en.pdf
- [R4] RMX16 Expanded manual, appendix B: https://media.uaudio.com/support/manuals/dd/AMS%20RMX16%20Expanded%20Manual.pdf
- [R5] RMX 16 review: https://www.muzines.co.uk/articles/ams-rmx-16-digital-reverb/1337
- [R6] AKG BX-25E bulletin: https://www.barryrudolph.com/recall/manuals/akg_bx-25e_bx-25Ed_stereo_reverb.pdf ; older model: https://www.soundonsound.com/reviews/universal-audio-akg-bx20
- [R7] Chambers: https://help.uaudio.com/hc/en-us/articles/18741463946516-Capitol-Chambers-Manual , https://manualmachine.com/wavesaudio/abbeyroadchambers/6495279-user-guide
- [R8] Dattorro, JAES 45(9), 1997: https://aes2.org/publications/elibrary-page/?id=10160
- [R9] Abel, Berners, Greenblatt, "Parametric Spring Reverberation Effect", JAES 58(7/8), 2010 (citation from a search summary; not opened)
- [D1] RE-20 owner's manual, pp. 18-19: https://media.sweetwater.com/store/media/re-20_om.pdf
- [D2] RE-202 reference manual: https://www.adorama.com/col/productManuals/BSRE202.pdf
- [D3] Delay time of the original: https://soundgas.com/blogs/resources/whats-the-maximum-delay-time-of-a-roland-space-echo , https://help.uaudio.com/hc/en-us/articles/33538271334164-Roland-RE-201-Space-Echo-Manual
- [D4] EchoBoy Jr. manual, pp. 8-10: https://vintageking.com/cdn/shop/files/soundtoys_echoboy_jr_manual.pdf
- [D5] PCM 42: https://vintageking.com/products/lexicon-pcm-42-mono-digital-delay-4654-vintage
- [E1] Pro-Q 4 manual: https://www.barryrudolph.com/recall/manuals/fabfiltrer_proq4.pdf , https://www.fabfilter.com/help/pro-q/using/spectral-dynamics
- [E2] 1073LBEQ manual: https://vintageking.com/cdn/shop/files/neve-1073lbeq-manual.pdf
- [E3] Revival 4000 user guide V1.1, pp. 21-22: https://solidstatelogic.com/assets/uploads/downloads/Revival%204000%20User%20Guide%20V1.1.pdf
- [E4] 550B: https://www.sweetwater.com/store/detail/API550B , https://www.waves.com/api-550-or-api-560-the-differences-explained
- [E5] EQ4M user guide: https://vintageking.com/cdn/shop/files/Maag_Audio_EQ4M_User_Guide.pdf
- [K1] Studer A800 plug-in manual: https://help.uaudio.com/hc/en-us/articles/4419513099156-Studer-A800-Multichannel-Tape-Recorder-Manual
- [K2] Culture Vulture: https://www.soundonsound.com/reviews/thermionic-culture-culture-vulture , https://manualmachine.com/thermionicculture/vulture/7207816-users-manual
- [X1] Transient Designer TDx manual: https://images.equipboard.com/uploads/item/manual/85572/spl-tdx-transient-designer-manual.pdf ; circuit description: https://manualmachine.com/spl/transientdesigner2715/20203352-user-manual
- [X2] 120A: https://www.manualslib.com/manual/621048/Dbx-120a.html
- [X3] Trigger 2: https://www.sweetwater.com/insync/steven-slate-releases-trigger-2-0/
- [X4] Distressor EL8-X: https://www.zzounds.com/item--EMPEL8XDISTMOD
- [X5] Exciter and Big Bottom: https://cf3.zzounds.com/media/EXBB-500-Owners-Manual-efe27e5b1292a587e116d48450f31297.pdf , https://www.radioworld.com/?p=91116
- [O1] Dimension D: https://gearspace.com/board/gear.php?id=6396 , https://soundgas.com/products/roland-sdd-320-dimension-d-4
- [O2] CE-1: https://support.roland.com/hc/en-us/articles/201927539-CE-1-Technical-Specifications
- [O3] Phase 90, Bi-Phase: https://www.americanmusical.com/p/mxr-m101-phase-90-phaser-pedal , https://mu-tron.com/?p=247
- [O4] MicroPitch: https://www.guitarworld.com/reviews/eventide-micropitch-delay-review
- [O5] 122H/142H user guide: https://www.fullcompass.com/common/files/89102-122H142HUserGuide.pdf ; speeds: https://en.wikipedia.org/wiki/Leslie_speaker
- [O6] MF-101: https://www.fullcompass.com/common/files/86271-MF101SManual.pdf , https://www.vintagesynth.com/moog/mf-101-lowpass-filter
- [V1] Auto-Tune Pro: https://www.scribd.com/document/500660388/Auto-Tune-Pro-Manual , https://www.soundonsound.com/reviews/antares-auto-tune-pro
- [V2] soothe2 manual: https://oeksound.com/manuals/soothe2/
- [V3] Vocal Rider: https://manualmachine.com/wavesaudio/vocalrider/6485274-user-guide

## 10. Not determined, and one conflict

- **Rule conflict for the owner.** ADR-0011 section 5 forbids model numbers and
  hardware trade dress. The later owner rules in `design-faceplates.md`
  (2026-11-06, 2026-12-07) allow hardware-like panels and the names AS-2A,
  AS-1176 and AS-436. The task for this note again says no model names. The
  ADR has not been amended as far as its headings show. New names here avoid
  numbers; the three existing ones need one written decision.
- Whether our triode, pentode and transformer stages in series fit a CPU class
  as a full amp: not measured. It decides route 3.3 and is the first slice.
- Component values of sets B, C and D against real schematics.
- The original tape echo's head times; the subharmonic unit's band edges; the
  four-button chorus's rates; the compressor of [X4]'s curves.
- Any licence allowing redistribution of a guitar cabinet response pack.
- Faceplate traits marked [U] need a `visual-designer` look at public photos.
- Whether #1389's early taps colour a snare: needs a build and ears.
- Everything marked [ours] is the 2026-12-24 build; several defects have fixes
  merged or in integration that nobody has measured.
