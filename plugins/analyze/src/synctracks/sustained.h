// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which units the guitar detectors take (brain/research/sync-tracks-guitar.md
// 3.1 and 3.5). The log flux of a distorted chord pulses with the chord's
// common period (24.3 ms for a low E power chord), so its peaks say nothing.
// A unit is told apart by its flux's own contrast, never by a name:
//
//     kappa = P99.5(LF+) / P75(LF+)   over the unit's active frames
//
// LF+ is the flux less its +-150 ms local mean, rectified (design 4.2).
// kappa >= kClean: detected exactly as before, byte for byte. Below it the
// unit is `sustained` and its heads come from guitar_heads (guitar_heads.h).
// Offline; allocates.
#pragma once

#include <cstdint>
#include <vector>

namespace sonora::analyze::synctracks {

// 3.1 [hypothesis, then measured: ADR-0353 amendment A3]. The threshold sits
// in the gap the step-0 measurement found between the materials.
constexpr double kCleanKappa = 4.0;

// Per flux frame (the onset_flux frames), whether any member sounds: the
// frame's RMS within 50 dB of the loudest member's 95th percentile and above
// the detector's silence floor.
std::vector<std::uint8_t> activity(const std::vector<const std::vector<float>*>& members, double rate,
                                   std::size_t frames);

// kappa of a flux curve over its active frames; a large value when the
// curve has too few active frames to judge (the clean path keeps it).
double flux_kappa(const std::vector<float>& flux, const std::vector<std::uint8_t>& active, double rate);

// The flicker of section 1 measured directly: the normalised
// autocorrelation of the mean-removed flux over the active frames, at its
// first local maximum between 5 and 45 ms (0 when there is none). An
// impulsive part decays monotonically over those lags; a periodic chord
// shows its period there.
double flux_periodicity(const std::vector<float>& flux, const std::vector<std::uint8_t>& active, double rate);

}  // namespace sonora::analyze::synctracks
