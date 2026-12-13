// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plan builder: the click segments of a tempo map, and the pan law and
// gain conversions a plan is written with.
#include "sonora/plan_builder.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

#include "sonora/bus_order.h"
#include "sonora/click.h"
#include "sonora/graph_levels.h"
#include "sonora/key_edges.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/musical_map.h"
#include "sonora/plan_demand.h"
#include "plan_builder_regions.h"

namespace sonora {

std::vector<ClickSegment> click_segments(const model::SessionSettings& settings) {
    std::vector<ClickSegment> out;
    model::MusicalMap map;
    std::string why;
    if (!map.build(settings, why)) return out;
    const auto& entries = map.entries();
    const std::size_t reachable = map.reachable();
    out.reserve(reachable);
    for (std::size_t k = 0; k < reachable; ++k) {
        const model::MusicalMap::Entry& e = entries[k];
        const model::Ticks bt = e.beat_ticks;
        if (bt <= 0 || e.beats == 0) continue;
        // A tempo change alone carries the bar in progress on (session-
        // format.md, "How the map is counted"), so its first beat is the
        // next on that bar's grid; a meter change starts a bar at its tick.
        const model::Ticks into = e.tick - e.bar_tick;
        const model::Ticks first = e.bar_tick + (into + bt - 1) / bt * bt;
        ClickSegment c;
        c.at = e.at;
        c.first_tick = static_cast<uint64_t>(first - e.tick);
        c.beat_ticks = static_cast<uint64_t>(bt);
        c.num = e.num;
        c.den = e.den;
        c.beats_per_bar = e.beats;
        c.first_beat = static_cast<uint32_t>(((first - e.bar_tick) / bt) % e.beats);
        if (k + 1 < reachable) {
            const model::Ticks end = entries[k + 1].tick;
            c.beats = first < end ? static_cast<uint64_t>((end - first + bt - 1) / bt) : 0;
        } else {
            c.beats = first <= model::kMaxMusical
                          ? static_cast<uint64_t>((model::kMaxMusical - first) / bt + 1)
                          : 0;
        }
        c.first_frame = c.beats != 0 ? click_beat_frame(c, 0) : e.at;
        out.push_back(c);
    }
    return out;
}

float pan_exponent_for(float pan_law_db) {
    if (!(pan_law_db >= model::kMinPanLawDb)) pan_law_db = model::kMinPanLawDb;
    if (pan_law_db > 0.0f) pan_law_db = 0.0f;
    // 0.5 ^ e = 10 ^ (law / 20)
    return static_cast<float>(pan_law_db / (20.0 * std::log10(0.5)));
}

static_assert(kAutoMinGainDb == model::kMinGainDb && kAutoMaxGainDb == model::kMaxGainDb,
              "a lane and a fader clamp to the same range");

static_assert(kAutoMinOffsetDb == model::kMinOffsetDb && kAutoMaxOffsetDb == model::kMaxOffsetDb,
              "the engine clamps a held ride's offset to the range a volume lane holds");

float gain_of_db(float db) { return auto_gain_of_db(db); }

void plan_gain_line(const model::Region& r, std::vector<PlanAutoPoint>& out) {
    for (const model::GainPoint& p : r.gain_line) {
        out.push_back(PlanAutoPoint{p.at, gain_of_db(p.db)});
    }
}

}  // namespace sonora
