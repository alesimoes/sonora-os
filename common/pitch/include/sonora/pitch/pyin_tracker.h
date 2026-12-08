// SPDX-License-Identifier: GPL-3.0-or-later
//
// A pYIN pitch tracker (Mauch and Dixon, "pYIN: a fundamental frequency
// estimator using probabilistic threshold distributions", ICASSP 2014),
// written from the paper. The c4dm Vamp plugin is GPL-2.0-only and stays out
// (brain/research/2026-11-20-open-models-licences.md); nothing here is taken
// from it.
//
// What differs from the plain YIN tracker of common/pitch (ADR-0143):
//   - YIN's one absolute threshold is replaced by a distribution of 100
//     thresholds (Beta(2, 18) prior, mean 0.1). Each threshold picks the
//     local minimum of the cumulative-mean-normalised difference below it
//     (the shortest lag, unless a longer one is clearly more periodic: an
//     octave cost of 0.25 a lag octave, our addition, tuned on synthetic
//     singers in white and low-pass noise); the weights of the thresholds
//     that pick a lag are that lag's probability, and what no threshold picks is the probability of
//     "unvoiced". A frame is a distribution, not a decision.
//   - A hidden Markov model over pitch bins (20 cents) and voicing, decoded
//     with Viterbi, chooses the path: a pitch moves a little between frames
//     (triangular transition, 300 cents at most), voicing rarely flips
//     (0.01). A vibrato stays one note, a noisy frame between two good ones
//     stays voiced, and an octave jump costs more than the evidence for it.
//   - The decoded bin only picks which candidate to trust; the frame's pitch
//     is that candidate's parabolic-interpolated lag, so the cents are as
//     fine as YIN's.
//
// Offline: allocates (the back-pointers are 2 bytes a state a frame).
#pragma once

#include <string>
#include <vector>

#include "sonora/pitch/tracker.h"

namespace sonora::analyze::vocalglue {

struct PyinConfig {
    double a4_hz = 440.0;
    double hop_ms = 5.0;
    double min_hz = 70.0;
    double max_hz = 1000.0;
    double gate_db = -55.0;       // frames quieter than this are unvoiced
    double bin_cents = 20.0;      // pitch resolution of the model
    double max_jump_cents = 300.0;  // largest pitch move between two frames
    double voicing_switch = 0.01;   // probability of a voiced/unvoiced flip a frame
    double octave_cost = 0.25;      // d of a longer lag must beat a shorter one's by this per octave
};

class PyinTracker final : public pitch::PitchTracker {
public:
    explicit PyinTracker(const PyinConfig& config = {}) : config_(config) {}
    bool track(const std::vector<float>& mono, uint32_t rate, pitch::Contour& out, std::string& why) override;

private:
    PyinConfig config_;
};

}  // namespace sonora::analyze::vocalglue
