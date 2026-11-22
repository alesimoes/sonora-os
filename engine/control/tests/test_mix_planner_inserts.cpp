// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mix assistant puts the processor of each aux on it as an AddInsert step
// (ADR-0252, delivering ADR-0045 section 5): after the bus it needs, from the
// carried id counter, with the plugin catalog consulted first. Apply and undo
// take the bus, the sends and the insert together.

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "../src/mix_planner_inserts.h"
#include "mix_planner_rig.h"

using namespace model_test;
using namespace sonora;
using namespace mix_rig;

namespace {

// Resolves everything except the URIs it was told to refuse.
class FakeCatalog : public PluginCatalog {
public:
    explicit FakeCatalog(std::set<std::string> refused = {}) : refused_(std::move(refused)) {}
    bool resolves(const std::string& uri) const override { return refused_.count(uri) == 0; }

private:
    std::set<std::string> refused_;
};

std::vector<const PlanStep*> inserts_of(const Plan& p) {
    std::vector<const PlanStep*> v;
    for (const PlanStep& s : p.steps)
        if (model::holds_alternative<AddInsert>(s.op)) v.push_back(&s);
    return v;
}

const PlanNote* note_for(const Plan& p, const std::string& subject) {
    for (const PlanNote& n : p.notes)
        if (n.subject == subject) return &n;
    return nullptr;
}

// A kit, a bass and a vocal: every planner has something to say.
struct Band {
    Rig r{"_inserts"};
    MixAnalysis a;
    std::string error;
    bool ok = false;
    Band() {
        const Id kick = r.add("Kick", bursts(60, 0.8, 1200, 24000));
        const Id snare = r.add("Snare", bursts(200, 0.9, 1200, 24000));
        const Id hat = r.add("Hat", bursts(6000, 0.5, 500, 12000));
        const Id bass = r.add("Bass", tone(55, 0.3));
        const Id vocal = r.add("Lead Vocal", tone(440, 0.1));
        ok = kick != 0 && snare != 0 && hat != 0 && bass != 0 && vocal != 0 &&
             analyse_session(r.h.current(), r.dir.string(), AnalysisHooks{}, a, error);
    }
};

int test_parallel_inserts() {
    Band b;
    CHECK(b.ok);
    ParallelPlanner pp(b.a);
    Plan plan;
    CHECK(pp.propose(b.r.h.current(), plan, b.error));
    const auto ins = inserts_of(plan);
    CHECK(ins.size() == 2);   // the compressor on Drums Parallel, the saturator on Bass Saturation

    std::set<Id> ids;
    for (const PlanStep* s : ins) {
        const auto& ai = model::get<AddInsert>(s->op);
        CHECK(ai.slot == 0 && ai.plugin.format == model::PluginFormat::Lv2);
        CHECK(!ai.params.empty());
        CHECK(s->needs.size() == 1);
        const auto& bus = model::get<AddBus>(plan.steps[s->needs[0]].op);   // its own bus
        CHECK(bus.bus == ai.track);
        CHECK(ids.insert(ai.insert).second);
    }
    CHECK(model::get<AddInsert>(ins[0]->op).plugin.id == "urn:sonora:native:compressor");
    CHECK(model::get<AddInsert>(ins[1]->op).plugin.id == "urn:sonora:native:saturator");
    CHECK(ins[0]->title == "Put Sonora Compressor on Drums Parallel");
    // The old "put it yourself" note is gone.
    CHECK(note_for(plan, "Drums Parallel") == nullptr && note_for(plan, "Bass Saturation") == nullptr);
    CHECK(check_apply_and_undo(b.r, plan, true) == 0);
    return 0;
}

int test_space_inserts() {
    Band b;
    CHECK(b.ok);
    ReverbDelayPlanner sp(b.a);
    Plan plan;
    CHECK(sp.propose(b.r.h.current(), plan, b.error));
    const auto ins = inserts_of(plan);
    CHECK(ins.size() == 3);   // reverb and echo for the vocal, a room for the kit
    CHECK(model::get<AddInsert>(ins[0]->op).plugin.id == "urn:sonora:native:reverb");
    CHECK(model::get<AddInsert>(ins[1]->op).plugin.id == "urn:sonora:native:delay");
    CHECK(model::get<AddInsert>(ins[2]->op).plugin.id == "urn:sonora:native:reverb");
    // The kick feeds the drum room: its low cut sits on ADR-0335's 250 Hz floor.
    float room_low_cut = 0.0f;
    for (const ParamValue& v : model::get<AddInsert>(ins[2]->op).params)
        if (v.key == "low_cut") room_low_cut = v.value;
    CHECK(room_low_cut >= 250.0f);
    CHECK(check_apply_and_undo(b.r, plan, true) == 0);
    return 0;
}

int test_existing_bus_gets_no_insert() {
    Band b;
    CHECK(b.ok);
    AddBus existing;
    existing.bus = b.r.h.current().next_id;
    existing.name = "Bass Saturation";
    CHECK_APPLY(b.r.h, existing);
    CHECK(analyse_session(b.r.h.current(), b.r.dir.string(), AnalysisHooks{}, b.a, b.error));
    ParallelPlanner pp(b.a);
    Plan plan;
    CHECK(pp.propose(b.r.h.current(), plan, b.error));
    // Only the drums' aux is built; the bass's bus is the operator's.
    CHECK(inserts_of(plan).size() == 1);
    const PlanNote* n = note_for(plan, "Bass Saturation");
    CHECK(n != nullptr && mentions(n->text, "exists"));
    for (const PlanStep& s : plan.steps)
        if (const auto* ai = model::get_if<AddInsert>(&s.op))
            CHECK(ai->plugin.id == "urn:sonora:native:compressor");
    return 0;
}

int test_unloadable_plugin_is_a_note() {
    Band b;
    CHECK(b.ok);
    const FakeCatalog catalog({"urn:sonora:native:saturator"});
    ParallelPlanner pp(b.a, &catalog);
    Plan plan;
    CHECK(pp.propose(b.r.h.current(), plan, b.error));
    CHECK(inserts_of(plan).size() == 1);   // the compressor only
    const PlanNote* n = note_for(plan, "Bass Saturation");
    CHECK(n != nullptr && mentions(n->text, "cannot load") &&
          mentions(n->text, "urn:sonora:native:saturator"));
    CHECK(pp.suggestions().size() == 2);   // the data stays for the preview
    CHECK(check_apply_and_undo(b.r, plan, true) == 0);

    // Everything refused: the buses and sends are still planned, no insert.
    const FakeCatalog none({"urn:sonora:native:compressor", "urn:sonora:native:saturator",
                            "urn:sonora:native:reverb", "urn:sonora:native:delay"});
    Plan all;
    CHECK(propose_mix_plan(MixPlanKind::All, b.r.h.current(), b.a, all, b.error, nullptr, &none));
    CHECK(inserts_of(all).empty());
    CHECK(note_for(all, "Vocal Reverb") != nullptr);
    return 0;
}

int test_all_keeps_needs_and_ids_straight() {
    Band b;
    CHECK(b.ok);
    Plan all;
    CHECK(propose_mix_plan(MixPlanKind::All, b.r.h.current(), b.a, all, b.error));
    // Seven auxes (drums parallel, bass saturation, vocal reverb, vocal delay,
    // drum room, and the ambience planner's drum plate and drum big space for
    // the snare, ADR-0336), each with its insert.
    const auto ins = inserts_of(all);
    CHECK(ins.size() == 7);
    std::set<Id> used;
    for (std::size_t i = 0; i < all.steps.size(); ++i) {
        for (const std::size_t n : all.steps[i].needs) CHECK(n < i);
        Id id = 0;
        if (const auto* x = model::get_if<AddBus>(&all.steps[i].op)) id = x->bus;
        if (const auto* x = model::get_if<AddSend>(&all.steps[i].op)) id = x->send;
        if (const auto* x = model::get_if<AddInsert>(&all.steps[i].op)) id = x->insert;
        if (id != 0) CHECK(used.insert(id).second);   // no id twice across the planners
    }
    for (const PlanStep* s : ins) {
        const auto& ai = model::get<AddInsert>(s->op);
        CHECK(s->needs.size() == 1);
        // It needs the AddBus that made the bus it sits on, and no other.
        const auto* bus = model::get_if<AddBus>(&all.steps[s->needs[0]].op);
        CHECK(bus != nullptr && bus->bus == ai.track);
    }
    CHECK(check_apply_and_undo(b.r, all, true) == 0);
    return 0;
}

int test_reproposal_is_a_no_op() {
    Band b;
    CHECK(b.ok);
    Plan first;
    CHECK(propose_mix_plan(MixPlanKind::All, b.r.h.current(), b.a, first, b.error));
    PlanReceipt rc;
    CHECK(accept_plan(b.r.h, first, Selection::all(first), rc, b.error));
    CHECK(analyse_session(b.r.h.current(), b.r.dir.string(), AnalysisHooks{}, b.a, b.error));
    Plan again;
    ParallelPlanner pp(b.a);
    CHECK(!pp.propose(b.r.h.current(), again, b.error));   // nothing left to build
    ReverbDelayPlanner sp(b.a);
    CHECK(!sp.propose(b.r.h.current(), again, b.error));
    // Through the join no aux and no insert is added a second time.
    Plan second;
    propose_mix_plan(MixPlanKind::All, b.r.h.current(), b.a, second, b.error);
    CHECK(inserts_of(second).empty());
    for (const PlanStep& s : second.steps) CHECK(!model::holds_alternative<AddBus>(s.op));
    return 0;
}

int test_master_insert_helper() {
    Band b;
    CHECK(b.ok);
    Plan plan;
    plan.label = "Master chain";
    plan.base_revision = b.r.h.current().revision;
    model::Id next = b.r.h.current().next_id;
    const ProcessorSetting comp{"urn:sonora:native:compressor", "Sonora Compressor",
                                {{"ratio", 2.0f}}};
    const FakeCatalog catalog;
    CHECK(planner_detail::add_bus_insert(plan, planner_detail::kNoStep, model::kMasterOutput, comp,
                                         next, catalog, "Master"));
    CHECK(plan.steps.size() == 1 && plan.steps[0].needs.empty());
    CHECK(next == b.r.h.current().next_id + 1);
    PlanReceipt rc;
    CHECK(accept_plan(b.r.h, plan, Selection::all(plan), rc, b.error));
    CHECK(b.r.h.current().edit->master_inserts.size() == 1);
    CHECK(b.r.h.current().edit->master_inserts[0].plugin.id == "urn:sonora:native:compressor");
    CHECK(undo_plan(b.r.h, rc, b.error));
    CHECK(b.r.h.current().edit->master_inserts.empty());

    // The suite's catalog takes our URIs and nothing else.
    const NativeSuiteCatalog native;
    CHECK(native.resolves("urn:sonora:native:reverb") && !native.resolves("urn:other:reverb") &&
          !native.resolves("urn:sonora:native:"));
    return 0;
}

}  // namespace

int main() {
    if (test_parallel_inserts() != 0) return 1;
    if (test_space_inserts() != 0) return 1;
    if (test_existing_bus_gets_no_insert() != 0) return 1;
    if (test_unloadable_plugin_is_a_note() != 0) return 1;
    if (test_all_keeps_needs_and_ids_straight() != 0) return 1;
    if (test_reproposal_is_a_no_op() != 0) return 1;
    if (test_master_insert_helper() != 0) return 1;
    std::puts("test_mix_planner_inserts OK");
    return 0;
}
