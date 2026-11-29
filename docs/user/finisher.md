# Finisher and Finisher Track

## What they are

Sonora Finisher is the last insert of the Master. It listens to the mix in
24 bands and keeps it on a target: the tonal balance, the top end when the
mix is muffled, the width of the Side against the Mid per band, the L/R
balance and the peaks that stand over the programme. Sonora Finisher Track
is the same engine for one instrument, on its track, with a profile per
instrument.

Both are adaptive DSP built on Tonal Trim's blocks (ADR-0333), not a learned
model. Every correction is decided from the input alone (feed-forward), so
nothing hunts, and every one has a ceiling. What is beyond a ceiling is not
corrected harder: it becomes a tip telling you what to fix in the mix.

## Status

Both plug-ins are built, tested and installed with the native suite; the
browser lists Finisher under Dynamics and Finisher Track under EQ (from
their LV2 class). Each measured inside its CPU class (ADR-0011 section 3.5:
Finisher 71 us Live and 101 us High per 128-sample block against class D's
400 us; Finisher Track 53 us against class C's 150 us; figures and machine
in each `quality.json`). They have no dedicated faceplate yet: the generic
Insert panel and Tonal Trim's trim panel draw them. The tips engine is a
library with tests; no screen shows the tips yet. No stage has been judged
by ear: what is stated here was measured on synthetic signals.

## What each stage does, and its ceiling

| Stage | Does | Ceiling |
|---|---|---|
| Spectral balance | steers the 3 s average spectrum to the profile's target | Range, 6 dB at most per band |
| Open | a shelf from 3 kHz (full at 8 kHz) when the highs sit under the mids | the profile's air, 4 dB at most |
| Width (Finisher) | per band, moves the Side towards the profile's Side-over-Mid level | 3 dB per band; never a lift under 120 Hz |
| Ambience (Finisher) | lifts the Side above 300 Hz, where the room and reverb of a mix sit | 2 dB; no reverb is added |
| Balance (Finisher) | re-centres a mix that leans left or right | 3 dB, split between the channels |
| Dynamics | holds peaks that stand over the programme's own 3 s level | the profile's, 6 dB at most |
| Ceiling (Finisher) | look-ahead limiter after everything: nothing lifted leaves over it | the Ceiling control |

Spectral balance, Open and Width end in one linear-phase filter, so the
phase is untouched and L and R never shift against each other.

## Controls

| Control | Range | Default | Does |
|---|---|---|---|
| Amount | 0 to 100 % | 60 | scales the spectral correction |
| Range | 0.5 to 6 dB | 4 | the ceiling on any band's spectral correction |
| Speed | 0.5 to 4x | 1 | divides the time constants |
| Low limit, High limit | 30 Hz to 16 kHz | 30 / 16000 | bands outside are left alone (the profile has limits too) |
| Open | 0 to 100 % | 50 | how much air a muffled source gets |
| Dynamics | 0 to 100 % | 30 | scales the profile's compression ratio |
| Level match | off, on | off | with A/B, matches the processed level to the dry one |
| Target | Profile, File | Profile | File: the spectral target is the loaded target file |
| Profile | see below | first | what "balanced" means for this programme or instrument |
| Width | 0 to 100 % | 50 | Finisher only |
| Ambience | 0 to 100 % | 0 | Finisher only |
| Balance | 0 to 100 % | 100 | Finisher only |
| Ceiling on, Ceiling | on/off, -6 to 0 dB | on, -0.3 | Finisher only |
| Quality | Live, High | Live | Finisher only; applied when the engine re-prepares the insert |
| A/B (bypass) | | | processed against raw, latency-compensated |

Every amount at 0 (and the ceiling off) is the input, delayed by the latency.

## Profiles

Profiles are data files compiled into the plug-ins
(`plugins/native/finisher/data/profiles_master.json`, `profiles_track.json`):
a spectral target relative to pink noise, a Side-over-Mid target, band
limits, the air ceiling and the compressor's law.

- Finisher: Balanced, Warm, Bright, Acoustic, Electronic, Rock.
- Finisher Track: Vocal, Electric guitar, Acoustic guitar, Bass, Drums,
  Keys, Strings and pads.

The curves are starting values of ours, not fitted to any product or
recording and not yet checked against a set of reference mixes. The target
file slot takes the same JSON as Tonal Trim's (`{"bands_hz": [...], "db":
[...]}`), which the Master Assistant and a reference analysis write.

## Latency

Exact and reported to the engine, so delay compensation is sample-accurate.
At 48 kHz: Finisher Track 256 samples; Finisher 256 plus the ceiling's
look-ahead in Live and 1024 more in High. Quality changes the latency, so it
applies at the next prepare, never while playing.

## Meters and curves

Two curves of 24 points (what is applied; measured minus target) and eight
meters: input, output, gain reduction, L/R balance, width (Side over Mid),
muffled/open, saturation (share of bands at the Range ceiling) and trim RMS.

## Tips

The tips engine (`sonora/finisher/tips.h`) reads the master's telemetry and,
when the tracks carry a Finisher Track, theirs. It returns a short ordered
list, in English or Portuguese, each naming who, where and by about how
much, for example "Baixo 1 domina 60-150 Hz: reduza cerca de 2 dB ali" or
"Guitarra está abafado acima de 4 kHz: abra cerca de 2 dB". A master problem
is pinned on a track only when that track shows the same problem against
its own profile; otherwise the tip is about the mix. The rules are data
(`plugins/native/finisher/data/tips.json`).

## Limits

- It does not make a mix loud: use the limiter before it, and leave the
  Finisher's Ceiling as the safety net for what it lifts.
- Ambience does not add reverb.
- Finisher Track analyses the sum of its two channels: content that is only
  out of phase between L and R is not seen.
