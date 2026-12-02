// SPDX-License-Identifier: GPL-3.0-or-later
//
// The song's tempo for Sync Tracks (design 5.1 to 5.3, M6). The beat pass
// (ADR-0114) runs on the mix and on the top units; their estimates are
// fused with octave-aware matching, the session's own tempo settles the
// octave when the operator set one, and the beats of the best matching
// source are fitted by a robust line (Theil-Sen) for the period, its
// standard error and a class:
//
//   click     one tempo fits the whole song (drift <= 20 ms, sd <= 8 ms)
//   steady    a mean tempo, but a constant grid drifts
//   variable  a tempo map is needed (v2)
//
// Only the click class may be a grid target (5.4): a tempo 0.1 % wrong is
// 300 ms out after five minutes. Also here: tightness, the concentration of
// a unit's onsets on the sixteenth (or triplet) grid of the beats (5.3).
#pragma once

#include <cstdint>
#include <vector>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

struct TempoSource {
    double bpm = 0.0;
    double confidence = 0.0;    // the beat pass's own figure, 0..1
    std::vector<double> beats;  // session frames
    std::size_t strong = 0;     // N_s, strong onsets behind it
};

enum class TempoClass { click, steady, variable };
const char* tempo_class_name(TempoClass c);

struct TempoEstimate {
    bool found = false;
    double bpm = 0.0;
    double sigma_bpm = 0.0;
    double agree = 0.0;         // share of the weight that matched at f = 1
    double strength = 0.0;      // the best source's confidence
    TempoClass klass = TempoClass::variable;
    double t0 = 0.0;            // fitted beat 0, frames
    double period = 0.0;        // fitted, frames
    double drift = 0.0;         // D, frames
    double s1 = 0.0;            // 5.3 beat-to-beat scatter, frames
    double wander = 0.0;        // 5.3 largest 8-beat running median of e, frames
    double sd = 0.0;            // sd_e, frames
    bool snapped = false;       // reported at a round or the session's tempo
    bool session_grid = false;  // the session's own beats are the grid (5.4)
    std::vector<double> beats;  // the best source's beats at the fused octave
    std::vector<double> candidates;  // the other octaves seen, bpm
};

struct SessionTempo {
    double bpm = 120.0;
    bool set = false;  // false: the untouched default, which settles nothing
    int beats_per_bar = 4;
    // The named reference track's own beat pass, bpm (0: none). The
    // operator chose that track as the rhythm's authority, so like the
    // session's number it settles the octave a tracker cannot (5.2).
    double reference_bpm = 0.0;
};

TempoEstimate fuse_tempo(const std::vector<TempoSource>& sources, double rate, const SessionTempo& session);

// The beats a grid uses, with the downbeats only when they are the
// session's own (5.4: beat index 0 is not bar 1).
struct BeatGrid {
    std::vector<double> beats;
    std::vector<bool> downbeat;
    double period = 0.0;  // frames; 0 when no tempo
};

BeatGrid beat_grid(const TempoEstimate& t, const SessionTempo& s, double rate, double frames);

// R in 0..1 over the strong onsets, the larger of 4 and 3 subdivisions.
double tightness(const std::vector<Onset>& onsets, const std::vector<double>& beats, int* sub_out = nullptr);
// The tracked beats as `tightness` reads them: each one on a line through
// it and four neighbours each side.
std::vector<double> smoothed_beats(const std::vector<double>& tracked);

// 5.4: the circular sd of the tightness, as a time: (P_sub / 2 pi) *
// sqrt(-2 ln R), P_sub the subdivision `tightness` chose (ms).
double spread_ms(double r, const std::vector<double>& beats, int sub, double rate);
// The share of beats with a strong onset within 30 ms.
double coverage(const std::vector<Onset>& onsets, const std::vector<double>& beats, double rate);

// Index of the beat nearest `t` within `tol` frames, or beats.size().
std::size_t near_beat(const std::vector<double>& beats, double t, double tol);

}  // namespace sonora::analyze::synctracks
