// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim target sources (ADR-0333, plan dsp.master_adaptive_eq slice C):
// where the 24-band target shape in Params::target_db comes from. Every
// source ends as the same thing, a TargetShape: 24 dB values at the band
// centres, relative to pink noise (all zero = Neutral, the core's
// convention), with the mean removed because only the shape counts.
//
// Everything here allocates and parses text, so it runs on a worker or the
// message thread, never in process(). The audio thread only ever sees the
// finished fixed-size array, copied into Params (no pointer, no lock).
// Sources are settings and figures, never audio: a reference is a long-term
// spectrum report (ADR-0072), the Master Assistant's curve comes from its
// MasterReport (ADR-0318); no file name or title is read or kept.
#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/tonaltrim/config.h"

namespace sonora::tonaltrim {

struct TargetShape {
    std::array<double, kBands> db{};
};

// A shape never asks for more than this either side of its own mean; the
// decider's 3 dB ceiling does the real limiting, this only keeps a typo
// (1000 dB) from poisoning the arithmetic.
inline constexpr double kTargetLimitDb = 12.0;
// A source with fewer valid points than this is too narrow to be a shape.
inline constexpr std::size_t kMinTargetPoints = 8;
inline constexpr std::size_t kMaxTargetPoints = 128;
// A measured spectrum (below) may be as dense as Match's files (match_target.h).
inline constexpr std::size_t kMaxSpectrumPoints = 16384;
// ADR-0072 / ADR-0318 third-octave grids: a measured curve with fewer than
// this many valid bands is refused ("too short, quiet or narrow").
inline constexpr std::size_t kMinValidThirdOctaveBands = 16;
inline constexpr std::size_t kMasterBands = 27;  // 40 Hz .. 16 kHz (ADR-0318)

// Neutral: pink noise, all zero.
TargetShape neutral_target() noexcept;

// Log-frequency (linear in log f) interpolation of (hz, db) points onto the
// 24 band centres, held at the ends, mean removed, clamped to +/-12 dB.
// hz strictly ascending and > 0, db finite, at least kMinTargetPoints points.
bool target_from_points(const std::vector<double>& hz, const std::vector<double>& db, TargetShape& out,
                        std::string& error);

// A measured spectrum, as Match mode writes and reads it (match_target.h,
// tools/timbre_match.py) and as a recording analysed as a reference gives it:
// the level per frequency BIN at each point, so pink noise falls 3 dB per
// octave, where the shape above is relative to pink noise. `weight` is the
// trust per point, 0 .. 1 (empty: all 1). Each of the 24 bands takes the mean
// power of the points inside it against what pink noise has there (the
// points weighted by the log-frequency span each stands for and by its
// trust); a band no point falls in is interpolated, and the bands beyond the
// measured range hold the last measured band. 8 to kMaxSpectrumPoints points,
// hz strictly ascending and > 0. Before this a file of more than 128 points
// was not an adaptive target at all: a 1200-point Match file loaded and did
// nothing in Adaptive (audit 2026-12-27).
bool target_from_spectrum(const std::vector<double>& hz, const std::vector<double>& db,
                          const std::vector<double>& weight, TargetShape& out, std::string& error);

// The saved shape (the SDK file slot "target", plan §3):
// {"bands_hz": [...], "db": [...]}. Strict JSON, unknown keys refused. With
// a "weight" array, or with more than kMaxTargetPoints points, the file is a
// measured spectrum (target_from_spectrum): Match's own format.
bool parse_target_json(std::string_view text, TargetShape& out, std::string& error);
// Canonical text of a shape, at the 24 centres.
bool target_to_json(const TargetShape& shape, std::string& out, std::string& error);

// The Master Assistant (ADR-0318): the destination curve of a MasterReport,
// which is the measured band level minus the deviation, per 1/3-octave band
// of the "after" diagnosis ("before" if after has too few valid bands).
bool target_from_master_report(std::string_view report_json, TargetShape& out, std::string& error);

// From reference (ADR-0072): the long-term spectrum report of
// `sonora-analyze tone` ({"bands_hz", "reference_db" with null for an invalid
// band}). The audio itself is never an input.
bool target_from_reference_spectrum(std::string_view report_json, TargetShape& out, std::string& error);

// The 27 nominal third-octave centres, 40 Hz .. 16 kHz.
const std::array<double, kMasterBands>& master_band_centres() noexcept;

// Factory presets, our own tilts about 1 kHz (not copies of anything); the
// preset library of ai.presets_agent reaches the same shape through
// parse_target_json.
struct FactoryTarget {
    const char* id;
    const char* name;
    double tilt_db_per_octave;  // + is brighter, about 1 kHz
};
const std::vector<FactoryTarget>& factory_targets();
bool factory_target(std::string_view id, TargetShape& out);

}  // namespace sonora::tonaltrim
