// SPDX-License-Identifier: GPL-3.0-or-later
//
// Parallel sends: a squashed copy of the drums and a saturated copy of the
// bass, each on its own aux.
#include <algorithm>
#include <cmath>

#include "mix_planner_common.h"
#include "sonora/mix_planner.h"
#include "sonora/mix_space.h"

namespace sonora {

using namespace model;
using planner_detail::add_aux;
using planner_detail::AuxBuilder;
using planner_detail::gather_audible;
using planner_detail::num;
using planner_detail::pv;
using planner_detail::round_half;
using planner_detail::Strip;

namespace {

// Per-piece offsets on the crush send (plan ai.mix_space section 4): kick,
// snare and room carry the body the squashed copy adds; overheads are
// already ambient and would bring the cymbals up in the crush.
float piece_offset_db(const std::string& name) {
    switch (sub_role_of(name)) {
    case SubRole::Overhead: return -4.0f;
    case SubRole::Tom: return -2.0f;
    default: return 0.0f;
    }
}

bool has_room(const std::vector<Strip>& drums) {
    for (const Strip& m : drums)
        if (sub_role_of(m.track->name) == SubRole::Room) return true;
    return false;
}

}  // namespace

bool ParallelPlanner::propose(const Snapshot& at, Plan& out, std::string& error) {
    suggestions_.clear();
    Plan plan;
    plan.label = "Parallel Sends";
    plan.base_revision = at.revision;
    Id next = at.next_id;

    AuxBuilder aux{at, plan, next, suggestions_, catalog_};

    const std::vector<Strip> drums = gather_audible(at, analysis_, Role::Drums);
    // A room mic alone is the classic crush source; otherwise two pieces.
    if (drums.size() >= 2 || has_room(drums)) {
        double rms_power = 0.0;
        double peak = -200.0;
        for (const Strip& m : drums) {
            rms_power += std::pow(10.0, (m.a->rms_dbfs + m.gain_db) / 10.0);
            peak = std::max(peak, m.a->peak_dbfs + m.gain_db);
        }
        const double rms = 10.0 * std::log10(rms_power);
        const double crest = peak - rms;
        if (crest < 10.0) {
            plan.notes.push_back({"Drums", "crest " + num(crest) + " dB: already dense, no "
                                           "parallel compression"});
        } else {
            // Squash into the body of the kit; the more transient it is, the
            // less of the squashed copy it needs.
            const double threshold = std::clamp(round_half(rms - 3.0), -60.0, 0.0);
            const float send = static_cast<float>(std::clamp(round_half(-6.0 - (crest - 10.0) * 0.25),
                                                             -15.0, -6.0));
            ProcessorSetting p{"urn:sonora:native:compressor", "AS Compressor",
                               {pv("threshold", static_cast<float>(threshold)), pv("ratio", 8.0f),
                                pv("knee", 3.0f), pv("attack", 5.0f), pv("release", 80.0f),
                                pv("auto_makeup", 1.0f), pv("mix", 100.0f)}};
            std::vector<const TrackEdit*> tracks;
            std::vector<float> levels;
            for (const Strip& m : drums) {
                tracks.push_back(m.track);
                levels.push_back(std::max(-24.0f, send + piece_offset_db(m.track->name)));
            }
            aux.add_levels("Drums Parallel", tracks, levels,
                           std::to_string(drums.size()) + " drum track" +
                               (drums.size() == 1 ? "" : "s") + ", crest " + num(crest) +
                               " dB (peak " + num(peak) + ", RMS " + num(rms) +
                               " dBFS): punch to keep, body to add; overheads lower in the crush",
                           std::move(p));
        }
    } else {
        plan.notes.push_back({"Drums", "needs 2 drum tracks or a room mic for parallel compression, found " +
                                           std::to_string(drums.size())});
    }

    const std::vector<Strip> bass = gather_audible(at, analysis_, Role::Bass);
    if (!bass.empty()) {
        ProcessorSetting p{"urn:sonora:native:saturator", "AS Saturator",
                           {pv("drive", 12.0f), pv("shape", 1.0f), pv("mode", 0.0f),
                            pv("focus", 800.0f), pv("tone", 0.0f), pv("mix", 100.0f),
                            pv("output", -6.0f)}};
        add_aux(aux, "Bass Saturation", bass, -12.0f,
                std::to_string(bass.size()) + " bass track" + (bass.size() == 1 ? "" : "s") +
                    ": harmonics make it audible on small speakers without raising its level (rule by role; "
                    "the track has audio, no level is measured for this step)",
                std::move(p));
    }

    if (plan.steps.empty()) {
        error = "nothing to send in parallel: no drums with transients and no bass track";
        return false;
    }
    out = std::move(plan);
    return true;
}

}  // namespace sonora
