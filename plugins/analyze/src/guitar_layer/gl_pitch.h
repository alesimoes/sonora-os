// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pitch of one note's stretch (ADR-0381 §1.2): harmonic-contrast salience
// on a compressed spectrum (each harmonic counts by how far it stands above
// the half-harmonics beside it, so an octave-up candidate, whose half-
// harmonics are the real odd harmonics, scores nothing), then:
//
// - a power chord: distortion fills in the whole series of half the root
//   (root and fifth are 2:3), so a winner below the lowest single note, or
//   one whose harmonics 1, 5 and 7 (which neither string has) are weak, is
//   read as root = twice it plus the fifth and the octave; a winner with a
//   strong fifth at 1.5x is a root itself;
// - more voices, up to kMaxLayerVoices, by peeling: the found series is
//   masked out and the salience searched again; a peeled voice must reach
//   half the first salience.
// Offline; allocates.
#pragma once

#include <vector>

#include "gl_spectrum.h"

namespace sonora::analyze::guitar_layer {

// Standard tuning's low E is 82.4 Hz; a winner under this is half a root.
inline constexpr double kLowestSingleHz = 77.0;
inline constexpr double kSalienceTopHz = 5000.0;

struct Voicing {
    bool found = false;
    double base_hz = 0.0;           // the salience winner
    std::vector<double> voices_hz;  // root first
    bool power_chord = false;
    int peeled = 0;                 // voices found by peeling
    double margin = 0.0;            // 0..1: the winner over the best unrelated candidate
};

double salience(const Spectrum& s, double f0);
// The winner of [30, 1400] Hz on a 10-cent grid, refined; 0 when nothing
// stands above the spectrum's own level.
double best_candidate(const Spectrum& s, double& salience_out, double& margin_out);
Voicing analyse_voicing(const Spectrum& s);

}  // namespace sonora::analyze::guitar_layer
