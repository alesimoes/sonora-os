// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fixed frequency grids of the measurement report, schema v1. They are
// the grids the role profiles were measured on
// (brain/research/2026-12-20-role-profiles-from-the-mix.md, section 1), so
// a report and the stored role targets compare band for band:
//   - spectrum: 1/6 octave, centres 20 Hz x 2^(i/6), i = 0..57 (to 14.5 kHz);
//   - tone: the six broad bands the role targets are scored on (+-1.5 dB);
//   - stereo: the five broad bands correlation and side/mid are kept for.
// Changing any grid changes the schema: it bumps kReportVersion.
#pragma once

#include <cmath>
#include <cstddef>

namespace sonora::analyze::measure {

inline constexpr double kGridAnchorHz = 20.0;
inline constexpr int kGridBands = 58;

inline double grid_center_hz(int i) { return kGridAnchorHz * std::pow(2.0, i / 6.0); }

// A serialised centre is accepted within this relative error of the grid.
inline constexpr double kGridMatch = 1e-6;

inline bool on_grid(int i, double center_hz) {
    const double c = grid_center_hz(i);
    return std::fabs(center_hz - c) <= kGridMatch * c;
}

struct BroadBand {
    const char* name;
    double lo_hz;
    double hi_hz;
};

// The air band is nominally 6-16 kHz, but it is integrated from the
// spectrum grid, whose last band (centre 14.5 kHz) ends at about 15.3 kHz:
// content above that is not in any report.
inline constexpr BroadBand kToneBands[] = {
    {"sub", 20.0, 60.0},      {"bass", 60.0, 150.0},  {"lowmid", 150.0, 400.0},
    {"mid", 400.0, 2000.0},   {"pres", 2000.0, 6000.0}, {"air", 6000.0, 16000.0},
};
inline constexpr std::size_t kToneBandCount = sizeof(kToneBands) / sizeof(kToneBands[0]);

// 0 and 24000 stand for the open ends ("<150", ">8k").
inline constexpr BroadBand kStereoBands[] = {
    {"<150", 0.0, 150.0},       {"150-400", 150.0, 400.0}, {"0.4-2k", 400.0, 2000.0},
    {"2-8k", 2000.0, 8000.0},   {">8k", 8000.0, 24000.0},
};
inline constexpr std::size_t kStereoBandCount = sizeof(kStereoBands) / sizeof(kStereoBands[0]);

// A spectrum band whose level sits more than this below the strongest band
// of the same signal has almost no energy (under a high-pass, above a
// low-pass); a "gain" measured there is 20-30 dB of nothing, so the band is
// cut_here: it may be cut, never boosted (research note, section 2).
inline constexpr double kCutHereBelowStrongestDb = 30.0;

}  // namespace sonora::analyze::measure
