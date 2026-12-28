# Classic guitar heads and cabinets (desk research, 2026-12-27)

Input to plan `planning/plans/native-classic-heads.md`. Real product and artist names appear here
as provenance only (ADR-0011 section 5); none goes into code, UI, assets or presets.

Nothing here was measured by us. "Manual" and "datasheet" are what the maker states; "interview"
is what a player or writer says; "secondary" is a gear database, forum or retailer. Secondary
claims are leads, not facts.

## 1. Who used what

| Who, era | Heads | Cabinets / speakers | Strength and source |
|---|---|---|---|
| Gojira, early | Marshall Valvestate (solid state), then Mesa Rectifiers, then Peavey 5150 | not named | interview, no album dates [G1] |
| Gojira, c. 2011 on (L'Enfant Sauvage dating is our inference from "5-6 years") | EVH 5150 III, later the Stealth and EL34 heads; EVH chosen for Magma | EVH cabinets live; a 150 W 12 in speaker in an isolation box (Andreu) | interview [G1][G2][G3] |
| Gojira, From Mars to Sirius / The Way of All Flesh | **not confirmed** | **not confirmed** | - |
| Slipknot, debut (1999) | Thomson: Rocktron preamp into Mesa 295 power amp. Root: Mesa DC-10 and a modified Laney (Brainard's) | Carvin 4x12 (secondary) | interview [S1], secondary [S2] |
| Slipknot, Iowa (2001) | Thomson: VHT Pitbull Ultra Lead. Root: **sources disagree** (Peavey 5150 + Laney per a forum quoting a 2001 magazine; Rivera per a gear database) | Carvin 4x12 (secondary) | [S1][S3][S4] |
| Slipknot, later / live 2015 | Rivera KR-7 (Thomson), Orange Rockerverb 100 (Root); Bogner, Diezel, Rivera in studios | Orange 4x12 with Vintage 30 in isolation (Root); 1x12 iso with G12K-100 (Thomson) | interview [S1], rig rundown [S5] |
| Green Day, Dookie (1994) | 1971 Marshall Super Lead 100 W with a cascade ("Dookie") mod | **not confirmed** | interview/journalism [D1][D2] |
| Green Day, American Idiot (2004) | modded Marshall with an extra gain stage; 50 W Park 75 with the same idea; tweed Fender Tremolux cleans | **not confirmed** | interview [D3] |
| Foo Fighters, The Colour and the Shape (1997) | Fender ToneMaster, Marshall Super Bass, Vox AC30, others: **conflicting, weak** (the page itself returned 403; search summary only) | not confirmed | secondary [F1] |
| Foo Fighters, Wasting Light (2011) | Fender Tonemaster (Grohl), Vox AC30 and some Marshall (Shiflett), Audio Kitchen, Roland JC120 (Smear); Peavey 6505 among the rehearsal/tracking banks | not named; mics SM7, SM57, R-121, BK5 | studio journalism [F2][F3] |
| Foo Fighters, Shiflett live | Friedman BE-100 (Marshall-derived) and Vox AC30 | matching 4x12s | rig rundown [F4] |

## 2. Head circuit facts

Published schematics exist for all five, but **this pass did not read any schematic**: the table
holds what manuals, one analysis page and the free tone-stack library state. Stage-by-stage
values are slice R work (plan section 11).

### Tone-stack values
From Guitarix's `tonestacks.lib` (LGPL-2.1-or-later) [C1]: treble pot, bass pot, middle pot,
slope resistor; treble, bass, middle capacitors.

| Set | R1 | R2 | R3 | R4 | C1 | C2 | C3 | Note |
|---|---|---|---|---|---|---|---|---|
| Marshall 2203 | 220k | 1M | 22k | 33k | 470p | 22n | 22n | equals our `kStackCrown` |
| Marshall 1967 Major | 250k | 1M | 25k | 33k | 500p | 22n | 22n | nearest listed to a 1959; **the 1959's own values not confirmed** |
| Vox AC30 | 1M | 1M | 10k | 100k | 50p | 22n | 22n | the file says "R3 is fixed (circuit differs anyway)": the top-boost stack is two controls |
| Soldano SLO-100 | 250k | 1M | 25k | 47k | 470p | 20n | 20n | the lineage forums attribute to the high-gain heads; not a substitute |

The library's `mesa` entry is the Mesa **Mark**, not the Rectifier, and its `peavey` entry is a
small combo (C20), not the 5150. Neither may be used for those heads.

### Marshall 1959 and 2203 [M1]
- Preamp: bright channel cathode 2.7k with 0.68 uF, coupling 2.2 nF; normal channel 820 R with
  330 uF, 22 nF. Mixer resistors 470k with 470 pF across (100 to 470 pF seen).
- 2203 adds a cold clipper: 10k unbypassed cathode. Then an 820 R stage, a cathode follower and
  the stack (slope 33k to 56k). Master before the long-tailed-pair phase inverter.
- Power: EL34 (two at 50 W, four at 100 W), solid-state rectifier, 1k screen resistors, negative
  feedback 100k from the 4 ohm tap, presence 22k pot with 4.7k and 0.1 uF (early amps: 5k pot).
- Dookie mod: the two channels in series so one feeds the other [D2]; the studio builder's
  version is said to be bassier with less treble [D1]. **Its values are not published.**
- Not confirmed: plate voltages, plate resistors (they are in the schematic images).

### Peavey 5150 / 6505 (owner's manual [P1])
- Five 12AX7, four 6L6GC, 120 W; fixed bias [P2].
- Two channels, each pre gain and post gain; rhythm has bright and crunch switches; one shared
  three-band EQ; high and low inputs.
- Power amp: **presence +10 dB at 2 kHz, resonance +10 dB at the cabinet's resonance** (stated
  figures: usable as test targets).
- Not confirmed: stage values, tone-stack values, the often repeated 39k cold clipper (forum).
  The EVH 5150 III is a different amp (three channels, 6L6 or EL34 versions [G4]); not modelled.

### Mesa Dual Rectifier (90s two-channel manual [R1])
- Four 6L6 (bias switch for EL34), 100 W; silicon or tube (5U4) rectifier selectable; fixed bias.
- Per channel gain, treble, mid, bass, presence, master; Vintage and Modern modes.
- **Modern mode removes the power amp's negative feedback**; presence then does little as a
  feedback control. Vintage keeps it.
- Not confirmed: stage and tone-stack values. A public stage-by-stage analysis exists [R2].

### Vox AC30 top boost [V1][V2]
- Four EL84, cathode biased, no negative feedback in the output stage.
- Top boost: treble and bass, 1M log, driven by a cathode follower; a cut control at the phase
  inverter; bright channel 100 pF bright capacitor (more than 8 dB at 10 kHz at half volume).
- **Disagreement:** the EL84 shared cathode resistor is 47, 50 or 82 ohm by source and year.
- Not confirmed: cut-control values, supply voltage.

## 3. Cabinets

| Cabinet | Speakers | Enclosure and size | Source |
|---|---|---|---|
| Marshall 1960A / B | 4 x G12T-75 (16 ohm each), 300 W; 16/4 ohm mono, 8 stereo | 770 x 755 x 365 mm, about 36.5 kg; angled / straight | maker page, retailers [K1][K2] |
| Marshall 1960AX (vintage) | 4 x G12M Greenback 25 W | **cabinet not confirmed** (from general knowledge only) | - |
| Mesa Rectifier 4x12 | 4 x Vintage 30, 240 W, 8 ohm mono / 4 stereo | closed, birch; 835 x 765 x 362 mm (standard, retailer conversion) | retailers [K3] |
| EVH 5150 III 100S 4x12 | 4 x G12 EVH 20 W, 100 W, 16 ohm | closed, birch, straight | maker/retailer [K4]; dimensions disagree between retailers |
| Vox AC30 (combo) | 2 x Alnico Blue 15 W | open back | **not confirmed** for the cabinet; speaker yes [K8]. Two speakers, not four |
| Orange PPC412 | 4 x Vintage 30 | **size not researched** | [S5] |
| Carvin 412VA | 4 x BR100 | **not researched** | [S2] |

**No cabinet's frequency response is published** by these sources. What exists is the speaker's.

### Speakers (maker figures, 12 in)

| Speaker | W | Magnet | Impedance | Fs | Range | Sensitivity | Source |
|---|---|---|---|---|---|---|---|
| G12T-75 | 75 | ceramic, 35 oz | 8 or 16 | 85 Hz | 80 Hz - 5 kHz | 97 dB | [K5] |
| Vintage 30 | 60 | ceramic, 50 oz | 8 or 16 | 75 Hz | 70 Hz - 5 kHz | 100 dB | [K6] |
| G12M Greenback | 25 | ceramic, 35 oz | 8 or 16 | 75 Hz | 75 Hz - 5 kHz | 98 dB | [K7] |
| Blue | 15 | alnico | 8 or 15 | 75 Hz (maker page) | 75 Hz - 5 kHz | 100 dB | [K8] |
| G12 EVH | 20 | **not confirmed** | **not confirmed** | **not confirmed** | **not confirmed** | **not confirmed** | - |

Makers print response graphs. We do not trace or digitise them into the product: our curve is the
computed response of our own model. (Superseded by ADR-0417 section 5: a curve may be entered as at most
sixteen points read by eye, with source and reading error. No sheet, picture or dense trace is stored.)

Read this way on 2026-12-27; each file in `plugins/native/cab/src/speakers` says more:

| Our speaker | Class | Curve | Reading error |
|---|---|---|---|
| broad 75 | G12T-75 | 16 points off the 8 ohm plot [K5] | 1 dB, 3 % in frequency |
| warm 25 | G12M | 16 points off the 8 ohm graph, T1221 [K7] | 1 dB, 5 %; 3 dB above 5 kHz |
| tight 20 | G12 EVH | 16 points off the 8 ohm graph, T5658 (maker's page) | 1 dB, 5 %; 3 dB above 5 kHz |
| forward 60, bell 15, solid 100 | Vintage 30 [K6], Blue [K8], G12K-100 | **our own shape**, held to the stated range | not read |

No maker states Qts, Vas, cone size or break-up for any of the six: assumed in the files.

## 4. Microphones

| Class | Reference | Published range | Source |
|---|---|---|---|
| small dynamic | SM57 | 40 Hz - 15 kHz | [N1] |
| ribbon, figure 8 | R-121 | 30 Hz - 15 kHz, +/-3 dB | [N2] |
| large dynamic | MD 421 | 30 Hz - 17 kHz | [N3] |
| large condenser | U 87 Ai | 20 Hz - 20 kHz | [N5] |

The owner chose the U 87 Ai in place of the AT4050 (2026-12-27). On-axis curves, sixteen points each, read by
eye on 2026-12-27; none is measured by us:

| Our microphone | Read from | Pattern | Distance of the curve | Reading error |
|---|---|---|---|---|
| dynamic | data sheet, on-axis graph [N1] | cardioid (stated) | not stated; 0.6 m assumed | 0.7 dB, 5 % in frequency, more in the top octave |
| ribbon | data sheet and manual [N2] | figure of eight (stated) | not stated; 1.83 m assumed | 0.7 dB, up to a third of an octave: marked doubtful |
| large dynamic | product specification V1.1, page 2, bass switch at "music" | cardioid (stated) | not stated; 1 m assumed | 0.5 dB, 1.5 dB above 15 kHz; nothing claimed under 40 Hz |
| condenser | operating manual, page 10, cardioid, low cut off [N5] | cardioid | not stated; 1 m assumed | 0.3 dB; the manual's own tolerance is 2 dB |

Positions: toward the dust cap is brighter, toward the surround darker; close miking 3 to 5 cm;
distance loses proximity lows and adds room; 45 degrees off axis softens [N4]. These are
practitioner advice, not measurements. No free, quantitative position data was found.

## 5. What AS Amp and AS Cab already do (branch integration/2026-12-27, read, not built)

- AS Amp (`plugins/native/amp`, ADR-0392): `voice` = Capture, Glass, Tweed, Crown, Molten. Each
  voice is a table (`src/voice_spec.cpp`): 2 to 4 triode stages solved from Koren's laws, one of
  four tone-stack sets (`common/dsp/tone_stack`), a push-pull pair (beam tetrode or pentode) on a
  sagging supply. Presence and Depth are two shelves before the power stage, not a feedback loop.
  Gain, Bass, Middle, Treble, Presence, Depth, Master, Sag, Bright, Tight, Gate. One faceplate for
  all voices. CPU not measured.
- AS Cab (`plugins/native/cab`): Own (file or built-in) plus 1x12 open, 2x12 open, 4x10 open,
  4x12 closed vintage, 4x12 closed modern, 8x10; mics dynamic, ribbon, large dynamic; positions
  cap, cap edge, cone; low and high cut. Responses are eight filters and two reflections each,
  figures chosen by us ("a voicing choice"), not derived from any speaker's data. No drawing of
  the cabinet, no response curve in the editor, no distance.

## Sources
- [G1] https://geargods.net/rigged/i-wanted-to-be-a-fireman-an-interview-with-gojiras-joe-duplantier/
- [G2] https://www.guitarworld.com/features/gojira-joe-duplantier-fortitude
- [G3] https://www.musicradar.com/news/guitars/gojiras-joe-duplantier-talks-magma-guitar-gear-and-building-his-new-york-studio-641577
- [G4] https://www.evhgear.com/gear/amplifiers/head/5150iiis-100w-el34-head/2250260000
- [S1] https://www.musicradar.com/news/guitars/slipknots-mick-thomson-and-jim-root-talk-gear-tone-and-being-flat-broke-580682
- [S2] https://equipboard.com/albums/slipknot-slipknot
- [S3] https://equipboard.com/albums/slipknot-iowa
- [S4] https://www.rig-talk.com/forum/threads/slipknot-rig-for-iowa-album-recording.138298/ (403 on fetch; search summary only)
- [S5] https://www.premierguitar.com/videos/rig-rundown/slipknot
- [D1] https://www.guitarworld.com/gear/guitar-amp-heads/the-real-story-behind-green-days-iconic-dookie-tone
- [D2] https://www.groundguitar.com/billie-joe-armstrong-guitars-and-gear/billie-joe-armstrongs-marshall-1959slp-pete-w-bradshaw-gain-mod/
- [D3] https://www.guitarworld.com/features/green-day-billie-joe-armstrong-on-the-making-of-american-idiot
- [F1] https://guitar.com/features/artist-rigs/the-guitar-gear-used-on-the-foo-fighters-the-colour-and-the-shape/
- [F2] https://www.soundonsound.com/people/foo-fighters-recording-wasting-light
- [F3] https://www.guitarworld.com/features/interview-foo-fighters-discuss-their-heavy-2011-album-wasting-light
- [F4] https://www.premierguitar.com/videos/rig-rundown/chris-shiflett-2024
- [C1] https://github.com/grame-cncm/faustlibraries/blob/master/tonestacks.lib
- [M1] https://robrobinette.com/How_the_Marshall_JCM800_Works.htm
- [P1] https://assets.peavey.com/literature/manuals/6505_english.pdf
- [P2] https://en.wikipedia.org/wiki/Peavey_5150
- [R1] https://mesa-boogie.imgix.net/137154_90s-Dual-Rectifier_241105.pdf
- [R2] https://warpedmusician.wordpress.com/2015/11/25/channels-2-and-3-part-1-mesa-rectifier-design-concepts/
- [V1] https://www.ampbooks.com/mobile/classic-circuits/vox-ac30/
- [V2] https://www.voxac30.org.uk/vox_ac30_top_boost_circuit.html
- [K1] https://www.marshall.com/us/en/product/1960a-4x12-angled-cabinet?pid=1007269
- [K2] https://soniccircus.com/product/marshall-1960a-cabinet/
- [K3] https://www.sweetwater.com/store/detail/RectCab412ST--mesa-boogie-rectifier-standard-4x12-inch-240-watt-4x12-inch-straight-extension-cabinet
- [K4] https://www.evhgear.com/gear/amplifiers/cabinet/5150iii-100s-4-x12-cabinet
- [K5] https://celestion.com/product/g12t-75/
- [K6] https://celestion.com/product/vintage-30/
- [K7] https://celestion.com/product/g12m-greenback/
- [K8] https://celestion.com/product/celestion-blue/
- [N1] https://collegeofsanmateo.edu/theatre/docs/sm57_specsheet.pdf
- [N2] https://www.royerlabs.com/r-121
- [N3] https://en.wikipedia.org/wiki/Sennheiser_MD_421
- [N5] Neumann, U 87 Ai operating manual, page 10 (address not recorded by the reader)
- [N4] https://www.sweetwater.com/insync/top-10-tips-miking-amp-cabinets/
