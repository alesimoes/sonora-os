// SPDX-License-Identifier: GPL-3.0-or-later
#include "master_rules_seed.h"

#include <cstring>
#include <vector>

#include "sonora/native/mastering.h"

namespace sonora::analyze::master {
namespace {

// The console parameters the rule table speaks of. The ceiling, target,
// auto-level, latency and gain are the analytic seed's (the gain is the level
// move, calibrated by the searcher; the table's own gain is capped by its
// limiting allowance and would only be re-calibrated).
constexpr const char* kRuleParams[] = {"low_gain",  "lowmid_freq",    "lowmid_gain", "highmid_freq",
                                       "highmid_gain", "high_gain",   "comp_threshold", "comp_ratio",
                                       "sat_drive", "sat_mix",        "width"};

bool find_index(const char* id, std::uint32_t& index) {
    const native::Descriptor& d = native::mastering_descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i)
        if (std::strcmp(d.params[i].id, id) == 0) {
            index = i;
            return true;
        }
    return false;
}

bool ends_with(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

// The table has no eq cuts, multiband or imager moves: they start neutral
// (and are searched from there).
void neutralise(ProposalStep& s) {
    if (s.plugin_id == "eq") {
        ProposalStep n;
        n.target = s.target;
        n.plugin_id = s.plugin_id;
        for (const ProposalParam& p : s.params)
            if (p.id == "output") n.params.push_back(p);
        s = std::move(n);
        return;
    }
    for (ProposalParam& p : s.params) {
        if (s.plugin_id == "multiband") {
            if (ends_with(p.id, "_ratio")) p.value = 1.0;
            if (ends_with(p.id, "_threshold")) p.value = -12.0;
        }
        if (s.plugin_id == "imager" && p.id.rfind("width_", 0) == 0) p.value = 100.0;
    }
}

}  // namespace

ChainProposal rules_seed_from(const MasteringSuggestion& suggestion, const ChainProposal& analytic) {
    ChainProposal c = analytic;
    c.residuals.clear();
    for (ProposalStep& s : c.steps) {
        if (s.plugin_id != "mastering") {
            neutralise(s);
            continue;
        }
        for (const char* id : kRuleParams) {
            std::uint32_t index = 0;
            ProposalParam* p = find_param(s, id);
            if (p && find_index(id, index) && index < suggestion.values.size()) p->value = suggestion.values[index];
        }
    }
    return c;
}

bool build_rules_seed(const StereoBuffer& song, const MasteringRules& rules, const ChainProposal& analytic,
                      const LoudnessTarget& target, ChainProposal& out, std::string& error) {
    const std::vector<std::vector<float>> planar = {song.left, song.right};
    MemorySource source(planar, song.sample_rate);
    MixAnalysis analysis;
    if (!analyse_mix(source, RunOptions{}, analysis, error)) return false;
    MasteringConfig cfg;
    cfg.table = &rules;
    cfg.target_lufs = target.lufs;
    cfg.ceiling_dbtp = target.ceiling_dbtp;
    MasteringSuggestion suggestion;
    if (!suggest_mastering(analysis, cfg, suggestion, error)) return false;
    out = rules_seed_from(suggestion, analytic);
    return true;
}

}  // namespace sonora::analyze::master
