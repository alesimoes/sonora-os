// SPDX-License-Identifier: GPL-3.0-or-later
//
// The one-or-two sentence description a host shows for a plugin. It lives
// here, keyed by the descriptor's id, so the SDK's Descriptor (a contract
// every processor builds against) stays as it is. An id with no entry falls
// back to its category, which is what the hosts showed before.
//
// Our own words only: no brand, model number or artist name (ADR-0011 §5).
#pragma once

#include <cstring>

namespace sonora::native::format {

struct PluginText {
    const char* id;
    const char* text;
};

inline constexpr PluginText kPluginTexts[] = {
    {"org.sonora.air", "Fixed-band equaliser: broad bells at 10, 40, 160 and 650 Hz, a 2.5 kHz shelf and a boost-only air shelf from 2.5 to 40 kHz for an open top without harshness."},
    {"org.sonora.amp", "Guitar amplifier: preamp, tone stack and power stage with a built-in speaker cabinet."},
    {"org.sonora.cab", "Speaker cabinet and microphone simulation by impulse response, with a file loader for your own IRs."},
    {"org.sonora.bass_mono", "Bass mono: folds the low end of the stereo side toward the centre below a chosen frequency and keeps the width above it, with no latency; the sum of left and right never changes."},
    {"org.sonora.stereo_lock", "Stereo lock: measures the left/right balance and the correlation in six bands and corrects them slowly, evening out a louder side and narrowing a band whose correlation is below its target; it never widens, adds no latency, and with nothing to correct the level is unchanged."},
    {"org.sonora.channel", "Console channel strip: input, high and low pass, four band EQ, compressor and gate or expander, with the order chosen on the unit."},
    {"org.sonora.chorus", "Stereo chorus: a short modulated delay that thickens a signal with a gentle detune."},
    {"org.sonora.clip", "Peak clipper for the master, ahead of the limiter: shaves the loudest peaks with a soft knee and a ceiling, with a gain-reduction meter. Zero latency by default."},
    {"org.sonora.compressor", "Clean, transparent compressor with threshold, ratio, knee, attack, release and an optional side-chain."},
    {"org.sonora.console_eq", "Console equaliser: a driven transformer input, a high pass, and low, mid and high bands with stepped frequencies and a Q on each."},
    {"org.sonora.deesser", "De-esser: tames harsh sibilance on vocals at any track level, by cutting the band, everything above it, or the whole signal."},
    {"org.sonora.dehum", "Mains hum remover: finds the 50 or 60 Hz hum and every harmonic up to 8 kHz in the signal and subtracts it, leaving the notes alone. Zero latency."},
    {"org.sonora.delay", "Stereo delay with feedback, tone shaping on the repeats and tempo-synced times."},
    {"org.sonora.drumtrigger", "Drum trigger: finds each kick, snare or tom hit on a track and plays a hit of your own kit exactly on top of it, blended or in its place. Look-ahead latency is reported."},
    {"org.sonora.eq", "Parametric equaliser: shelves and bells with frequency, gain and Q, plus high and low cuts."},
    {"org.sonora.exciter", "Exciter: adds harmonics above a high frequency and below a low one, in parallel with the untouched signal, for air, presence and bass that small speakers can show. Zero latency by default."},
    {"org.sonora.fet", "Fast, aggressive compressor modelled on a solid-state FET gain stage; adds bite to drums and vocals."},
    {"org.sonora.finisher", "Master finisher: holds the spectrum on a target, corrects the stereo balance and ends in a look-ahead ceiling. Last in the master chain."},
    {"org.sonora.finisher_track", "Track finisher: the master finisher tuned for one instrument, with a profile per source (vocal, guitar, bass, drums, keys, strings)."},
    {"org.sonora.gate", "Noise gate and expander: closes on silence to remove bleed and noise between notes."},
    {"org.sonora.imager", "Stereo imager: sets the width of the low, mid and high bands separately, keeping the bass centred and mono-safe."},
    {"org.sonora.limiter", "Look-ahead peak limiter: raises the level up to a ceiling without letting the peaks through."},
    {"org.sonora.mastering", "Mastering console: EQ, compressor, saturation, width and limiter in one chain, with a loudness meter and auto-level."},
    {"org.sonora.mastering2", "Mastering: the whole mastering flow in fourteen stages, from the input check to a true-peak limiter, each with its own bypass, meter and controls."},
    {"org.sonora.mixbus", "Mix bus processor: a glue compressor with a stepped ratio and auto release, followed by console colour and width."},
    {"org.sonora.multiband", "Multiband compressor with three or four bands and a choice of minimum-phase or linear-phase crossovers."},
    {"org.sonora.opto", "Smooth, slow-reacting optical-style leveling compressor; well suited to vocals and bass."},
    {"org.sonora.passiveeq", "Passive-style equaliser in two racks: broad boost and cut at the ends, peak, dip and peak in the middle, and an optional iron-core output stage for weight."},
    {"org.sonora.phaser", "Phaser: a swept all-pass filter chain that adds moving notches and a swirling stereo motion."},
    {"org.sonora.punch", "Digitally controlled analogue-style compressor: very fast to slow timing, curves that change with the ratio, an optical-style ratio, all buttons and two distortion colours."},
    {"org.sonora.resonance", "Resonance suppressor: finds the ringing and harsh frequencies that stand out of a cymbal, a voice or a mix, and lowers only those and only while they last, at any level. Linear-phase, with reported latency."},
    {"org.sonora.reverb", "Algorithmic reverb with pre-delay, decay, damping and size, from small rooms to long halls."},
    {"org.sonora.root", "Root boost: raises the fundamental of the note a guitar is playing and moves with it, from a note map written as automation, or adds a tone there. Optional tail, ducking by a key and a limit. Zero latency."},
    {"org.sonora.rotary", "Rotating speaker: a horn and a drum split at 800 Hz, with slow, fast and brake speeds, spin-up and coast-down, and mono-safe microphones."},
    {"org.sonora.saturator", "Saturator: adds harmonic warmth and gentle level control, from light colour to heavy drive."},
    {"org.sonora.stepped_eq", "Four-band equaliser with stepped frequencies and a bandwidth that narrows as the gain rises; the low and high bands are shelf or peak and can hold a fixed Q."},
    {"org.sonora.spring", "Spring reverb: a studio pair of springs or a guitar amplifier's tank, with the drip of a real spring, low cut, pre-delay and a mono-safe return. No latency."},
    {"org.sonora.vocal_rider", "Vocal rider: an automatic fader that moves a voice toward a target level within a range, and leaves silence and breaths where they are. No latency."},
    {"org.sonora.sub", "Sub-harmonic generator: tracks the bass note and adds a pure sine one octave below it, with range, level, low-pass and a listen solo. Zero latency."},
        {"org.sonora.tape", "Tape machine: saturation and head bump at 7.5, 15 or 30 in/s with NAB or IEC equalisation, plus optional wow and flutter."},
    {"org.sonora.tonaltrim", "Adaptive equaliser for the master: trims tonal build-ups it measures, with a level-matched A/B. Linear-phase, with reported latency."},
    {"org.sonora.tonematch", "Guitar tone match: runs a fitted neural amp model with gate, gain and cabinet stage to match a reference tone."},
    {"org.sonora.tonematch_drum", "Kick and snare tone match: shapes the transient and tone of a drum to a reference with a fitted neural timbre model."},
    {"org.sonora.transformer", "Audio transformer colour: low-end thickening and soft saturation from an iron-core stage."},
    {"org.sonora.transient", "Transient shaper: raises or lowers the attack and the sustain independently of the signal level."},
    {"org.sonora.micro_pitch", "Micro pitch: two copies a few cents up and down with short delays, left and right, or a doubler with drifting time; mono safe."},
    {"org.sonora.filter", "Resonant ladder low-pass filter: cutoff, resonance up to self-oscillation, an envelope that opens or closes it up to five octaves, 2 or 4 poles and drive."},
    {"org.sonora.tremolo", "Tremolo: periodic level modulation with rate, depth, shape and optional stereo auto-pan."},
    {"org.sonora.tube", "Triode tube stage: warm even-order harmonics and soft clipping as the drive rises."},
    {"org.sonora.tubeneural", "Tube drive captured by a neural network trained on our own triode stage. Needs no files or model folder."},
    {"org.sonora.tuner", "Vocal pitch corrector: detects the pitch and snaps it to a chosen key and scale, with adjustable speed."},
    {"org.sonora.utility", "Utility: gain, polarity per channel, left/right swap, balance, mid/side width, mono sum and a DC blocker."},
    {"org.sonora.varimu", "Variable-mu tube-style compressor: slow, gentle gain reduction for gluing buses and the master."},
    {"org.sonora.vocal_balance", "Dynamic resonance suppressor for vocals: three to five bands that cut only the resonances standing over the surrounding level."},
};

// The description for a descriptor id, or `fallback` when none is written.
inline const char* plugin_description(const char* id, const char* fallback) {
    for (const PluginText& t : kPluginTexts) {
        if (std::strcmp(t.id, id) == 0) return t.text;
    }
    return fallback;
}

}  // namespace sonora::native::format
