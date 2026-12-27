// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_mix_balance/mix_balance_apply.h"

#include <algorithm>
#include <cctype>

namespace sonora::ui_mix_balance {

namespace {

struct Chain {
    std::string key;
    const analyze::ChainProposal* proposal;
};

std::vector<Chain> chains_of(const analyze::MixBalanceProposal& p, Scope scope) {
    std::vector<Chain> out;
    if ((scope == Scope::All || scope == Scope::Bus) && !p.bus.steps.empty()) out.push_back({"bus", &p.bus});
    if (scope == Scope::All || scope == Scope::Tracks)
        for (const auto& t : p.tracks)
            if (!t.chain.steps.empty()) out.push_back({t.track_id, &t.chain});
    return out;
}

}  // namespace

std::string target_label(const std::string& target) {
    if (target == "reference") return target;
    if (target == "hip-hop") return "Hip-hop";
    if (target.empty()) return target;
    std::string s = target;
    s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

std::string apply_label(const std::string& target) { return "Mix Balance: " + target_label(target); }

std::string slots_text(std::size_t needed, const std::string& strip_name, std::size_t free) {
    return "Needs " + std::to_string(needed) + " free insert slot" + (needed == 1 ? "" : "s") + " on " + strip_name +
           "; it has " + std::to_string(free) + ".";
}

bool scope_has_steps(const analyze::MixBalanceProposal& p, Scope scope) { return !chains_of(p, scope).empty(); }

std::string slots_shortfall(const analyze::MixBalanceProposal& p, Scope scope, const StripLookup& strips) {
    for (const Chain& c : chains_of(p, scope)) {
        StripSlots s;
        if (!strips(c.key, s)) return "A strip of the proposal is not in this session.";
        if (c.proposal->steps.size() > s.free.size())
            return slots_text(c.proposal->steps.size(), c.key == "bus" ? "Bus" : s.name, s.free.size());
    }
    return {};
}

bool build_mix_apply(const analyze::MixBalanceProposal& p, Scope scope, const std::string& label,
                     PluginResolver& resolver, const StripLookup& strips,
                     const std::function<model::Id()>& reserve_id, model::Compound& out, std::string& why) {
    const std::vector<Chain> chains = chains_of(p, scope);
    if (chains.empty()) {
        why = "There is nothing to apply for this scope.";
        return false;
    }
    if (std::string s = slots_shortfall(p, scope, strips); !s.empty()) {
        why = s;
        return false;
    }
    model::Compound plan;
    plan.label = label;
    for (const Chain& c : chains) {
        StripSlots strip;
        strips(c.key, strip);
        for (std::size_t i = 0; i < c.proposal->steps.size(); ++i) {
            const analyze::ProposalStep& s = c.proposal->steps[i];
            ResolvedPlugin rp;
            if (!resolver.resolve(strip.channels == 1 ? s.plugin_id + "-mono" : s.plugin_id, rp, why)) return false;
            model::AddInsert op;
            op.track = strip.op_id;
            op.insert = reserve_id();
            op.slot = strip.free[i];
            op.plugin = rp.ref;
            for (const auto& q : s.params) {
                if (std::find(rp.param_keys.begin(), rp.param_keys.end(), q.id) == rp.param_keys.end()) {
                    why = "The " + s.plugin_id + " plugin has no parameter '" + q.id + "'; nothing was applied.";
                    return false;
                }
                op.params.push_back({q.id, static_cast<float>(q.value)});
            }
            plan.ops.push_back(std::move(op));
        }
    }
    out = std::move(plan);
    return true;
}

}  // namespace sonora::ui_mix_balance
