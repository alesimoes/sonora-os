// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apply for Seat as one Compound (spec 5.6): inserts on the lead in the first
// free slots, new aux returns with their insert and a send, one eq bell on
// each bed track; and every refusal that leaves the session untouched.
#include <algorithm>
#include <map>

#include "sonora/ui_vocal_glue/seat_apply.h"
#include "vocal_glue_test_support.h"

using namespace sonora::ui_vocal_glue;
using namespace sonora::ui_vocal_glue::test;
namespace model = sonora::model;
namespace analyze = sonora::analyze;

namespace {

class FakeResolver final : public sonora::ui_tone_match::PluginResolver {
public:
    bool resolve(const std::string& id, sonora::ui_tone_match::ResolvedPlugin& out, std::string& why) override {
        const auto it = keys.find(id);
        if (it == keys.end()) {
            why = "The " + id + " plugin is not installed here; nothing was applied.";
            return false;
        }
        out.ref.id = "urn:sonora:native:" + id;
        out.ref.name = id;
        out.param_keys = it->second;
        return true;
    }
    std::map<std::string, std::vector<std::string>> keys = {
        {"eq", {"hpf_freq", "bell1_freq", "bell1_gain", "bell1_q", "high_shelf_gain"}},
        {"deesser", {"frequency", "threshold", "range"}},
        {"compressor", {"threshold", "ratio", "attack", "release"}},
        {"saturator", {"drive", "mix"}},
        {"vocal_balance", {}},
        {"reverb", {"predelay", "decay"}},
        {"delay", {"feedback"}},
    };
};

std::vector<std::uint8_t> slots(int n) {
    std::vector<std::uint8_t> v;
    for (int i = 0; i < n; ++i) v.push_back(static_cast<std::uint8_t>(i));
    return v;
}

SeatSessionView session() {
    SeatSessionView s;
    s.lead = 7;
    s.tracks = {{7, "Lead Vox", slots(10), slots(10)}, {11, "Guitar 1", slots(10), {}}, {12, "Keys", slots(10), {}}};
    return s;
}

struct Ids {
    model::Id next = 100;
    std::function<model::Id()> fn = [this] { return next++; };
};

analyze::VocalGlueProposal checked_proposal() {
    analyze::VocalGlueProposal p = proposal();
    p.chain.steps.erase(p.chain.steps.begin() + 4);  // vocal_balance unchecked by default
    p.chain.steps.pop_back();                        // the slap: unchecked by default
    return p;
}

template <typename T>
std::vector<const T*> of(const SeatApplyPlan& plan) {
    std::vector<const T*> out;
    for (const auto& m : plan.compound.ops)
        if (const T* t = m.template get_if<T>()) out.push_back(t);
    return out;
}

int one_compound_with_every_block() {
    FakeResolver res;
    Ids ids;
    SeatApplyPlan plan;
    std::string why;
    CHECK(build_seat_plan(checked_proposal(), res, session(), ids.fn, plan, why));
    CHECK_EQ_STR(plan.compound.label, "Vocal Glue: seat");
    const auto inserts = of<model::AddInsert>(plan);
    // eq, deesser, compressor, saturator on the lead; reverb on its return; two bed cuts
    CHECK(inserts.size() == 7);
    CHECK(inserts[0]->track == 7 && inserts[0]->slot == 0 && inserts[0]->plugin.id == "urn:sonora:native:eq");
    CHECK(inserts[3]->track == 7 && inserts[3]->slot == 3 && inserts[3]->plugin.id == "urn:sonora:native:saturator");
    CHECK(inserts[0]->params.size() == 4 && inserts[0]->params[0].key == "hpf_freq");

    const auto buses = of<model::AddBus>(plan);
    const auto sends = of<model::AddSend>(plan);
    CHECK(buses.size() == 1 && buses[0]->name == "Glue Room");
    CHECK(inserts[4]->track == buses[0]->bus && inserts[4]->plugin.id == "urn:sonora:native:reverb");
    CHECK(sends.size() == 1 && sends[0]->strip == 7 && sends[0]->bus == buses[0]->bus);
    CHECK(sends[0]->mix.level_db == -18.0f);

    CHECK(inserts[5]->track == 11 && inserts[6]->track == 12);
    CHECK(inserts[5]->params[0].key == "bell1_freq" && inserts[5]->params[0].value == 2800.0f);
    CHECK(inserts[5]->params[1].key == "bell1_gain" && inserts[5]->params[1].value == -2.0f);
    return 0;
}

int ids_strictly_rise() {
    FakeResolver res;
    Ids ids;
    SeatApplyPlan plan;
    std::string why;
    CHECK(build_seat_plan(checked_proposal(), res, session(), ids.fn, plan, why));
    std::vector<model::Id> seen;
    for (const auto* i : of<model::AddInsert>(plan)) seen.push_back(i->insert);
    for (const auto* b : of<model::AddBus>(plan)) seen.push_back(b->bus);
    for (const auto* s : of<model::AddSend>(plan)) seen.push_back(s->send);
    std::sort(seen.begin(), seen.end());
    CHECK(std::adjacent_find(seen.begin(), seen.end()) == seen.end());
    return 0;
}

int the_slap_gets_its_own_return() {
    FakeResolver res;
    Ids ids;
    SeatApplyPlan plan;
    std::string why;
    analyze::VocalGlueProposal p = proposal();
    p.chain.steps.erase(p.chain.steps.begin() + 4);
    CHECK(build_seat_plan(p, res, session(), ids.fn, plan, why));
    const auto buses = of<model::AddBus>(plan);
    CHECK(buses.size() == 2 && buses[0]->name == "Glue Room" && buses[1]->name == "Glue Slap");
    const auto sends = of<model::AddSend>(plan);
    CHECK(sends.size() == 2 && sends[0]->slot == 0 && sends[1]->slot == 1);  // distinct send slots
    return 0;
}

int respects_the_slots_that_are_taken() {
    FakeResolver res;
    Ids ids;
    SeatApplyPlan plan;
    std::string why;
    SeatSessionView s = session();
    s.tracks[0].free_inserts = {2, 5, 6, 9};
    CHECK(build_seat_plan(checked_proposal(), res, s, ids.fn, plan, why));
    const auto inserts = of<model::AddInsert>(plan);
    CHECK(inserts[0]->slot == 2 && inserts[1]->slot == 5 && inserts[2]->slot == 6 && inserts[3]->slot == 9);
    return 0;
}

int refusals_apply_nothing() {
    FakeResolver res;
    Ids ids;
    SeatApplyPlan plan;
    std::string why;

    SeatSessionView few = session();
    few.tracks[0].free_inserts = {0, 1};
    CHECK(!build_seat_plan(checked_proposal(), res, few, ids.fn, plan, why));
    CHECK_EQ_STR(why, "Needs 4 free insert slots on Lead Vox; it has 2.");
    CHECK(plan.compound.ops.empty());

    FakeResolver no_eq;
    no_eq.keys.erase("eq");
    CHECK(!build_seat_plan(checked_proposal(), no_eq, session(), ids.fn, plan, why));
    CHECK(why.find("not installed") != std::string::npos);

    FakeResolver no_param;
    no_param.keys["deesser"] = {"frequency"};
    CHECK(!build_seat_plan(checked_proposal(), no_param, session(), ids.fn, plan, why));
    CHECK(why.find("no parameter 'threshold'") != std::string::npos);

    analyze::VocalGlueProposal gone = checked_proposal();
    gone.bed_cuts[0].track_id = "99";
    CHECK(!build_seat_plan(gone, res, session(), ids.fn, plan, why));
    CHECK(why.find("'99'") != std::string::npos);
    gone.bed_cuts[0].track_id = "7";  // the lead is not a bed track
    CHECK(!build_seat_plan(gone, res, session(), ids.fn, plan, why));
    gone.bed_cuts[0].track_id = "not a number";
    CHECK(!build_seat_plan(gone, res, session(), ids.fn, plan, why));

    SeatSessionView full_track = session();
    full_track.tracks[1].free_inserts.clear();
    CHECK(!build_seat_plan(checked_proposal(), res, full_track, ids.fn, plan, why));
    CHECK(why.find("Guitar 1") != std::string::npos);

    SeatSessionView no_sends = session();
    no_sends.tracks[0].free_sends.clear();
    CHECK(!build_seat_plan(checked_proposal(), res, no_sends, ids.fn, plan, why));
    CHECK(why.find("send slot") != std::string::npos);

    analyze::VocalGlueProposal duck = checked_proposal();
    duck.chain.steps.push_back(step(analyze::StepTarget::Bus, "compressor", {{"threshold", -24}}, "instruments"));
    CHECK(!build_seat_plan(duck, res, session(), ids.fn, plan, why));
    CHECK(why.find("ducking") != std::string::npos);

    CHECK(!build_seat_plan(analyze::VocalGlueProposal{}, res, session(), ids.fn, plan, why));
    return 0;
}

}  // namespace

int main() {
    int rc = 0;
    rc |= one_compound_with_every_block();
    rc |= ids_strictly_rise();
    rc |= the_slap_gets_its_own_return();
    rc |= respects_the_slots_that_are_taken();
    rc |= refusals_apply_nothing();
    return rc;
}
