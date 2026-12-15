// SPDX-License-Identifier: GPL-3.0-or-later
//
// Guitar Rebuild's proposal (ADR-0379): the JSON round-trips exactly,
// malformed or out-of-range text is refused with a reason, the regions are
// the window's, and Apply is mix.plan.apply: the fake engine takes the
// members built from a proposal as one apply and refuses a stale one.
#include <algorithm>
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/fake_guitar_rebuild.h"
#include "sonora/api/guitar_rebuild.h"
#include "sonora/api/mix_assist.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;
using sonora::api::testing::fake_rebuild_proposal;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

bool refused(const std::string& json, const char* what) {
    RebuildProposal out;
    std::string why;
    if (decode_rebuild_proposal(json, out, why)) return false;
    return mentions(why, what);
}

std::string replace(std::string s, const std::string& from, const std::string& to) {
    const std::size_t at = s.find(from);
    if (at == std::string::npos) return "";
    return s.replace(at, from.size(), to);
}

void regions_are_the_windows() {
    CHECK(std::string(rebuild_region_name(RebuildRegion::Low)) == "low");
    CHECK(std::string(rebuild_region_name(RebuildRegion::Fizz)) == "fizz");
    CHECK(rebuild_region_low_hz(RebuildRegion::Body) == 150.0);
    CHECK(rebuild_region_high_hz(RebuildRegion::Presence) == 3500.0);
    CHECK(rebuild_region_high_hz(RebuildRegion::Fizz) == 9000.0);
}

void fake_proposal_round_trips() {
    const RebuildProposal sent = fake_rebuild_proposal();
    std::string why;
    CHECK(validate_rebuild_proposal(sent, why));
    const std::string json = encode_rebuild_proposal(sent);
    CHECK(mentions(json, "\"schema\":\"sonora.guitar_rebuild/2\""));
    RebuildProposal back;
    CHECK(decode_rebuild_proposal(json, back, why) && back == sent);
    CHECK(encode_rebuild_proposal(back) == json);
}

void awkward_values_cross_intact() {
    RebuildProposal p = fake_rebuild_proposal();
    p.layers[0].name = "Gtr \"Body\" \xc3\xa9\\";   // quote, UTF-8, backslash
    p.layers[0].send_db = -13.300000000000001;          // needs all 17 digits
    p.current.side_db[5] = -1e-300;
    p.notes.push_back("a/b");
    RebuildProposal back;
    std::string why;
    CHECK(decode_rebuild_proposal(encode_rebuild_proposal(p), back, why) && back == p);
    // A reader may write escapes we do not: é and white space.
    const std::string json =
        replace(encode_rebuild_proposal(p), "\xc3\xa9", "\\u00e9");
    CHECK(decode_rebuild_proposal(" \n" + json + "\t", back, why) && back == p);
}

void malformed_is_refused() {
    const std::string good = encode_rebuild_proposal(fake_rebuild_proposal());
    CHECK(refused("", "unexpected end"));
    CHECK(refused("[]", "not an object"));
    CHECK(refused(good + "x", "trailing"));
    CHECK(refused(replace(good, "sonora.guitar_rebuild/2", "sonora.guitar_rebuild/1"), "schema"));
    CHECK(refused(replace(good, "\"notes\":", "\"extra\":1,\"notes\":"), "unknown key"));
    CHECK(refused(replace(good, "\"schema\":", "\"notes\":[],\"schema\":"), "repeated key"));
    CHECK(refused(replace(good, "\"crest_db\":9", "\"crest\":9"), "unknown key"));
    CHECK(refused(replace(good, "\"notch\":true", "\"notch\":1"), "wrong type"));
    CHECK(refused(replace(good, "\"kind\":\"bell\"", "\"kind\":\"comb\""), "band kind"));
    CHECK(refused(replace(good, "\"band_db\":[-8,", "\"band_db\":["), "6 numbers"));
    CHECK(refused(replace(good, "\"drive_db\":6", "\"drive_db\":1e999"), "out of range"));
    CHECK(refused(replace(good, "\"name\":\"Gtr Body\"", "\"name\":\"Gtr\\u0001\""),
                  "control byte"));
}

void ranges_are_checked_never_clamped() {
    std::string why;
    RebuildProposal p = fake_rebuild_proposal();
    p.target.band_db[1] = p.current.band_db[1] + 6.5;
    CHECK(!validate_rebuild_proposal(p, why) && mentions(why, "target body"));
    p = fake_rebuild_proposal();
    p.layers[1].width_pct = 131.0;
    CHECK(!validate_rebuild_proposal(p, why) && mentions(why, "width"));
    p = fake_rebuild_proposal();
    p.layers[0].low_hz = p.layers[0].high_hz;
    CHECK(!validate_rebuild_proposal(p, why) && mentions(why, "band"));
    p = fake_rebuild_proposal();
    p.layers[1].notch_db = 1.0;
    CHECK(!validate_rebuild_proposal(p, why) && mentions(why, "notch"));
    p = fake_rebuild_proposal();
    p.layers[1].name = p.layers[0].name;
    CHECK(!validate_rebuild_proposal(p, why) && mentions(why, "two layers"));
    p = fake_rebuild_proposal();
    p.corrective_eq.resize(kMaxRebuildEqBands + 1);
    CHECK(!validate_rebuild_proposal(p, why) && mentions(why, "EQ bands"));
    CHECK(refused(encode_rebuild_proposal(p), "EQ bands"));
    p = fake_rebuild_proposal();
    p.layers.resize(kMaxRebuildLayers + 1, p.layers[0]);
    CHECK(refused(encode_rebuild_proposal(p), "layers"));
    p = fake_rebuild_proposal();
    p.predicted.low_mono_correlation = 1.5;
    CHECK(refused(encode_rebuild_proposal(p), "prediction"));
}

FakeEngine::Config capable() {
    FakeEngine::Config c;
    c.tracks = 2;
    c.capabilities.push_back(kCapabilityMixAssist);
    return c;
}

CommandReply send(FakeEngine& e, const CommandRequest& r) {
    const uint64_t seq = e.send(r);
    Inbox in;
    e.poll(in);
    for (const CommandReply& c : in.replies)
        if (c.seq == seq) return c;
    return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
}

// The engine slice turns each layer into AddBus, AddSend and AddInserts;
// here the members stand in as opaque bytes, which is all the wire reads.
void apply_is_one_mix_plan_apply() {
    FakeEngine e(capable());
    std::string error;
    CHECK(e.connect(error));
    MixPlanReply plan;
    plan.base_revision = 7;
    plan.steps.push_back({"guitar_rebuild.1", "Guitar Rebuild", "", {"m"}, {}});
    e.set_mix_plan(plan);

    const RebuildProposal p = fake_rebuild_proposal();
    MixPlanApply apply;
    apply.base_revision = 7;
    apply.members.push_back("eq on guitar strip");
    for (const RebuildLayer& l : p.layers) {
        apply.members.push_back("add bus " + l.name);
        apply.members.push_back("add send to " + l.name);
        apply.members.push_back("add inserts on " + l.name);
    }
    CHECK(apply.members.size() <= kMaxMixPlanMembers);
    CHECK(send(e, apply_mix_plan_request(apply)).result == DispatchResult::Ok);
    CHECK(e.mix_plan_applied().size() == 1 && e.mix_plan_applied()[0] == apply);

    apply.base_revision = 6;
    const CommandReply stale = send(e, apply_mix_plan_request(apply));
    CHECK(stale.result != DispatchResult::Ok && mentions(stale.message, kMixPlanStale));
    CHECK(e.mix_plan_applied().size() == 1);
}

}  // namespace

int main() {
    regions_are_the_windows();
    fake_proposal_round_trips();
    awkward_values_cross_intact();
    malformed_is_refused();
    ranges_are_checked_never_clamped();
    apply_is_one_mix_plan_apply();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
