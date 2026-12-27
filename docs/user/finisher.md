# Finisher and Finisher Track

Em português: [finisher.pt.md](finisher.pt.md).

> Being replaced (2026-12-27): both leave the plug-in list where AS Tonal Trim is
> installed. A session that has one opens and sounds as before. For new work use AS Tonal Trim on tracks
> and AS Mastering on the master.

## What they are

AS Finisher is the last insert of the Master. It listens to the mix in
24 bands and keeps it on a target: the tonal balance, the top end when the
mix is muffled, the width of the Side against the Mid per band, the L/R
balance and the peaks that stand over the programme. AS Track Finisher
is the same engine for one instrument, on its track, with a profile per
instrument.

Both are adaptive DSP built on Tonal Trim's blocks (ADR-0333), not a learned
model. Every correction is decided from the input alone, so nothing hunts,
and every one has a ceiling. What is beyond a ceiling is not corrected
harder: it becomes a tip telling you what to fix in the mix.

## How to use it

1. Put **Finisher** in the last insert slot of the Master, after the
   limiter. Pick the **Profile** nearest the music (Balanced if unsure).
2. Play the loudest section for ten seconds: the corrections settle over
   about three.
3. Compare with **A/B** (bypass). **Level match** is on by default: the
   output keeps the input's loudness, so the louder side does not win. (A/B
   match, below, is a second, manual level match for the A/B button.)
4. Read the meters: *Muffled / open* under zero means the top is short of
   the profile; *at range N/24* says how many bands sit at the Range, where
   the mix wants more than the Finisher gives; the two gain-reduction bars
   are the compressor (COMP) and the ceiling (CEIL), never added.
5. Open **Finisher tips** (the pill in the bottom-right corner). Fix what
   it lists in the mix, most pressing first, rather than raising Amount or
   Range. **Show** takes you to the strip and plug-in a tip is about.
6. For per-instrument advice, put **Finisher Track** on the tracks that
   matter (bass, lead vocal, guitars, drums bus) with the instrument's
   profile. The tips then name the track that causes a problem in the mix.
7. Leave **Ceiling on**. The Finisher is not the limiter and does not make
   a mix loud; the true-peak ceiling (default -1 dBTP) only catches what its
   own lifts add.

## What each stage does, and its ceiling

| Stage | Does | Ceiling |
|---|---|---|
| Spectral balance | steers the 3 s average spectrum to the profile's target | Range, 6 dB at most per band |
| Open | a shelf from 3 kHz (full at 8 kHz) when the highs sit under the mids | the profile's air, 4 dB at most |
| Width (Finisher) | per band, moves the Side towards the profile's Side-over-Mid level | 3 dB per band; never a lift under 120 Hz |
| Ambience (Finisher) | lifts the Side above 300 Hz, where the room and reverb of a mix sit | 2 dB |
| Balance (Finisher) | re-centres a mix that leans left or right | 3 dB, split between the channels |
| Dynamics | glue compressor: holds peaks that stand over the programme's own 3 s level; its detector does not hear below 80 Hz and it holds still under -60 dBFS | the profile's, 6 dB at most |
| Level match | a gain after the chain that keeps the output as loud as the input (BS.1770 short-term, K-weighted, 3 s) | at most 1 dB per second, +-6 dB |
| Ceiling (Finisher) | look-ahead true-peak (4x oversampled) safety net, the last stage, after everything | the True-peak ceiling control |

Spectral balance, Open and Width end in one linear-phase filter, so the
phase is untouched and L and R never shift against each other.

### Ambience adds no reverb

Ambience raises what is already in the Side of your mix above 300 Hz: the
rooms, the reverbs and the stereo returns you put there. It does not
generate reverberation, and it never will on the last insert of a master: a
reverb there puts every instrument of a finished mix in one new room, blurs
the low end and cannot be undone downstream. If the mix is dry, add reverb
on a send in the mix (AS Reverb), where each source gets its own amount;
then use Ambience for the last touch. On a mono mix Ambience does nothing,
because there is no Side to lift.

## Controls

| Control | Range | Default | Does |
|---|---|---|---|
| Amount | 0 to 100 % | 60 | scales the spectral correction |
| Range | 0.5 to 6 dB | 4 | the ceiling on any band's spectral correction |
| Speed | 0.5 to 4x | 1 | divides the time constants |
| Low limit, High limit | 30 Hz to 16 kHz | 30 / 16000 | bands outside are left alone (the profile has limits too) |
| Open | 0 to 100 % | 50 | how much air a muffled source gets |
| Dynamics | 0 to 100 % | 30 | scales the profile's compression ratio |
| A/B match | off, on | off | with A/B, matches the processed level to the dry one by mean power (a button-press comparison; Level match is the running one) |
| Level match | off, on | on (off in a state saved before it existed) | keeps the output's BS.1770 loudness at the input's |
| Target | Profile, File | Profile | File: the spectral target is the loaded target file |
| Profile | see below | first | what "balanced" means for this programme or instrument |
| Width | 0 to 100 % | 50 | Finisher only |
| Ambience | 0 to 100 % | 0 | Finisher only |
| Balance | 0 to 100 % | 100 | Finisher only |
| Ceiling on, True-peak ceiling | on/off, -3 to 0 dBTP | on, -1.0 | Finisher only. The old sample-peak Ceiling control is retired and no longer read |
| Quality | Live, High | Live | Finisher only; applied when the engine re-prepares the insert |
| A/B (bypass) | | | processed against raw, latency-compensated |

Every amount at 0 (and the ceiling off) is the input, delayed by the latency;
Level match then reads 0 dB and does nothing.

## Profiles

Profiles are data files compiled into the plug-ins
(`plugins/native/finisher/data/profiles_master.json`, `profiles_track.json`):
a spectral target relative to pink noise, a Side-over-Mid target, band
limits, the air ceiling and the compressor's law. Each names its source.

- **Finisher**: Balanced, Warm, Bright, Acoustic, Electronic, Rock. Each
  falls below pink noise from 100 Hz up by its own slope (dB per octave
  over 100 Hz to 10 kHz, re pink): Balanced -2.0, Rock -2.4, Bright -1.3,
  Acoustic -3.9, Warm -3.2, Electronic -1.6. They come from a corpus of
  102 Creative-Commons tracks measured in the Finisher's own bands, moved
  toward the loud half of it (`brain/research/modern-master-spectral-targets.md`);
  confidence is medium for Balanced, Rock and Bright and low for the other
  three, and a reference of your own (the target file) is the better
  answer when you have one. The contour keeps the shape in Pestana, Ma,
  Reiss, Barbosa and Black, "Spectral characteristics of popular commercial
  recordings 1950-2010" (AES 135th Convention, 2013): steeper above 4 kHz, a
  low cut around 60 Hz; above 8 kHz it is not re-fitted (the corpus is MP3).
  A test rebuilds the Balanced contour as noise and checks the Finisher
  leaves it alone. The low-end points, the width targets and the compressor
  laws are ours, and the six differ from one another by at least 0.5 dB rms
  in shape (a test holds that).
- **Finisher Track**: Vocal, Electric guitar, Acoustic guitar, Bass, Drums,
  Keys, Strings and pads. These curves are our own starting shapes, not
  taken from published data; only their band limits are checked (they hold
  each instrument's fundamentals).

The target file slot takes the same JSON as Tonal Trim's (`{"bands_hz":
[...], "db": [...]}`), which the Master Assistant and a reference analysis
write: use it when you want your own reference instead of a profile.

## Tips: what they mean

The tips are read from the meters and curves each Finisher publishes, twice
a second, and never change the mix by themselves. Each has who, where, and
when it applies, about how many dB.

| Tip | Means | Do |
|---|---|---|
| *X dominates 60-150 Hz: reduce about N dB* | the mix has too much there and track X shows the same excess against its own profile | cut X there, or lower it |
| *The low end is too heavy* (no track named) | too much there, and no track with a Finisher Track explains it | look at bass and kick; put Finisher Track on them to be told which |
| *X builds up at 180-450 Hz*, *X is harsh at 2-5 kHz* | an excess in the mud or harshness range | cut X there |
| *X is muffled above 4 kHz: open about N dB* | X is short of top end against its profile | brighten X; the Finisher is adding air meanwhile |
| *X is thin / lacks presence* | a range is short | add it on X |
| *The mix is narrow / very wide* | the Side sits far under, or close to, the Mid | pan, widen or raise stereo returns; or check mono and bring the centre forward |
| *The mix leans left / right by N dB* | one channel is louder over 3 s | move a panned part or level the sides |
| *Peaks stand far over the programme* | the compressor alone is holding 60 % of the deepest reduction a Finisher profile can ask for (2.4 dB) or more | compress the peaky tracks, not the master |
| *The Finisher is at its limit in N % of the bands* | the mix is far from the profile | fix the mix, or pick the profile that fits |
| *X is very uneven*, *X is far from its profile* | a track's own compressor (3.6 dB or more) or correction is working hard | compress or ride X; check its profile |

A tip stays three seconds after its cause goes, so the list does not
flicker. With no Finisher on the Master, only the tracks' own tips show.
The language follows the system's (Portuguese or English).

## Latency

Exact and reported to the engine, so delay compensation is sample-accurate.
At 48 kHz: Finisher Track 256 samples; Finisher 736 in Live (the 640 of the
filter, the ceiling's 72 samples of look-ahead and 24 of its true-peak
detector) and 1376 in High. Quality changes the latency, so the engine
starts the chain again with it beside the one playing and crossfades over,
within a second or so; while a take is open it waits for the take to end.

## Meters and curves

Four curves of 24 points (applied to the Mid; measured minus target; applied
to the Side; the target) and eight meters: gain reduction of the compressor
(COMP), input, output, L/R balance, width (Side over Mid), muffled/open,
gain reduction of the ceiling (CEIL) and trim RMS. COMP and CEIL are two
different things and are drawn as two bars, side by side, never summed; each
is on its own 0 to 12 dB scale. The share of bands at the Range ceiling is
not a meter: the panel counts it from the applied curve and the Range and
shows "at range N/24". It counts the curve the filter really applies,
Open's lift included, so a band that Open lifts out of its cut no longer counts
(earlier builds counted the spectral correction alone). The generic panel and Tonal Trim's trim panel draw
them; the rack faceplate has the two bars and the ceiling in dBTP.

## Limits

- **Not judged by ear.** Everything stated here was measured on synthetic
  signals. That a mix steered to a profile *sounds* right, that the default
  Amount and Open are tasteful, that the compressor is transparent on real
  programme: only listening can say, and nobody has listened yet.
- The master slopes come from a small corpus of free-licence tracks
  (102, MP3, mostly quieter than commercial masters), moved toward its
  loud half; the uncertainty is about 0.5 dB/octave and the Warm, Acoustic
  and Electronic values are judgements (low confidence). Above 8 kHz the
  contour is the older published shape, not re-fitted. Pick another profile,
  or load your own reference as the target file, when the result is not what
  you want; lossless references from the owner would re-tune these.
- The instrument profiles are starting shapes, not measurements.
- How far it moves the mix: a steady tonal error is corrected by Amount
  times the profile's tonal weight (0.75 to 0.9), within the Range. At the
  default 60 % that is about half the error; at 100 % about four fifths.
  On a bounce of ours the residual error against the profile fell by 26 to
  48 % at the defaults, depending on the profile.
- It does not make a mix loud. Use the limiter before it. It keeps the
  loudness it was given (Level match) and holds true peak; it never aims at
  a LUFS target (the limiter and the Master Assistant do, ADR-0172, ADR-0318).
- The ceiling is a true-peak safety net (4x oversampled, with a sinusoidal
  refinement of each peak), measured inside 0.1 dB of a 16x reference meter
  on noise and on an fs/4 sine at 45 degrees. It is not a mastering limiter:
  a mix that needs more than a few dB from it should be limited first.
- Ambience does not add reverb (above).
- Finisher Track analyses the sum of its two channels: content that is only
  out of phase between L and R is not seen.
- Tips name a track only when that track carries a Finisher Track.
