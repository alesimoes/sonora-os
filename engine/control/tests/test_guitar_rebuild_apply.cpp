// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's proposal as a mix.plan.apply (ADR-0379 §2): the plan
// puts the corrective AS EQ on the guitar strip and builds each layer's
// bus, send and chain; through MixAssistService it is one Compound, one
// undo step, that the undo takes back to the session exactly; a stale apply
// and a proposal the session cannot take whole change nothing.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "model_test.h"
#include "sonora/guitar_rebuild_plan.h"
#include "sonora/mix_assist_service.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"

using namespace model_test;
using namespace sonora;

namespace {

class NoAnalysis : public MixAnalysisRunner {
public:
    void request(const model::Snapshot&, const std::string&) override {}
    std::shared_ptr<const MeasuredMix> latest() override { return nullptr; }
    bool running() override { return false; }
    void reset() override {}
};

// Refuses one URI, as a host without that plugin would.
class Without : public PluginCatalog {
public:
    explicit Without(std::string uri) : uri_(std::move(uri)) {}
    bool resolves(const std::string& uri) const override { return uri != uri_; }

private:
    std::string uri_;
};

api::RebuildLayer layer(const char* name, double lo, double hi, double send_db, double width) {
    api::RebuildLayer l;
    l.name = name;
    l.low_hz = lo;
    l.high_hz = hi;
    l.send_db = send_db;
    l.drive_db = 9.0;
    l.width_pct = width;
    return l;
}

// A body layer (band within the AS EQ's reach) and a presence layer with a
// notch and width; a corrective EQ of a high-pass and five bells, so the
// fifth bell needs a second AS EQ.
api::RebuildProposal proposal() {
    api::RebuildProposal p;
    using K = api::RebuildEqKind;
    p.corrective_eq = {{K::HighPass, 90.0, 0.0, 0.7}, {K::Bell, 300.0, -3.0, 1.2},
                       {K::Bell, 800.0, 1.5, 1.0},    {K::Bell, 2500.0, 2.0, 1.0},
                       {K::Bell, 3300.0, -4.0, 4.0},  {K::Bell, 6000.0, -2.0, 2.0}};
    p.layers.push_back(layer("Gtr Body", 110.0, 1100.0, -12.0, 100.0));
    api::RebuildLayer presence = layer("Gtr Presence", 1200.0, 5000.0, -15.0, 120.0);
    presence.notch = true;
    presence.notch_hz = 3300.0;
    presence.notch_db = -4.0;
    presence.notch_q = 3.0;
    p.layers.push_back(presence);
    p.notes = {"presence cannot reach target: +0.8 dB short"};
    return p;
}

struct Doc {
    History h{new_session(SessionSettings{})};
    Ids ids{h.current()};
    Id guitar = 0;
    std::string err;

    Doc() {
        const AddTrack t = add_track(ids, "Gtr L", 2);
        if (h.apply(t, err)) guitar = t.track;
        else std::fprintf(stderr, "rig: %s\n", err.c_str());
    }
};

float param(const AddInsert& ai, const char* key) {
    for (const ParamValue& v : ai.params)
        if (v.key == key) return v.value;
    return -999.0f;
}

const Insert* insert_in(const std::vector<Insert>& list, const char* uri, std::uint8_t slot) {
    for (const Insert& i : list)
        if (i.plugin.id == uri && i.slot == slot) return &i;
    return nullptr;
}

const Bus* bus_named(const EditState& e, const char* name) {
    for (const Bus& b : e.buses)
        if (b.name == name) return &b;
    return nullptr;
}

int plan_has_every_step() {
    Doc s;
    Plan plan;
    std::string why;
    CHECK(plan_guitar_rebuild(s.h.current(), s.guitar, proposal(), plan, why));
    CHECK(plan.label == kMixAssistLabel);
    CHECK(plan.base_revision == s.h.current().revision);
    // 2 corrective EQs; per layer bus + send + EQ + Saturator (+ Imager).
    CHECK(plan.steps.size() == 2 + 4 + 5);
    const auto* eq = model::get_if<AddInsert>(&plan.steps.at(0).op);
    CHECK(eq != nullptr && eq->track == s.guitar && eq->slot == 0);
    CHECK(param(*eq, "hpf_on") == 1.0f && param(*eq, "hpf_freq") == 90.0f);
    CHECK(param(*eq, "bell4_freq") == 3300.0f && param(*eq, "bell4_gain") == -4.0f);
    CHECK(param(*eq, "lpf_on") == 0.0f && param(*eq, "low_shelf_on") == 0.0f);
    const auto* eq2 = model::get_if<AddInsert>(&plan.steps.at(1).op);
    CHECK(eq2 != nullptr && eq2->slot == 1 && param(*eq2, "bell1_freq") == 6000.0f);
    CHECK(param(*eq2, "hpf_on") == 0.0f && param(*eq2, "bell2_on") == 0.0f);
    const auto* send = model::get_if<AddSend>(&plan.steps.at(3).op);
    CHECK(send != nullptr && send->strip == s.guitar && send->mix.level_db == -12.0f);
    CHECK(plan.steps.at(3).needs == std::vector<std::size_t>{2});
    // The body's 1100 Hz is within the low-pass: no note about it.
    const auto* body_eq = model::get_if<AddInsert>(&plan.steps.at(4).op);
    CHECK(body_eq != nullptr && param(*body_eq, "lpf_freq") == 1100.0f);
    CHECK(param(*body_eq, "bell1_on") == 0.0f);
    const auto* imager = model::get_if<AddInsert>(&plan.steps.back().op);
    CHECK(imager != nullptr && imager->plugin.id == kImagerUri && imager->slot == 2);
    CHECK(param(*imager, "width_mid") == 120.0f && param(*imager, "width_low") == 100.0f);
    CHECK(plan.notes.size() == 1 && mentions(plan.notes.at(0).text, "+0.8 dB"));
    return 0;
}

int apply_is_one_step_and_undo_restores() {
    Doc s;
    const Snapshot before = s.h.current();
    Plan plan;
    api::MixPlanApply apply;
    std::string why;
    CHECK(plan_guitar_rebuild(before, s.guitar, proposal(), plan, why));
    CHECK(plan_to_mix_apply(plan, apply, why));
    NoAnalysis none;
    MixAssistService service(none);
    Compound c;
    CHECK(service.prepare_apply(before, api::encode_mix_plan_apply(apply), c, why));
    const std::size_t depth = s.h.undo_depth();
    if (!s.h.apply(Operation{c}, why)) std::fprintf(stderr, "  apply: %s\n", why.c_str());
    CHECK(s.h.undo_depth() == depth + 1);
    CHECK(s.h.undo_label() == kMixAssistLabel);

    const EditState& after = *s.h.current().edit;
    const Bus* body = bus_named(after, "Gtr Body");
    const Bus* presence = bus_named(after, "Gtr Presence");
    CHECK(body != nullptr && presence != nullptr);
    CHECK(insert_in(body->inserts, kEqUri, 0) && insert_in(body->inserts, kSaturatorUri, 1));
    CHECK(body->inserts.size() == 2);
    CHECK(insert_in(presence->inserts, kImagerUri, 2) != nullptr);
    const TrackEdit& gtr = *after.tracks.front();
    CHECK(gtr.inserts.size() == 2 && gtr.sends.size() == 2);
    const SendMix* level = s.h.current().mix.find_send(gtr.sends.at(1).id);
    CHECK(level != nullptr && level->level_db == -15.0f);

    CHECK(s.h.undo());
    CHECK(*s.h.current().edit == *before.edit);
    CHECK(s.h.current().edit->buses.empty());
    CHECK(s.h.current().edit->tracks.front()->inserts.empty());
    return 0;
}

int stale_apply_refused() {
    Doc s;
    Plan plan;
    api::MixPlanApply apply;
    std::string why;
    CHECK(plan_guitar_rebuild(s.h.current(), s.guitar, proposal(), plan, why));
    CHECK(plan_to_mix_apply(plan, apply, why));
    CHECK(s.h.apply(add_track(s.ids, "Gtr R", 2), why));
    NoAnalysis none;
    MixAssistService service(none);
    Compound c;
    CHECK(!service.prepare_apply(s.h.current(), api::encode_mix_plan_apply(apply), c, why));
    CHECK(why == api::kMixPlanStale);
    return 0;
}

int refuses_what_the_session_cannot_take() {
    Doc s;
    Plan plan;
    std::string why;
    CHECK(!plan_guitar_rebuild(s.h.current(), 424242, proposal(), plan, why));
    CHECK(mentions(why, "no audio track or aux bus"));

    AddBus taken;
    taken.bus = s.ids();
    taken.name = "Gtr Body";
    CHECK(s.h.apply(taken, why));
    CHECK(!plan_guitar_rebuild(s.h.current(), s.guitar, proposal(), plan, why));
    CHECK(mentions(why, "\"Gtr Body\" exists"));

    Doc t;
    const Without no_imager(kImagerUri);
    CHECK(!plan_guitar_rebuild(t.h.current(), t.guitar, proposal(), plan, why, &no_imager));
    CHECK(mentions(why, "AS Imager"));

    api::RebuildProposal bad = proposal();
    bad.layers.at(0).send_db = 12.0;   // past +6 dB: the analyser's bug
    CHECK(!plan_guitar_rebuild(t.h.current(), t.guitar, bad, plan, why));
    CHECK(plan.steps.empty());
    return 0;
}

int out_of_reach_value_is_fitted_with_a_note() {
    Doc s;
    api::RebuildProposal p = proposal();
    p.layers.at(0).high_hz = 950.0;   // the AS EQ's low-pass stops at 1 kHz
    Plan plan;
    std::string why;
    CHECK(plan_guitar_rebuild(s.h.current(), s.guitar, p, plan, why));
    const auto* body_eq = model::get_if<AddInsert>(&plan.steps.at(4).op);
    CHECK(body_eq != nullptr && param(*body_eq, "lpf_freq") == 1000.0f);
    bool noted = false;
    for (const PlanNote& n : plan.notes)
        noted = noted || (n.subject == "Gtr Body" && n.text.find("950") != std::string::npos);
    CHECK(noted);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += plan_has_every_step();
    failed += apply_is_one_step_and_undo_restores();
    failed += stale_apply_refused();
    failed += refuses_what_the_session_cannot_take();
    failed += out_of_reach_value_is_fitted_with_a_note();
    std::printf("%s\n", failed == 0 ? "PASS" : "FAIL");
    return failed;
}
