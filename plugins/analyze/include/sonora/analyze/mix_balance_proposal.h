// SPDX-License-Identifier: GPL-3.0-or-later
//
// What Mix Balance proposes (ADR-0315 §4): per track and for the mix bus,
// ordinary `eq` and `multiband` inserts appended after the operator's own
// chain, with visible values, applied by the mix planner as one undo step.
// It reuses ADR-0309's ChainProposal: each strip's chain is one, its steps
// targeting that strip (StepTarget::Track, empty target_id). Nothing here
// removes or edits the operator's plugins.
//
// Validation enforces the hard limits of mix_balance_target.h on the values
// themselves; the multiband's gain-reduction ceiling depends on the audio
// and is the search's constraint instead. Offline only; allocates.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/mix_balance_level.h"
#include "sonora/analyze/mix_balance_target.h"

namespace sonora::analyze {

constexpr int kMixBalanceProposalSchema = 1;

// The plugins Mix Balance may insert (the ChainProposal allow-list).
inline const std::vector<std::string>& mix_balance_plugins() {
    static const std::vector<std::string> kPlugins = {"eq", "multiband"};
    return kPlugins;
}

// Residual families of ADR-0315 §2, in report order.
constexpr const char* kMixResidualFamilies[] = {"band_balance", "masking", "band_dynamics", "crest", "loudness"};

struct TrackChain {
    std::string track_id;
    ChainProposal chain;  // residuals stay empty; they live on the proposal
};

struct MixBalanceProposal {
    std::string leader;            // the starred track, never cut for masking; empty = none
    std::vector<TrackChain> tracks;  // only tracks that receive something
    // Fader moves, each accepted or left by the operator. The inserts were found
    // with these moves in place.
    std::vector<LevelMove> levels;
    ChainProposal bus;             // the mix bus's chain, before the master slots
    std::vector<FeatureResidual> residuals;
    std::vector<std::string> diff;  // one human line per change, the window's diff list

    // Mix already within tolerance: nothing to apply.
    bool empty() const {
        if (!bus.steps.empty() || !levels.empty()) return false;
        for (const auto& t : tracks)
            if (!t.chain.steps.empty()) return false;
        return true;
    }
};

namespace mix_proposal_detail {

inline bool is_eq_gain(const std::string& id) {
    return id == "low_shelf_gain" || id == "high_shelf_gain" || id == "bell1_gain" || id == "bell2_gain" ||
           id == "bell3_gain" || id == "bell4_gain";
}

inline bool ends_with(const std::string& s, const char* suffix) {
    const std::string x(suffix);
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}

// One strip's chain against the limits; `bus` picks the bus rows.
inline bool chain_within_limits(const ChainProposal& c, bool bus, const MixLimits& lim, const std::string& where,
                                std::string& error) {
    int eqs = 0, multibands = 0;
    for (const auto& s : c.steps) {
        if (s.target != StepTarget::Track || s.send_db) {
            error = "mix proposal: " + where + ": a step goes on its own strip, with no send";
            return false;
        }
        int gain_bands = 0;
        for (const auto& p : s.params) {
            if (s.plugin_id == "eq" && is_eq_gain(p.id)) {
                const bool over = bus ? std::fabs(p.value) > lim.bus_eq_db
                                      : (p.value < -lim.track_cut_db || p.value > lim.track_boost_db);
                if (over) {
                    error = "mix proposal: " + where + ": eq " + p.id + " beyond the hard limit";
                    return false;
                }
                if (p.value != 0.0) ++gain_bands;
            }
            if (s.plugin_id == "multiband" && ((ends_with(p.id, "_ratio") && p.value > lim.multiband_ratio) ||
                                               (ends_with(p.id, "_makeup") &&
                                                std::fabs(p.value) > lim.multiband_makeup_db))) {
                error = "mix proposal: " + where + ": multiband " + p.id + " beyond the hard limit";
                return false;
            }
        }
        if (gain_bands > (bus ? lim.bus_eq_bands : lim.track_eq_bands)) {
            error = "mix proposal: " + where + ": too many eq bands";
            return false;
        }
        eqs += s.plugin_id == "eq";
        multibands += s.plugin_id == "multiband";
    }
    if (eqs > 1 || multibands > 1) {
        error = "mix proposal: " + where + ": at most one eq and one multiband";
        return false;
    }
    return true;
}

}  // namespace mix_proposal_detail

// Allow-list and limits on every chain, unique non-empty track ids, a
// leader that receives no cut, consistent residuals of known families.
inline bool mix_proposal_valid(const MixBalanceProposal& p, const MixLimits& lim, std::string& error) {
    using namespace mix_proposal_detail;
    if (!level_moves_valid(p.levels, error)) return false;
    if (!proposal_valid(p.bus, mix_balance_plugins(), error) || !chain_within_limits(p.bus, true, lim, "bus", error))
        return false;
    for (std::size_t i = 0; i < p.tracks.size(); ++i) {
        const TrackChain& t = p.tracks[i];
        if (t.track_id.empty()) {
            error = "mix proposal: a track chain has no track id";
            return false;
        }
        for (std::size_t j = 0; j < i; ++j)
            if (p.tracks[j].track_id == t.track_id) {
                error = "mix proposal: track '" + t.track_id + "' twice";
                return false;
            }
        if (!t.chain.residuals.empty()) {
            error = "mix proposal: residuals belong to the proposal, not to '" + t.track_id + "'";
            return false;
        }
        if (!proposal_valid(t.chain, mix_balance_plugins(), error) ||
            !chain_within_limits(t.chain, false, lim, t.track_id, error))
            return false;
        if (!p.leader.empty() && t.track_id == p.leader)
            for (const auto& s : t.chain.steps)
                for (const auto& q : s.params)
                    if (s.plugin_id == "eq" && is_eq_gain(q.id) && q.value < 0.0) {
                        error = "mix proposal: the leader '" + p.leader + "' is never cut";
                        return false;
                    }
    }
    ChainProposal residuals_only;
    residuals_only.residuals = p.residuals;
    if (!proposal_valid(residuals_only, mix_balance_plugins(), error)) return false;
    for (const auto& r : p.residuals) {
        bool known = false;
        for (const char* f : kMixResidualFamilies) known = known || r.family == f;
        if (!known) {
            error = "mix proposal: unknown residual family '" + r.family + "'";
            return false;
        }
    }
    return true;
}

// ---- JSON --------------------------------------------------------------

inline json::Value mix_balance_proposal_json(const MixBalanceProposal& p) {
    using json::Value;
    Value tracks = Value::array();
    for (const auto& t : p.tracks) {
        Value o = Value::object();
        o.set("track_id", Value::string(t.track_id));
        o.set("steps", *chain_proposal_json(t.chain).find("steps"));
        tracks.push(std::move(o));
    }
    Value bus_steps = *chain_proposal_json(p.bus).find("steps");
    ChainProposal residuals_only;
    residuals_only.residuals = p.residuals;
    Value residuals = *chain_proposal_json(residuals_only).find("residuals");
    Value diff = Value::array();
    for (const auto& d : p.diff) diff.push(Value::string(d));
    Value root = Value::object();
    root.set("schema", Value::integer(kMixBalanceProposalSchema));
    root.set("leader", Value::string(p.leader));
    root.set("tracks", std::move(tracks));
    if (!p.levels.empty()) root.set("levels", level_moves_json(p.levels));
    root.set("bus", std::move(bus_steps));
    root.set("residuals", std::move(residuals));
    root.set("diff", std::move(diff));
    return root;
}

namespace mix_proposal_detail {

constexpr const char* kDoc = "mix proposal";

// Steps through ADR-0309's strict reader: wrap them as a chain document.
inline bool read_steps(const json::Value& steps, ChainProposal& out, std::string& error) {
    json::Value doc = json::Value::object();
    doc.set("schema", json::Value::integer(kChainProposalSchema));
    doc.set("steps", steps);
    doc.set("residuals", json::Value::array());
    return parse_chain_proposal(doc, mix_balance_plugins(), out, error);
}

}  // namespace mix_proposal_detail

// Strict, then mix_proposal_valid against `lim`.
inline bool parse_mix_balance_proposal(const json::Value& root, const MixLimits& lim, MixBalanceProposal& out,
                                       std::string& error) {
    namespace tj = tonematch_json;
    using namespace mix_proposal_detail;
    std::int64_t schema = 0;
    MixBalanceProposal p;
    if (!tj::keys_ok(root, {"schema", "leader", "tracks", "levels", "bus", "residuals", "diff"},
                     {"schema", "leader", "tracks", "bus", "residuals", "diff"}, kDoc, error) ||
        !tj::read_int(root, "schema", schema, kDoc, error) || !tj::read_string(root, "leader", p.leader, kDoc, error))
        return false;
    if (schema != kMixBalanceProposalSchema) {
        error = "mix proposal: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    const json::Value* tracks = root.find("tracks");
    const json::Value* residuals = root.find("residuals");
    const json::Value* diff = root.find("diff");
    if (!tracks->is_array() || !residuals->is_array() || !diff->is_array()) {
        error = "mix proposal: 'tracks', 'residuals' and 'diff' must be arrays";
        return false;
    }
    // Optional: a proposal that moves no fader does not carry the key.
    if (const json::Value* levels = root.find("levels"); levels && !parse_level_moves(*levels, p.levels, error)) return false;
    if (!read_steps(*root.find("bus"), p.bus, error)) return false;
    for (const auto& o : tracks->items()) {
        TrackChain t;
        if (!tj::keys_ok(o, {"track_id", "steps"}, {"track_id", "steps"}, kDoc, error) ||
            !tj::read_string(o, "track_id", t.track_id, kDoc, error) || !read_steps(*o.find("steps"), t.chain, error))
            return false;
        p.tracks.push_back(std::move(t));
    }
    for (const auto& o : residuals->items()) {
        FeatureResidual r;
        if (!proposal_detail::read_residual(o, r, error)) return false;
        p.residuals.push_back(std::move(r));
    }
    for (const auto& d : diff->items()) {
        if (!d.is_string()) {
            error = "mix proposal: a diff line is not a string";
            return false;
        }
        p.diff.push_back(d.text());
    }
    if (!mix_proposal_valid(p, lim, error)) return false;
    out = std::move(p);
    return true;
}

}  // namespace sonora::analyze
