// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fader move Mix Balance proposes for one track (ADR-0315, amendment
// 2026-12-27): relative dB on the track's own fader, a line saying why, and
// nothing else. It is a proposal the operator accepts or leaves per track; no
// region, take or clip gain is ever part of it. Offline only; allocates.
#pragma once

#include <cmath>
#include <string>
#include <vector>

#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

// The furthest one analysis moves a fader. A track further out than this is
// brought closer and analysed again: the masking of a mix that far off says
// little about the mix it will become.
constexpr double kLevelMaxDb = 9.0;
// Against a genre curve nobody has measured yet, a nudge and no more.
constexpr double kLevelMaxProvisionalDb = 4.0;

struct LevelMove {
    std::string track_id;
    double gain_db = 0.0;  // added to the fader
    std::string reason;    // "too loud around 80 Hz against the reference"
};

inline bool level_moves_valid(const std::vector<LevelMove>& levels, std::string& error) {
    for (std::size_t i = 0; i < levels.size(); ++i) {
        const LevelMove& m = levels[i];
        if (m.track_id.empty() || !std::isfinite(m.gain_db) || std::fabs(m.gain_db) > kLevelMaxDb) {
            error = "mix proposal: a level move without a track, or beyond the fader limit";
            return false;
        }
        for (std::size_t j = 0; j < i; ++j)
            if (levels[j].track_id == m.track_id) {
                error = "mix proposal: two level moves for track '" + m.track_id + "'";
                return false;
            }
    }
    return true;
}

inline json::Value level_moves_json(const std::vector<LevelMove>& levels) {
    json::Value a = json::Value::array();
    for (const LevelMove& m : levels) {
        json::Value o = json::Value::object();
        o.set("track_id", json::Value::string(m.track_id));
        o.set("gain_db", tonematch_json::num(m.gain_db));
        o.set("reason", json::Value::string(m.reason));
        a.push(std::move(o));
    }
    return a;
}

inline bool parse_level_moves(const json::Value& a, std::vector<LevelMove>& out, std::string& error) {
    namespace tj = tonematch_json;
    constexpr const char* kDoc = "mix proposal";
    if (!a.is_array()) {
        error = "mix proposal: 'levels' must be an array";
        return false;
    }
    std::vector<LevelMove> levels;
    for (const auto& o : a.items()) {
        LevelMove m;
        if (!tj::keys_ok(o, {"track_id", "gain_db", "reason"}, {"track_id", "gain_db", "reason"}, kDoc, error) ||
            !tj::read_string(o, "track_id", m.track_id, kDoc, error) ||
            !tj::read_double(o, "gain_db", m.gain_db, kDoc, error) ||
            !tj::read_string(o, "reason", m.reason, kDoc, error))
            return false;
        levels.push_back(std::move(m));
    }
    out = std::move(levels);
    return true;
}

}  // namespace sonora::analyze
