// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/analyze/master_planner.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/analyze/master_loudness_owner.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/operations.h"

namespace sonora::analyze {
namespace {

struct PluginName {
    const char* id;
    const char* name;
};
constexpr PluginName kNames[] = {{"eq", "Sonora EQ"},
                                 {"multiband", "Sonora Multiband"},
                                 {"imager", "Sonora Imager"},
                                 {"mastering", "Sonora Mastering Console"}};

const char* display_name(const std::string& id) {
    for (const auto& n : kNames)
        if (id == n.id) return n.name;
    return "";
}

std::string text(const char* f, double a = 0.0, double b = 0.0, double c = 0.0) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

double value_of(const ProposalStep& s, const std::string& id, double fallback) {
    for (const auto& p : s.params)
        if (p.id == id) return p.value;
    return fallback;
}

// What each step does, from its own values, for the plan's reason column.
std::string reason_for(const ProposalStep& s, const MasterReport& r) {
    std::string out;
    auto line = [&out](const std::string& l) {
        if (!out.empty()) out += '\n';
        out += l;
    };
    if (s.plugin_id == "eq") {
        for (int k = 1; k <= 4; ++k) {
            const std::string p = "bell" + std::to_string(k);
            if (value_of(s, p + "_on", 0.0) < 0.5) continue;
            line(text("Cut %.1f dB at %.0f Hz (Q %.1f): the mix is above the target curve there",
                      value_of(s, p + "_gain", 0.0), value_of(s, p + "_freq", 0.0), value_of(s, p + "_q", 1.0)));
        }
        if (value_of(s, "hpf_on", 0.0) > 0.5) line(text("High-pass at %.0f Hz: sub-bass as strong as the bass", value_of(s, "hpf_freq", 25.0)));
        if (std::abs(value_of(s, "output", 0.0)) > 0.05) line(text("Output %+.1f dB: the level move past the console's own range", value_of(s, "output", 0.0)));
    } else if (s.plugin_id == "multiband") {
        line("Gentle compression only on the bands whose short-term level swings (ratio at most 3:1)");
    } else if (s.plugin_id == "imager") {
        line(text("Low width %.0f %% below %.0f Hz: bass toward mono; mid and high within 15 %% of 100 %%",
                  value_of(s, "width_low", 100.0), value_of(s, "low_xover", 120.0)));
    } else {
        line(text("Loudness: %.0f LUFS target, true-peak ceiling %.1f dBTP; auto-level stays off", r.target.lufs,
                  r.target.ceiling_dbtp));
        line(text("Cost: gain reduction up to %.1f dB (average %.1f dB), crest %.1f to %.1f dB", r.cost.gr_peak_db,
                  r.cost.gr_average_db, r.cost.crest_before_db) + text(" ... %.1f dB", r.cost.crest_after_db));
        if (r.cost.turn_down_db > 0.0)
            line(text("A service that normalises to %.0f LUFS turns this down %.1f dB: that much crest for nothing",
                      r.cost.destination_lufs, r.cost.turn_down_db));
    }
    return out;
}

model::PluginRef plugin_ref(const std::string& id) {
    model::PluginRef ref;
    ref.format = model::PluginFormat::Lv2;
    ref.id = "urn:sonora:native:" + id;
    ref.name = std::string(display_name(id)) + kMasterAssistantTag;
    ref.version = "1";
    return ref;
}

std::vector<model::ParamValue> values_of(const ProposalStep& s) {
    std::vector<model::ParamValue> v;
    for (const auto& p : s.params) v.push_back({p.id, static_cast<float>(p.value)});
    return v;
}

// The console is the last stage and holds the ceiling; auto-level is off:
// what makes the Bounce window read "loudness owned" (master_loudness_owner.h).
bool console_is_valid(const ChainProposal& c, std::string& error) {
    if (c.steps.empty() || c.steps.back().plugin_id != "mastering") {
        error = "master: the chain must end with the mastering console, which holds the ceiling";
        return false;
    }
    const ProposalStep& con = c.steps.back();
    if (value_of(con, "auto_level", 1.0) > 0.5 || !std::any_of(con.params.begin(), con.params.end(),
                                                                [](const ProposalParam& p) { return p.id == "ceiling"; })) {
        error = "master: the console needs its ceiling set and auto-level off";
        return false;
    }
    return true;
}

}  // namespace

bool MasterAssistantPlanner::propose(const model::Snapshot& at, model::Plan& out, std::string& error) {
    using namespace model;
    if (!at.edit) {
        error = "master: the session is empty";
        return false;
    }
    if (report_.fix_in_mix) {
        error = "master: fix in the mix: " + report_.fix_in_mix_reason;
        return false;
    }
    if (!master_report_valid(report_, error) || !console_is_valid(report_.proposal, error)) return false;

    // The previous assistant chain goes; whatever else the Master holds stays,
    // and the new chain sits after it so the console is still the last stage.
    Plan plan;
    std::vector<const Insert*> old_chain;
    int last_foreign = -1;
    for (const Insert& ins : at.edit->master_inserts) {
        if (has_master_assistant_tag(ins.plugin.name)) {
            old_chain.push_back(&ins);
            continue;
        }
        last_foreign = std::max<int>(last_foreign, ins.slot);
        plan.notes.push_back({"Master insert " + std::to_string(ins.slot + 1) + ", " + ins.plugin.name,
                              "already on the Master: not adjusted, and part of what was analysed"});
    }
    const std::size_t count = report_.proposal.steps.size();
    const int first_slot = last_foreign + 1;
    if (first_slot + static_cast<int>(count) > static_cast<int>(kInsertSlots)) {
        error = "master: not enough free insert slots on the Master for the chain";
        return false;
    }

    plan.label = "Master Assistant";
    plan.base_revision = at.revision;
    for (const Insert* ins : old_chain)
        plan.steps.push_back({RemoveInsert{ins->id}, "Replace the previous Master Assistant chain: remove " + ins->plugin.name,
                              "A new analysis replaces the chain an earlier one added", {}});
    Id next = at.next_id;
    for (std::size_t i = 0; i < count; ++i) {
        const ProposalStep& s = report_.proposal.steps[i];
        AddInsert op;
        op.track = kMasterOutput;
        op.insert = next++;
        op.slot = static_cast<std::uint8_t>(first_slot + static_cast<int>(i));
        op.plugin = plugin_ref(s.plugin_id);
        op.params = values_of(s);
        plan.steps.push_back({op, std::string("Add ") + display_name(s.plugin_id) + " to the Master", reason_for(s, report_), {}});
    }

    for (const FeatureResidual& x : report_.proposal.residuals)
        if (x.verdict != Verdict::Green)
            plan.notes.push_back({std::string("Measured: ") + x.value + " (" + verdict_name(x.verdict) + ")", x.note});
    plan.notes.push_back({"A/B loudness match",
                          text("The louder side is turned down %.2f dB so tone and dynamics are compared, not level",
                               -report_.matched_ab_gain_db)});
    plan.notes.push_back({"Loudness owner", "The console holds the target and ceiling; the Bounce window opens with Normalise off"});

    const std::string problem = plan_problem(plan);
    if (!problem.empty()) {
        error = problem;
        return false;
    }
    out = std::move(plan);
    return true;
}

}  // namespace sonora::analyze
