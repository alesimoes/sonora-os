// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's engine service (ADR-0307) on a History, with the
// analysis cache faked: propose turns the native planners' plan into wire
// steps on the right revision; without a measurement it asks for one and
// says so; apply is one Compound whose undo step plus its receipt take the
// whole plan back, faders included; a stale revision and a member a plan
// cannot take back are refused.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "mix_planner_rig.h"
#include "model_test.h"
#include "sonora/api/mix_assist.h"
#include "sonora/api/refx_style.h"
#include "sonora/mix_assist_service.h"
#include "sonora/model/op_codec.h"

using namespace model_test;
using namespace sonora;
using namespace mix_rig;

namespace {

class FakeAnalysis : public MixAnalysisRunner {
public:
    void request(const model::Snapshot& at, const std::string& dir) override {
        ++requests;
        asked_revision = at.revision;
        asked_dir = dir;
    }
    std::shared_ptr<const MeasuredMix> latest() override { return result; }
    bool running() override { return requests > 0 && result == nullptr; }
    void reset() override {
        ++resets;
        result.reset();
    }

    std::shared_ptr<const MeasuredMix> result;
    int requests = 0;
    int resets = 0;
    std::uint64_t asked_revision = 0;
    std::string asked_dir;
};

std::shared_ptr<const MeasuredMix> measure(Rig& r) {
    auto m = std::make_shared<MeasuredMix>();
    m->revision = r.h.current().revision;
    std::string error;
    if (!analyse_session(r.h.current(), r.dir.string(), AnalysisHooks{}, m->analysis, error)) {
        std::fprintf(stderr, "  analysis: %s\n", error.c_str());
    }
    return m;
}

api::MixPlanReply decoded(const std::string& text) {
    api::MixPlanReply out;
    std::string why;
    if (!api::decode_mix_plan_reply(text, out, why)) std::fprintf(stderr, "  %s\n", why.c_str());
    return out;
}

// Every member of every step, as the interface sends them back on Apply.
api::MixPlanApply all_of(const api::MixPlanReply& plan) {
    api::MixPlanApply a;
    a.base_revision = plan.base_revision;
    for (const api::MixPlanStep& s : plan.steps) {
        for (const std::string& m : s.members) a.members.push_back(m);
    }
    return a;
}

int propose_gain_on_measured_session() {
    Rig r("_assist_gain");
    const Id snare = r.add("Snare", bursts(200, 0.9, 12000, 24000));
    const Id vocal = r.add("Vocal", tone(440, 0.01));
    CHECK(snare != 0 && vocal != 0);
    FakeAnalysis fake;
    fake.result = measure(r);
    MixAssistService service(fake);
    std::string reply, why;
    CHECK(service.propose(r.h.current(), r.dir.string(), "which=gain", reply, why));
    const api::MixPlanReply plan = decoded(reply);
    CHECK(plan.base_revision == r.h.current().revision);
    CHECK(plan.steps.size() == 2);
    CHECK(plan.steps.at(0).id == "gain.1" && plan.steps.at(1).id == "gain.2");
    for (const api::MixPlanStep& s : plan.steps) {
        CHECK(s.members.size() == 1);
        model::Operation op;
        CHECK(model::decode_operation(s.members.at(0), op, why));
        CHECK(op.holds<SetMix>());
        CHECK(mentions(s.reason, "LUFS"));
    }
    CHECK(!plan.diff.empty());
    CHECK(mentions(plan.diff.at(0), " -> "));
    // Measured at this revision: no new pass.
    CHECK(fake.requests == 0);
    // A bad scope never reaches a planner.
    CHECK(!service.propose(r.h.current(), r.dir.string(), "which=loud", reply, why));
    // ADR-0336: a style the library does not know is refused, never guessed.
    CHECK(!service.propose(r.h.current(), r.dir.string(), "which=space;style=concert_hall",
                           reply, why));
    CHECK(mentions(why, "not in the library"));
    // ADR-0346: a reference style is refused until a tool registers it, then
    // it plans; a new session forgets it.
    CHECK(!service.propose(r.h.current(), r.dir.string(), "which=space;style=refx:t1", reply, why));
    CHECK(mentions(why, "not in the library"));
    RefStyleValues values;
    values.decay_s = 2.6;
    CHECK(service.ref_styles().put("t1", values, why));
    CHECK(service.propose(r.h.current(), r.dir.string(), "which=space;style=refx:t1", reply, why));
    CHECK(!decoded(reply).steps.empty());
    service.reset();
    CHECK(!service.propose(r.h.current(), r.dir.string(), "which=space;style=refx:t1", reply, why));
    // ADR-0349: mix.refx.register fills the same store from the wire; a
    // value out of range is refused, not clamped, and registers nothing.
    // The reset above dropped the measurement too; the planner needs it back.
    fake.result = measure(r);
    api::RefStyleRegistration w;
    w.tag = "r0123456789ab";
    w.decay_s = 1.5;
    w.predelay_ms = 10.0;
    w.size = 0.7;
    w.low_cut_hz = 150.0;
    w.high_cut_hz = 9000.0;
    w.width = 1.0;
    w.wet_db = -14.0;
    api::RefStyleRegistration loud = w;
    loud.wet_db = 3.0;
    CHECK(!register_ref_style(service.ref_styles(), api::encode_ref_style(loud), reply, why));
    CHECK(mentions(why, "wet_db"));
    CHECK(service.ref_styles().all().empty());
    CHECK(!register_ref_style(service.ref_styles(), "tag=x;path=/a.wav", reply, why));
    CHECK(register_ref_style(service.ref_styles(), api::encode_ref_style(w), reply, why));
    CHECK(reply == "refx:r0123456789ab plate");
    SpaceStyle got;
    CHECK(service.ref_styles().find("refx:r0123456789ab", got) && got.kind == SpaceKind::Plate &&
          got.wet_db == -14.0 && got.decay_s == 1.5);
    CHECK(service.propose(r.h.current(), r.dir.string(), "which=space;style=refx:r0123456789ab",
                          reply, why));
    service.reset();
    CHECK(service.ref_styles().all().empty());
    return 0;
}

// ADR-0347: the plan's notes reach the wire under the step naming their
// subject, and one no step names under the last step.
int notes_go_under_their_step() {
    Rig r("_assist_notes");
    const Id kick = r.add("Kick", tone(60, 0.5));
    const Id vox = r.add("Vox", tone(440, 0.1));
    CHECK(kick != 0 && vox != 0);
    model::Plan plan;
    plan.label = kMixAssistLabel;
    plan.base_revision = r.h.current().revision;
    for (const Id id : {kick, vox}) {
        model::SetMix set{*r.h.current().mix.find(id)};
        set.mix.gain_db -= 2.0f;
        plan.steps.push_back({set, std::string("Trim ") + (id == kick ? "Kick" : "Vox"), "", {}});
    }
    plan.notes = {{"Track Kick", "kick: kept dry"}, {"Drum Plate", "refused (send_too_wet)"}};
    api::MixPlanReply wire;
    std::string why;
    CHECK(to_wire_plan(r.h.current(), plan, api::MixPlanScope::Space, wire, why));
    CHECK(wire.steps.size() == 2);
    CHECK(wire.steps.at(0).notes == std::vector<std::string>{"Track Kick: kick: kept dry"});
    CHECK(wire.steps.at(1).notes ==
          std::vector<std::string>{"Drum Plate: refused (send_too_wet)"});
    api::MixPlanReply back;
    CHECK(api::decode_mix_plan_reply(api::encode_mix_plan_reply(wire), back, why) && back == wire);
    return 0;
}

int propose_without_measurement_asks_for_one() {
    Rig r("_assist_unmeasured");
    CHECK(r.add("Kick", tone(60, 0.5)) != 0);
    CHECK(r.add("Snare", bursts(200, 0.9, 12000, 24000)) != 0);
    FakeAnalysis fake;
    MixAssistService service(fake);
    std::string reply, why;
    CHECK(!service.propose(r.h.current(), r.dir.string(), "which=gain", reply, why));
    CHECK(mentions(why, "being measured"));
    CHECK(fake.requests == 1);
    CHECK(fake.asked_revision == r.h.current().revision && fake.asked_dir == r.dir.string());
    // The bus planner reads names, not levels: it still proposes.
    CHECK(service.propose(r.h.current(), r.dir.string(), "which=buses", reply, why));
    CHECK(!decoded(reply).steps.empty());
    // Features answer at once, unmeasured.
    CHECK(service.features(r.h.current(), r.dir.string(), 256, reply, why));
    CHECK(mentions(reply, "\"measured\": false"));
    CHECK(mentions(reply, "\"Kick\""));
    return 0;
}

int apply_is_one_undo_with_its_values() {
    Rig r("_assist_apply");
    const Id kick = r.add("Kick", tone(60, 0.5));
    const Id snare = r.add("Snare", bursts(200, 0.9, 12000, 24000));
    CHECK(kick != 0 && snare != 0);
    FakeAnalysis fake;
    fake.result = measure(r);
    MixAssistService service(fake);
    std::string reply, why;
    CHECK(service.propose(r.h.current(), r.dir.string(), "which=all", reply, why));
    const api::MixPlanReply plan = decoded(reply);
    CHECK(plan.steps.size() >= 3);   // fader trims, a drum bus, its routing

    const Snapshot before = r.h.current();
    const std::size_t depth = r.h.undo_depth();
    model::Compound c;
    CHECK(service.prepare_apply(before, r.dir.string(), api::encode_mix_plan_apply(all_of(plan)), c, why));
    CHECK(c.label == kMixAssistLabel);
    CHECK(c.ops.size() == plan.steps.size());
    CHECK(r.h.apply(model::Operation{c}, why));
    const bool pushed = r.h.undo_depth() == depth + 1;
    CHECK(pushed);
    CHECK(r.h.undo_label() == kMixAssistLabel);
    CHECK(gain_of(r.h.current(), kick) != gain_of(before, kick) ||
          gain_of(r.h.current(), snare) != gain_of(before, snare));
    service.applied(before, c, r.h.current().revision, pushed);

    const MixAssistReceipt* receipt = service.receipt_for(r.h.current().revision);
    CHECK(receipt != nullptr);
    if (receipt == nullptr) return 0;
    CHECK(!receipt->restore.ops.empty());
    // What the engine's Undo does: the step, then the values.
    CHECK(r.h.undo());
    CHECK(r.h.apply(model::Operation{receipt->restore}, why));
    CHECK(*r.h.current().edit == *before.edit);
    CHECK(r.h.current().mix.tracks == before.mix.tracks);
    CHECK(r.h.undo_depth() == depth);
    // Any later revision is not the apply's any more.
    CHECK(service.receipt_for(r.h.current().revision) == nullptr);
    return 0;
}

int stale_and_unrevertible_are_refused() {
    Rig r("_assist_refused");
    const Id kick = r.add("Kick", tone(60, 0.5));
    CHECK(kick != 0);
    FakeAnalysis fake;
    MixAssistService service(fake);
    std::string why, bytes;
    SetMix trim{*r.h.current().mix.find(kick)};
    trim.mix.gain_db = -6.0f;
    CHECK(model::encode_operation(model::Operation{trim}, bytes, why));

    api::MixPlanApply apply;
    apply.base_revision = r.h.current().revision - 1;
    apply.members = {bytes};
    model::Compound c;
    CHECK(!service.prepare_apply(r.h.current(), r.dir.string(), api::encode_mix_plan_apply(apply), c, why));
    CHECK(why == api::kMixPlanStale);

    apply.base_revision = r.h.current().revision;
    CHECK(service.prepare_apply(r.h.current(), r.dir.string(), api::encode_mix_plan_apply(apply), c, why));
    CHECK(c.ops.size() == 1);

    // A setting History cannot take back, inside a plan, is refused.
    std::string settings;
    CHECK(model::encode_operation(model::Operation{SetSettings{r.h.current().settings}},
                                  settings, why));
    apply.members = {bytes, settings};
    CHECK(!service.prepare_apply(r.h.current(), r.dir.string(), api::encode_mix_plan_apply(apply), c, why));
    CHECK(mentions(why, "member 2") && mentions(why, "cannot take back"));

    // A compound inside the plan is refused too.
    model::Compound nested;
    nested.ops.push_back(trim);
    std::string nested_bytes;
    CHECK(model::encode_operation(model::Operation{nested}, nested_bytes, why));
    apply.members = {nested_bytes};
    CHECK(!service.prepare_apply(r.h.current(), r.dir.string(), api::encode_mix_plan_apply(apply), c, why));
    CHECK(mentions(why, "compound"));

    apply.members = {"not json"};
    CHECK(!service.prepare_apply(r.h.current(), r.dir.string(), api::encode_mix_plan_apply(apply), c, why));
    CHECK(mentions(why, "member 1"));
    return 0;
}

int restore_skips_what_the_apply_adds() {
    Rig r("_assist_restore");
    const Id kick = r.add("Kick", tone(60, 0.5));
    CHECK(kick != 0);
    const Snapshot before = r.h.current();
    model::Compound c;
    SetMix a{*before.mix.find(kick)};
    a.mix.gain_db = -3.0f;
    SetMix b = a;
    b.mix.gain_db = -9.0f;
    BusMix fresh;
    fresh.bus = 9999;   // a bus the compound itself would add
    c.ops = {a, b, SetBusMix{fresh}};
    const model::Compound restore = restore_values(before, c);
    CHECK(restore.ops.size() == 1);   // one per strip, nothing for the new bus
    CHECK(restore.ops.size() == 1 &&
          restore.ops[0].get_if<SetMix>()->mix.gain_db == before.mix.find(kick)->gain_db);
    return 0;
}

int reset_drops_receipt_and_analysis() {
    Rig r("_assist_reset");
    CHECK(r.add("Kick", tone(60, 0.5)) != 0);
    FakeAnalysis fake;
    fake.result = measure(r);
    MixAssistService service(fake);
    service.applied(r.h.current(), model::Compound{}, r.h.current().revision, true);
    CHECK(service.receipt_for(r.h.current().revision) != nullptr);
    // Carried past an Undo, waiting for its Redo: the closed session's too.
    service.rebase(r.h.current().revision, r.h.current().revision + 1);
    CHECK(service.receipt_for(r.h.current().revision + 1) != nullptr);
    service.reset();
    CHECK(service.receipt_for(r.h.current().revision) == nullptr);
    CHECK(service.receipt_for(r.h.current().revision + 1) == nullptr);
    CHECK(fake.resets == 1 && fake.result == nullptr);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += propose_gain_on_measured_session();
    failed += notes_go_under_their_step();
    failed += propose_without_measurement_asks_for_one();
    failed += apply_is_one_undo_with_its_values();
    failed += stale_and_unrevertible_are_refused();
    failed += restore_skips_what_the_apply_adds();
    failed += reset_drops_receipt_and_analysis();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("mix_assist_service: ok");
    return 0;
}
