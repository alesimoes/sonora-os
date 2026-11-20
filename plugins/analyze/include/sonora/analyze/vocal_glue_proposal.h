// SPDX-License-Identifier: GPL-3.0-or-later
//
// Vocal Glue, panel Seat's proposal (ADR-0312 §3). The vocal's own chain,
// its sends to new aux returns and the optional ducking compressor on a bus
// are one ChainProposal (chain_proposal.h, reused, not duplicated). What a
// ChainProposal cannot say - a cut on *another* track - is the bed cut list:
// at most three tracks, each one `eq` bell of at most 3 dB of cut. The UI
// maps the whole of it to existing insert/parameter/send/new-aux operations
// as one undo step; no new operation type. Offline only; allocates.
#pragma once

#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "sonora/analyze/chain_proposal.h"
#include "sonora/analyze/tonematch_json.h"

namespace sonora::analyze {

constexpr int kVocalGlueProposalSchema = 1;
constexpr std::size_t kMaxBedCuts = 3;
constexpr double kMaxBedCutDb = 3.0;

// The natives a Seat proposal may place (ADR-0312 §3); nothing else.
inline const std::vector<std::string>& vocal_glue_allowed_plugins() {
    static const std::vector<std::string> a = {"eq",           "deesser", "compressor", "saturator",
                                               "vocal_balance", "reverb",  "delay"};
    return a;
}

// A complementary cut on one bed track: an `eq` bell at the vocal's presence
// band. Gain in dB, -3..0.
struct BedCut {
    std::string track_id;
    double freq_hz = 3000.0;
    double gain_db = -2.0;
    double q = 1.0;
};

struct VocalGlueProposal {
    ChainProposal chain;          // vocal track, new aux returns, ducking bus
    std::vector<BedCut> bed_cuts;  // at most kMaxBedCuts
};

inline bool vocal_glue_proposal_valid(const VocalGlueProposal& p, std::string& error) {
    if (!proposal_valid(p.chain, vocal_glue_allowed_plugins(), error)) return false;
    if (p.bed_cuts.size() > kMaxBedCuts) {
        error = "vocal glue proposal: more than 3 bed cuts";
        return false;
    }
    for (std::size_t i = 0; i < p.bed_cuts.size(); ++i) {
        const BedCut& c = p.bed_cuts[i];
        if (c.track_id.empty() || !std::isfinite(c.freq_hz) || !(c.freq_hz > 20.0) || !(c.freq_hz < 20000.0) ||
            !std::isfinite(c.q) || !(c.q > 0.0) || !std::isfinite(c.gain_db) || c.gain_db > 0.0 ||
            c.gain_db < -kMaxBedCutDb) {
            error = "vocal glue proposal: bed cut " + std::to_string(i + 1) +
                    " needs a track, 20 Hz-20 kHz, q > 0 and a cut of 0..3 dB";
            return false;
        }
        for (std::size_t j = 0; j < i; ++j)
            if (p.bed_cuts[j].track_id == c.track_id) {
                error = "vocal glue proposal: two bed cuts on track '" + c.track_id + "'";
                return false;
            }
    }
    return true;
}

inline json::Value vocal_glue_proposal_json(const VocalGlueProposal& p) {
    using json::Value;
    using tonematch_json::num;
    Value cuts = Value::array();
    for (const auto& c : p.bed_cuts) {
        Value o = Value::object();
        o.set("track_id", Value::string(c.track_id));
        o.set("freq_hz", num(c.freq_hz));
        o.set("gain_db", num(c.gain_db));
        o.set("q", num(c.q));
        cuts.push(std::move(o));
    }
    Value root = Value::object();
    root.set("schema", Value::integer(kVocalGlueProposalSchema));
    root.set("chain", chain_proposal_json(p.chain));
    root.set("bed_cuts", std::move(cuts));
    return root;
}

// Strict and valid (vocal_glue_proposal_valid).
inline bool parse_vocal_glue_proposal(const json::Value& root, VocalGlueProposal& out, std::string& error) {
    namespace tj = tonematch_json;
    const char* doc = "vocal glue proposal";
    std::int64_t schema = 0;
    if (!tj::keys_ok(root, {"schema", "chain", "bed_cuts"}, {"schema", "chain", "bed_cuts"}, doc, error) ||
        !tj::read_int(root, "schema", schema, doc, error))
        return false;
    if (schema != kVocalGlueProposalSchema) {
        error = "vocal glue proposal: schema " + std::to_string(schema) + " is not supported";
        return false;
    }
    VocalGlueProposal p;
    if (!parse_chain_proposal(*root.find("chain"), vocal_glue_allowed_plugins(), p.chain, error)) return false;
    const json::Value* cuts = root.find("bed_cuts");
    if (!cuts->is_array()) {
        error = "vocal glue proposal: 'bed_cuts' is not an array";
        return false;
    }
    for (const auto& o : cuts->items()) {
        BedCut c;
        static const auto keys = {"track_id", "freq_hz", "gain_db", "q"};
        if (!tj::keys_ok(o, keys, keys, doc, error) || !tj::read_string(o, "track_id", c.track_id, doc, error) ||
            !tj::read_double(o, "freq_hz", c.freq_hz, doc, error) ||
            !tj::read_double(o, "gain_db", c.gain_db, doc, error) || !tj::read_double(o, "q", c.q, doc, error))
            return false;
        p.bed_cuts.push_back(std::move(c));
    }
    if (!vocal_glue_proposal_valid(p, error)) return false;
    out = std::move(p);
    return true;
}

}  // namespace sonora::analyze
