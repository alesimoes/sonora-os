// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Phase 2 drummer (brain/research/sync-tracks-validation.md, "Phase 2"):
// a kit as separate tracks (kick, snare, hat, two toms, an overhead hearing
// all of them 2.5 ms late plus cymbal bursts of tau 600 ms), a tempo curve,
// human(s, 2 ms) scatter, backbeat pattern, and the modifiers fill, double,
// break and runover. Hand-rolled PRNG (sync_synth::Rng), so every compiler
// sees the same signals. The truth is every note's beat position and time.
#pragma once

#include <cmath>
#include <functional>
#include <string>
#include <vector>

#include "sync_synth.h"

namespace drum_synth {

using sync_synth::kPi;
using sync_synth::kRate;
using sync_synth::Rng;

enum Drum { kKick = 0, kSnare, kHat, kTom1, kTom2, kCymbal, kDrums };

struct DrumNote {
    Drum drum = kKick;
    double pos = 0.0;    // beat position from bar 1's downbeat (0), sixteenths as .25
    double time = 0.0;   // where it sounds, frames (whole)
    double level = 1.0;
};

struct Song {
    std::vector<double> beats;  // the true beat times, frames, one per beat position 0..
    std::vector<DrumNote> notes;
    int bars = 32;
    // The true time of a beat position (sixteenths interpolate inside a beat).
    double at(double pos) const {
        const int k = std::max(0, std::min(int(beats.size()) - 2, int(std::floor(pos))));
        return beats[std::size_t(k)] + (pos - k) * (beats[std::size_t(k) + 1] - beats[std::size_t(k)]);
    }
};

// Beat times from a bpm per beat index, starting at `first_s`.
inline std::vector<double> curve_beats(int n, const std::function<double(int)>& bpm, double first_s = 1.0) {
    std::vector<double> b;
    double t = first_s * kRate;
    for (int k = 0; k < n; ++k) {
        b.push_back(std::round(t));
        t += 60.0 * kRate / bpm(k);
    }
    return b;
}

// Kick on 1 and 3, snare on 2 and 4, hats on eighths, a cymbal on 1 and 3.
inline Song backbeat(const std::vector<double>& beats, int bars, bool tom_groove = false) {
    Song s;
    s.beats = beats;
    s.bars = bars;
    for (int bar = 0; bar < bars; ++bar)
        for (int b = 0; b < 4; ++b) {
            const double p = bar * 4 + b;
            s.notes.push_back({b % 2 == 0 ? kKick : kSnare, p, 0.0, 1.0});
            s.notes.push_back({kHat, p, 0.0, 1.0});
            s.notes.push_back({kHat, p + 0.5, 0.0, 0.7});
            if (b % 2 == 0) s.notes.push_back({kCymbal, p, 0.0, 1.0});  // ride wash: the overheads never go dry
            if (tom_groove && b == 3) {
                s.notes.push_back({kTom1, p + 0.5, 0.0, 0.9});
                s.notes.push_back({kTom2, p + 0.75, 0.0, 0.9});
            }
        }
    return s;
}

inline void remove_if(Song& s, const std::function<bool(const DrumNote&)>& f) {
    std::vector<DrumNote> keep;
    for (const auto& n : s.notes)
        if (!f(n)) keep.push_back(n);
    s.notes.swap(keep);
}

// fill(bar): the bar's last two beats become snare and tom sixteenths,
// accents on the eighths, ghost snares 14 dB down on the others. Bars 1-based.
inline void fill(Song& s, int bar) {
    const double a = (bar - 1) * 4 + 2.0, b = (bar - 1) * 4 + 4.0;
    remove_if(s, [&](const DrumNote& n) { return n.pos >= a && n.pos < b && n.drum != kHat; });
    for (int i = 0; i < 8; ++i) {
        const double p = a + 0.25 * i;
        if (i % 2 == 1) s.notes.push_back({kSnare, p, 0.0, 0.2});  // ghost, -14 dB
        else if (i % 4 == 0) s.notes.push_back({kSnare, p, 0.0, 1.0});
        else s.notes.push_back({i < 4 ? kTom1 : kTom2, p, 0.0, 1.0});
    }
}

// double(bars): kicks on every sixteenth of bars [first, last].
inline void double_kick(Song& s, int first, int last) {
    for (int bar = first; bar <= last; ++bar)
        for (int i = 0; i < 16; ++i) {
            const double p = (bar - 1) * 4 + 0.25 * i;
            if (i % 8 == 0) continue;  // the kicks on 1 and 3 are there already
            s.notes.push_back({kKick, p, 0.0, i % 4 == 0 ? 1.0 : 0.8});
        }
}

// break: the kit silent in bars [first, last].
inline void kit_break(Song& s, int first, int last) {
    const double a = (first - 1) * 4.0, b = last * 4.0;
    remove_if(s, [&](const DrumNote& n) { return n.pos >= a && n.pos < b; });
}

// Places every note: time = true beat time + the beat's offset N(0, s) +
// the note's N(0, sd_note), whole frames. Notes at one beat position share
// the beat offset (the drummer's hands and feet move together).
inline void human(Song& s, double s_ms, double sd_note_ms, std::uint64_t seed) {
    Rng g(seed);
    std::vector<double> beat_off(s.beats.size() * 4 + 8, 0.0);
    for (double& o : beat_off) o = g.normal() * s_ms * kRate / 1000.0;
    for (auto& n : s.notes) {
        const std::size_t slot = std::size_t(std::max(0.0, std::round(n.pos * 4.0)));
        n.time = std::round(s.at(n.pos) + beat_off[std::min(slot, beat_off.size() - 1)] + g.normal() * sd_note_ms * kRate / 1000.0);
    }
}

// After human(): one kick moved early by `ms` (bar, beat 1-based).
inline void runover(Song& s, int bar, int beat, double ms) {
    const double p = (bar - 1) * 4 + (beat - 1);
    for (auto& n : s.notes)
        if (n.drum == kKick && std::fabs(n.pos - p) < 1e-9) n.time -= std::round(ms * kRate / 1000.0);
}

// ---- rendering ----

inline void add(std::vector<float>& x, std::int64_t i, double v) {
    if (i >= 0 && i < std::int64_t(x.size())) x[std::size_t(i)] += float(v);
}

inline void render_note(std::vector<float>& x, const DrumNote& n, Rng& g, double gain, double delay) {
    const std::int64_t a = std::int64_t(n.time + delay);
    double tau = 0.1, ph = 0.0, prev = 0.0, prev2 = 0.0, lp = 0.0;
    switch (n.drum) {
    case kKick: tau = 0.18; break;
    case kSnare: tau = 0.08; break;
    case kHat: tau = 0.03; break;
    case kTom1: case kTom2: tau = 0.25; break;
    case kCymbal: tau = 0.6; break;
    default: break;
    }
    const std::int64_t len = std::int64_t(5.0 * tau * kRate);
    const double lp_k = 1.0 - std::exp(-2.0 * kPi * 3000.0 / kRate);
    for (std::int64_t i = 0; i < len; ++i) {
        const double t = double(i) / kRate;
        const double env = std::min(1.0, t / 0.001) * std::exp(-t / tau);
        const double w = g.symmetric();
        double v = 0.0;
        switch (n.drum) {
        case kKick:  // a pitch sweep 120 -> 50 Hz with a short click
            ph += 2.0 * kPi * (50.0 + 70.0 * std::exp(-t / 0.03)) / kRate;
            v = 0.9 * std::sin(ph) + (t < 0.002 ? 0.3 * w : 0.0);
            break;
        case kSnare:  // a 190 Hz body and wires low-passed at 3 kHz
            lp += lp_k * (w - lp);
            ph += 2.0 * kPi * 190.0 / kRate;
            v = 0.5 * std::sin(ph) * std::exp(-t / 0.05) / std::exp(-t / tau) + 2.2 * lp;
            break;
        case kHat: case kCymbal:  // the second difference of noise: energy near the top
            v = 0.5 * (w - 2.0 * prev + prev2);
            prev2 = prev, prev = w;
            break;
        case kTom1: case kTom2:
            ph += 2.0 * kPi * (n.drum == kTom1 ? 160.0 : 120.0) / kRate;
            v = 0.9 * std::sin(ph) + (t < 0.002 ? 0.2 * w : 0.0);
            break;
        default: break;
        }
        add(x, a + i, gain * n.level * env * v);
    }
}

struct KitTracks {
    std::vector<std::vector<float>> tracks;  // indexed by Drum; kCymbal is the overhead
};

// Renders the kit's close mics (cymbals only reach the overhead). `with`
// selects which tracks are rendered (others stay empty).
inline KitTracks render_kit(const Song& s, std::uint64_t seed, const std::vector<Drum>& with) {
    KitTracks k;
    const double seconds = s.beats.back() / kRate + 3.0;
    k.tracks.assign(kDrums, std::vector<float>());
    for (Drum d : with) k.tracks[std::size_t(d)].assign(std::size_t(seconds * kRate), 0.0f);
    Rng g(seed);
    const double oh_delay = std::round(0.0025 * kRate);
    const bool overhead = !k.tracks[kCymbal].empty();
    for (const auto& n : s.notes) {
        const double gain = n.drum == kHat ? 0.25 : 0.5;
        if (n.drum != kCymbal && !k.tracks[std::size_t(n.drum)].empty()) render_note(k.tracks[std::size_t(n.drum)], n, g, gain, 0.0);
        if (overhead) render_note(k.tracks[kCymbal], n, g, n.drum == kCymbal ? 0.4 : 0.15, oh_delay);
    }
    return k;
}

inline const char* drum_name(Drum d) {
    static const char* names[] = {"kick", "snare", "hat", "tom 1", "tom 2", "overhead"};
    return names[int(d)];
}

}  // namespace drum_synth
