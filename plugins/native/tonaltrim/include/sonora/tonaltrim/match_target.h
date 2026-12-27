// SPDX-License-Identifier: GPL-3.0-or-later
//
// The target of Tonal Trim's Match mode (plan tonaltrim.match_mode): the same
// JSON file the adaptive mode reads ({"bands_hz": [...], "db": [...]}, target.h)
// plus an optional "weight" array (0..1 per point, same length; missing means
// 1 everywhere), but with up to kMaxMatchFilePoints points, resampled onto the
// match grid by linear interpolation in log frequency, held at the ends.
// tools/timbre_match.py writes it. The weight is how much a point is trusted
// (a point on which the references disagree gets a small one); a weight of 0
// leaves its point untouched.
//
// Coverage. A file that stops short of an edge of the band says nothing of
// what lies beyond it: those points are not matched (weight 0, the match
// coming in over a quarter of an octave inside the edge), and the level match
// is made on what the file does cover. A file with less than an octave in
// common with the band is loaded and matches nothing.
//
// Allocates and parses text: a control thread, never process().
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "sonora/tonaltrim/match_geometry.h"

namespace sonora::tonaltrim {

inline constexpr std::size_t kMaxMatchFilePoints = 16384;

// The target resampled onto a grid: both arrays have the grid's size. db is
// not level matched here (the engine does it); weight is in 0..1.
struct MatchTarget {
    std::vector<double> db;
    std::vector<double> weight;
    // The grid points the file covers, first to last inclusive (all of them
    // when it reaches both edges, or matches nothing).
    std::uint32_t cover_first = 0, cover_last = 0;
    // What to tell the operator: both 0 when the whole band is covered; the
    // edges of what is, in Hz; both the same (over 0) when it is too little
    // to match anything.
    double cover_low_hz = 0.0, cover_high_hz = 0.0;
};

// The points as a file gives them.
struct MatchPoints {
    std::vector<double> hz, db, weight;  // weight empty: all 1
};

// hz strictly ascending and > 0, db and weight (empty = all 1) finite, at
// least 8 points. grid_hz ascending.
bool match_target_from_points(const std::vector<double>& hz, const std::vector<double>& db,
                              const std::vector<double>& weight, const std::vector<double>& grid_hz,
                              MatchTarget& out, std::string& error);

// The target averaged over the grid's own smoothing (its power, point by
// point), so that a role that measures the track broadly is not steered to
// the reference's notes. A grid at the default smoothing is left as it is.
void smooth_match_target(const MatchGridSpec& spec, const std::vector<double>& grid_hz, MatchTarget& t);

// The readers of the two files below, before any grid.
bool read_match_reference_json(std::string_view text, MatchPoints& out, std::string& error);
bool read_match_target_json(std::string_view text, MatchPoints& out, std::string& error);

// A reference spectrum as the analysis writes it: {"bands_hz": [...],
// "reference_db": [...]} among other keys, which are ignored. A band with no
// level (null) is left out; at least 8 must remain. Every weight is 1.
bool parse_match_reference_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                                std::string& error);

// Strict JSON, unknown keys refused.
bool parse_match_target_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                             std::string& error);

}  // namespace sonora::tonaltrim
