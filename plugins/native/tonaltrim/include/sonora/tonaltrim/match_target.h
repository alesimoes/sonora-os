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
// Allocates and parses text: a control thread, never process().
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace sonora::tonaltrim {

inline constexpr std::size_t kMaxMatchFilePoints = 16384;

// The target resampled onto a grid: both arrays have the grid's size. db is
// not level matched here (the engine does it); weight is in 0..1.
struct MatchTarget {
    std::vector<double> db;
    std::vector<double> weight;
};

// hz strictly ascending and > 0, db and weight (empty = all 1) finite, at
// least 8 points. grid_hz ascending.
bool match_target_from_points(const std::vector<double>& hz, const std::vector<double>& db,
                              const std::vector<double>& weight, const std::vector<double>& grid_hz,
                              MatchTarget& out, std::string& error);

// Strict JSON, unknown keys refused.
bool parse_match_target_json(std::string_view text, const std::vector<double>& grid_hz, MatchTarget& out,
                             std::string& error);

}  // namespace sonora::tonaltrim
