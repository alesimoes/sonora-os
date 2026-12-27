// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master Assistant as a PlanSource on a real History (ADR-0038, ADR-0318
// §6): Apply is one plan and one undo step, the Master chain comes back
// bit-exact on undo, a re-run replaces the previous assistant chain and keeps
// foreign inserts, "fix in the mix" proposes nothing, and the loudness
// ownership rule tells the Bounce window when the master chain owns loudness.
#include <cstdio>
#include <string>

#include "sonora/analyze/master_loudness_owner.h"
#include "sonora/analyze/master_planner.h"
#include "sonora/model/history.h"
#include "sonora/model/insert_strips.h"
#include "sonora/model/plan.h"

using namespace sonora::analyze;
using namespace sonora::model;

namespace {

int g_failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what.c_str());
        ++g_failures;
    }
}

ProposalStep step(const char* plugin, std::vector<ProposalParam> params) {
    ProposalStep s;
    s.plugin_id = plugin;
    s.params = std::move(params);
    return s;
}

MasterReport report(double ceiling_gain = 6.0) {
    MasterReport r;
    r.target = LoudnessTarget{};
    r.proposal.steps = {
        step("eq", {{"output", 0.0}, {"bell1_on", 1.0}, {"bell1_freq", 250.0}, {"bell1_gain", -3.5}, {"bell1_q", 2.0}}),
        step("imager", {{"low_xover", 120.0}, {"width_low", 30.0}, {"width_mid", 100.0}, {"width_high", 100.0}}),
        step("mastering", {{"gain", ceiling_gain}, {"ceiling", -2.0}, {"target_lufs", -12.0}, {"auto_level", 0.0},
                           {"latency", 1.0}, {"comp_ratio", 2.0}})};
    FeatureResidual x;
    x.family = "master";
    x.value = "integrated_lufs";
    x.distance = 0.1;
    x.tolerance = 0.5;
    x.verdict = verdict_for(0.1, 0.5);
    r.proposal.residuals.push_back(x);
    r.matched_ab_gain_db = -1.5;
    return r;
}

History fresh(const char* name) {
    SessionSettings settings;
    settings.name = name;
    return History{new_session(settings)};
}

void add_foreign(History& h, std::uint8_t slot) {
    AddInsert op;
    op.track = kMasterOutput;
    op.insert = h.current().next_id;
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, "urn:sonora:native:limiter", "AS Limiter", "1"};
    std::string err;
    check(h.apply(Operation{op}, err), "foreign insert added: " + err);
}

void add_plugin(History& h, std::uint8_t slot, const char* id, const char* name) {
    AddInsert op;
    op.track = kMasterOutput;
    op.insert = h.current().next_id;
    op.slot = slot;
    op.plugin = PluginRef{PluginFormat::Lv2, id, name, "1"};
    std::string err;
    check(h.apply(Operation{op}, err), std::string("insert added: ") + err);
}

std::vector<InsertMix> values_of(const Snapshot& s) {
    std::vector<InsertMix> v;
    for (const Insert& i : s.edit->master_inserts)
        if (const InsertMix* m = s.mix.find_insert(i.id)) v.push_back(*m);
    return v;
}

void test_refusals() {
    History h = fresh("refusals");
    std::string err;
    Plan plan;
    Snapshot empty;
    check(!MasterAssistantPlanner(report()).propose(empty, plan, err) && err.find("empty") != std::string::npos,
          "no session, no plan");

    MasterReport mix_problem = report();
    mix_problem.fix_in_mix = true;
    mix_problem.fix_in_mix_reason = "band 250 Hz is more than 6 dB off";
    check(!MasterAssistantPlanner(mix_problem).propose(h.current(), plan, err) &&
              err.find("fix in the mix") != std::string::npos && err.find("250 Hz") != std::string::npos,
          "fix in the mix proposes nothing, and says why");

    MasterReport no_console = report();
    no_console.proposal.steps.pop_back();
    check(!MasterAssistantPlanner(no_console).propose(h.current(), plan, err) && err.find("console") != std::string::npos,
          "a chain without the console (which holds the ceiling) is refused");
    MasterReport auto_on = report();
    auto_on.proposal.steps.back().params[3].value = 1.0;
    check(!MasterAssistantPlanner(auto_on).propose(h.current(), plan, err) && err.find("auto-level") != std::string::npos,
          "an assistant chain never carries auto-level");
    check(h.current().edit->master_inserts.empty(), "nothing changed");
}

void test_apply_and_undo() {
    History h = fresh("apply");
    std::string err;
    const Snapshot before = h.current();
    MasterAssistantPlanner planner(report());
    Plan plan;
    check(planner.propose(h.current(), plan, err), "propose: " + err);
    check(plan_problem(plan).empty(), "a valid plan");
    check(plan.label == "Master Assistant" && plan.base_revision == before.revision, "label and base revision");
    check(plan.steps.size() == 3, "one step per insert");
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        const auto* add = get_if<AddInsert>(&plan.steps[i].op);
        check(add && add->track == kMasterOutput && add->slot == i && add->insert >= before.next_id, "an AddInsert on the Master, in order");
        check(add && has_master_assistant_tag(add->plugin.name) && add->plugin.id.rfind("urn:sonora:native:", 0) == 0,
              "a native plugin, tagged as the assistant's");
        check(!plan.steps[i].reason.empty(), "every step says why");
    }
    const auto* console = get_if<AddInsert>(&plan.steps[2].op);
    check(console && console->plugin.id == "urn:sonora:native:mastering", "the console is last");

    PlanPreview prev;
    check(preview(h.current(), plan, Selection::all(plan), prev, err), "preview: " + err);
    PlanReceipt receipt;
    const std::uint64_t rev = h.current().revision;
    check(accept_plan(h, plan, Selection::all(plan), receipt, err), "accept: " + err);
    check(h.current().revision == rev + 1, "one revision: one step");
    check(h.current().edit->master_inserts.size() == 3, "three inserts on the Master");
    const LoudnessOwner owner = master_loudness_owner(h.current().edit->master_inserts, h.current().mix);
    check(owner.owned && owner.target_lufs == -12.0 && owner.ceiling_dbtp == -2.0, "the master chain owns loudness");
    check(loudness_owned_line(owner) == "Loudness set by the master chain (target -12 LUFS, -2 dBTP)", "the Bounce window line");
    check(undo_plan(h, receipt, err), "undo: " + err);
    check(*h.current().edit == *before.edit, "undo restores the session's edit state bit for bit");
    check(!master_loudness_owner(h.current().edit->master_inserts, h.current().mix).owned, "and loudness has no owner again");
    check(h.current().edit->master_inserts.empty(), "no insert left");
}

void test_replace_and_foreign() {
    History h = fresh("replace");
    std::string err;
    add_foreign(h, 0);
    Plan one;
    check(MasterAssistantPlanner(report(4.0)).propose(h.current(), one, err), "first plan: " + err);
    bool noted = false;
    for (const auto& n : one.notes) noted = noted || n.subject.find("AS Limiter") != std::string::npos;
    check(noted, "the foreign insert is named in the notes");
    const auto* first_add = get_if<AddInsert>(&one.steps[0].op);
    check(first_add && first_add->slot == 1, "the chain goes after the foreign insert");
    PlanReceipt r1;
    check(accept_plan(h, one, Selection::all(one), r1, err), "accept 1: " + err);
    check(h.current().edit->master_inserts.size() == 4, "foreign + three");

    const Snapshot after_one = h.current();
    const std::vector<InsertMix> values_one = values_of(after_one);
    Plan two;
    check(MasterAssistantPlanner(report(8.0)).propose(h.current(), two, err), "second plan: " + err);
    std::size_t removes = 0;
    for (const auto& s : two.steps) removes += get_if<RemoveInsert>(&s.op) ? 1 : 0;
    check(removes == 3, "the previous assistant chain is removed, all of it");
    PlanReceipt r2;
    check(accept_plan(h, two, Selection::all(two), r2, err), "accept 2: " + err);
    check(h.current().edit->master_inserts.size() == 4, "still foreign + three, not six");
    bool limiter_kept = false;
    for (const Insert& i : h.current().edit->master_inserts) limiter_kept = limiter_kept || (i.slot == 0 && i.plugin.name == "AS Limiter");
    check(limiter_kept, "the foreign insert is untouched");
    const LoudnessOwner now = master_loudness_owner(h.current().edit->master_inserts, h.current().mix);
    check(now.owned, "the new chain owns loudness");

    check(undo_plan(h, r2, err), "undo 2: " + err);
    check(h.current().edit->master_inserts == after_one.edit->master_inserts, "undo restores the Master chain exactly");
    check(values_of(h.current()) == values_one, "and its parameter values exactly");
}

void test_slots_run_out() {
    History h = fresh("full");
    for (std::uint8_t s = 0; s < 8; ++s) add_foreign(h, s);
    Plan plan;
    std::string err;
    check(!MasterAssistantPlanner(report()).propose(h.current(), plan, err) && err.find("slots") != std::string::npos,
          "a Master with no room for the chain is refused");
}

// ADR-0011 §3.5 classes against the Master's budget (master_cpu.h): the chain
// is refused when it, with what the Master already holds, costs too much.
void test_cpu_budget() {
    std::string err;
    Plan plan;
    {  // eq + imager + console (440/900 us) and a class C reverb (150/300): 590/1200, inside 600/1200
        History h = fresh("cpu_fits");
        add_plugin(h, 0, "urn:sonora:native:reverb", "AS Reverb");
        check(MasterAssistantPlanner(report()).propose(h.current(), plan, err), "a chain that fits beside a reverb: " + err);
        bool noted = false;
        for (const auto& n : plan.notes) noted = noted || (n.subject == "Master CPU" && n.text.find("590") != std::string::npos);
        check(noted, "the plan says what the Master costs (590 us of 600)");
    }
    {  // add a limiter (class C): 740/1500
        History h = fresh("cpu_over");
        add_plugin(h, 0, "urn:sonora:native:reverb", "AS Reverb");
        add_plugin(h, 1, "urn:sonora:native:limiter", "AS Limiter");
        check(!MasterAssistantPlanner(report()).propose(h.current(), plan, err) && err.find("budget") != std::string::npos &&
                  err.find("740") != std::string::npos && err.find("AS Reverb") != std::string::npos,
              "a Master with two class C inserts cannot take the chain: refused, and says what to remove: " + err);
        check(h.current().edit->master_inserts.size() == 2, "nothing changed");
    }
    {  // the full assistant chain (eq, multiband, imager, console: 500/1050) beside one class C: 650/1350
        MasterReport full = report();
        full.proposal.steps.insert(full.proposal.steps.begin() + 1, step("multiband", {{"b1_ratio", 1.8}, {"b1_threshold", -24.0}}));
        History h = fresh("cpu_full");
        check(MasterAssistantPlanner(full).propose(h.current(), plan, err), "the full chain alone fits: " + err);
        add_plugin(h, 0, "urn:sonora:native:reverb", "AS Reverb");
        check(!MasterAssistantPlanner(full).propose(h.current(), plan, err) && err.find("650") != std::string::npos,
              "the full chain beside a reverb is over the budget (650 us)");
        // A bypassed insert costs nothing; a third-party one is named, not counted.
        History g = fresh("cpu_third");
        add_plugin(g, 0, "urn:lv2:vendor:thing", "Some Third-Party Thing");
        check(MasterAssistantPlanner(full).propose(g.current(), plan, err), "a third-party insert is not counted: " + err);
    }
    {  // the previous assistant chain does not count against the new one
        History h = fresh("cpu_replace");
        Plan one;
        MasterReport full = report();
        full.proposal.steps.insert(full.proposal.steps.begin() + 1, step("multiband", {{"b1_ratio", 1.8}}));
        check(MasterAssistantPlanner(full).propose(h.current(), one, err), "first full chain: " + err);
        PlanReceipt r;
        check(accept_plan(h, one, Selection::all(one), r, err), "accepted: " + err);
        check(MasterAssistantPlanner(full).propose(h.current(), plan, err), "a re-run replaces the old chain, it is not added to it: " + err);
    }
}

// "Dense" (PLR under 8 dB) is fix-in-the-mix for density alone: the chain still
// applies when it leaves the dynamics alone, and is refused when it would limit.
void test_dense_mix() {
    std::string err;
    Plan plan;
    History h = fresh("dense");
    MasterReport dense = report();
    dense.fix_in_mix = true;
    dense.dense_mix = true;
    dense.fix_in_mix_reason = "the mix is already dense (peak to loudness 6.0 dB): there is no dynamics left to trade for loudness";
    dense.before.integrated_lufs = -9.0;
    dense.after.integrated_lufs = -12.0;
    check(MasterAssistantPlanner(dense).propose(h.current(), plan, err), "a dense mix turned down to the target is applied: " + err);
    bool noted = false;
    for (const auto& n : plan.notes) noted = noted || (n.subject == "Dense mix" && n.text.find("-3.0") != std::string::npos);
    check(noted, "and the plan says what the chain does to it (-3.0 dB)");
    PlanReceipt rc;
    const Snapshot before = h.current();
    check(accept_plan(h, plan, Selection::all(plan), rc, err), "accepted: " + err);
    check(undo_plan(h, rc, err) && *h.current().edit == *before.edit, "one undo");

    MasterReport limits = dense;
    limits.cost.gr_peak_db = 2.0;
    check(!MasterAssistantPlanner(limits).propose(h.current(), plan, err) && err.find("gain reduction") != std::string::npos &&
              err.find("fix in the mix") != std::string::npos,
          "a dense mix whose chain would limit is refused, with the reason");
    MasterReport crushes = dense;
    crushes.cost.crest_before_db = 9.0;
    crushes.cost.crest_after_db = 6.0;
    check(!MasterAssistantPlanner(crushes).propose(h.current(), plan, err), "so is one that costs crest");
    MasterReport other = dense;
    other.dense_mix = false;  // fix in the mix for another reason (a band, the low end, the phase)
    check(!MasterAssistantPlanner(other).propose(h.current(), plan, err), "a mix that is wrong in another way is never applied");
}

void test_loudness_owner_rule() {
    History h = fresh("owner");
    std::string err;
    Plan plan;
    check(!master_loudness_owner(h.current().edit->master_inserts, h.current().mix).owned, "no chain, no owner: the bounce is as today");
    check(MasterAssistantPlanner(report()).propose(h.current(), plan, err), "plan: " + err);
    PlanReceipt receipt;
    check(accept_plan(h, plan, Selection::all(plan), receipt, err), "accept: " + err);
    const LoudnessOwner owner = master_loudness_owner(h.current().edit->master_inserts, h.current().mix);
    check(owner.owned, "owned");
    check(!bounce_normalise_default(owner, true), "Normalise opens off when the chain owns loudness");
    check(bounce_normalise_default(LoudnessOwner{}, true), "and as today (on) without one");
    check(override_warns(owner, 2.5) && !override_warns(owner, 0.0) && !override_warns(owner, -3.0),
          "an override that adds gain warns that peaks pass the ceiling");
    check(!override_warns(LoudnessOwner{}, 2.5), "no warning without an assistant chain");

    // A foreign insert after the console: the console is no longer the last stage.
    add_foreign(h, 5);
    check(!master_loudness_owner(h.current().edit->master_inserts, h.current().mix).owned,
          "something after the console takes loudness away from it");
}

// AS Mastering (ADR-0389) owns the loudness by its destination, once its
// limiter drives; no tag, whoever set it.
void test_mastering2_owns_loudness() {
    Insert console;
    console.id = 7;
    console.plugin.id = "urn:sonora:native:mastering2";
    console.plugin.name = "AS Mastering";
    MixState mix;
    const auto owner = [&](std::vector<ParamValue> values, bool bypass = false) {
        mix.inserts = {InsertMix{7, bypass, std::move(values), {}}};
        return master_loudness_owner({console}, mix);
    };
    check(!owner({}).owned, "a console nobody set leaves the bounce as it is");
    const LoudnessOwner streaming = owner({{"s13_drive", 4.0f}});
    check(streaming.owned && streaming.target_lufs == -14.0 && streaming.ceiling_dbtp == -1.0, "streaming by default");
    const LoudnessOwner cd = owner({{"s13_drive", 4.0f}, {"destination", 2.0f}});
    check(loudness_owned_line(cd) == "Loudness set by the master chain (target -9 LUFS, -0.3 dBTP)", "the CD's figures, in tenths");
    const LoudnessOwner own = owner({{"s13_drive", 4.0f}, {"destination", 3.0f}, {"target_lufs", -11.5f}, {"ceiling_dbtp", -2.0f}});
    check(own.target_lufs == -11.5 && own.ceiling_dbtp == -2.0, "custom reads its two settings");
    check(!owner({{"s13_drive", 4.0f}}, true).owned, "bypassed: no owner");
    check(!owner({{"s13_drive", 4.0f}, {"s13_on", 0.0f}}).owned, "its limiter out: no owner");
}

}  // namespace

int main() {
    test_refusals();
    test_apply_and_undo();
    test_replace_and_foreign();
    test_slots_run_out();
    test_cpu_budget();
    test_dense_mix();
    test_loudness_owner_rule();
    test_mastering2_owns_loudness();
    if (g_failures) return 1;
    std::puts("analyze_master_plan: ok");
    return 0;
}
