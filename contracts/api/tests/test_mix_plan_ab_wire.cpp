// SPDX-License-Identifier: GPL-3.0-or-later
//
// mix.plan.ab (ADR-0347, protocol 114): the side and plan round-trip, the
// reply's trim crosses without a locale, malformed text and impossible
// trims are refused, the command is in the catalog, and the fake announces
// it only beside mix.assist and mix.ab_match.
#include <algorithm>
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/mix_plan_ab.h"
#include "sonora/command.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

MixPlanAb side_b() {
    MixPlanAb ab;
    ab.side = MixAbSide::B;
    ab.plan.base_revision = 41;
    ab.plan.members = {"m1", std::string("a\tb\nc\0d", 7)};
    return ab;
}

void catalog() {
    CHECK(kProtocolVersion == 114);
    CHECK(std::string(kCapabilityMixAbMatch) == "mix.ab_match");
    const sonora::CommandSpec* ab = sonora::find_command(kCommandMixPlanAb);
    CHECK(ab != nullptr && ab->takes_argument && sonora::is_engine_command(ab->id));
    for (const std::string& id : FakeEngine::engine_commands()) CHECK(id != kCommandMixPlanAb);
}

void argument_round_trips() {
    const MixPlanAb sent = side_b();
    const CommandRequest r = mix_plan_ab_request(sent);
    CHECK(r.command == std::string(kCommandMixPlanAb));
    CHECK(r.argument.rfind("side\tb\nrevision\t41\nmember\tm1\n", 0) == 0);
    MixPlanAb back;
    std::string why;
    CHECK(decode_mix_plan_ab(r.argument, back, why) && back == sent);
    MixPlanAb a;
    a.plan.base_revision = 41;   // side A: back to the document, no member
    CHECK(decode_mix_plan_ab(encode_mix_plan_ab(a), back, why) && back == a);
    for (const char* bad : {"", "side\tc\nrevision\t1\nmember\tm\n", "revision\t1\nmember\tm\n",
                            "side\tb\nrevision\t1\n", "side\ta\nrevision\tx\n",
                            "side\ta\n", "side\tb\nrevision\t1\nmember\t\n"}) {
        why.clear();
        CHECK(!decode_mix_plan_ab(bad, back, why) && !why.empty());
    }
}

void reply_round_trips() {
    MixPlanAbReply sent;
    sent.side = MixAbSide::B;
    sent.trim_cdb = -350;
    sent.matched = true;
    const std::string text = encode_mix_plan_ab_reply(sent);
    CHECK(text == "side\tb\ntrim_cdb\t-350\nmatched\t1\n");
    MixPlanAbReply back;
    std::string why;
    CHECK(decode_mix_plan_ab_reply(text, back, why) && back == sent);
    const MixPlanAbReply unmatched{MixAbSide::B, 0, false};
    CHECK(decode_mix_plan_ab_reply(encode_mix_plan_ab_reply(unmatched), back, why) &&
          back == unmatched);
    for (const char* bad : {"", "side\tb\ntrim_cdb\t-3.5\nmatched\t1\n",
                            "side\tb\ntrim_cdb\t2401\nmatched\t1\n",
                            "side\ta\ntrim_cdb\t100\nmatched\t1\n",
                            "side\tb\ntrim_cdb\t100\nmatched\t0\n",
                            "side\tb\ntrim_cdb\t-\nmatched\t1\n",
                            "side\tb\ntrim_cdb\t0\nmatched\t1\nextra\n",
                            "side\tb\ntrim_cdb\t0\nmatched\t2\n"}) {
        why.clear();
        CHECK(!decode_mix_plan_ab_reply(bad, back, why) && !why.empty());
    }
}

bool announces(const FakeEngine& e, const char* id) {
    const auto& impl = e.hello().implemented_commands;
    return std::find(impl.begin(), impl.end(), id) != impl.end();
}

CommandReply send(FakeEngine& e, const CommandRequest& r) {
    const uint64_t seq = e.send(r);
    Inbox in;
    e.poll(in);
    for (const CommandReply& c : in.replies)
        if (c.seq == seq) return c;
    return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
}

void fake_needs_both_capabilities() {
    FakeEngine::Config c;
    c.tracks = 2;
    c.capabilities = {kCapabilityMixAssist};
    FakeEngine e(c);
    std::string error;
    CHECK(e.connect(error));
    CHECK(!announces(e, kCommandMixPlanAb));
    CHECK(send(e, mix_plan_ab_request(side_b())).result == DispatchResult::NotImplemented);
}

void fake_answers_the_scripted_trim() {
    FakeEngine::Config c;
    c.tracks = 2;
    c.capabilities = {kCapabilityMixAssist, kCapabilityMixAbMatch};
    FakeEngine e(c);
    std::string error;
    CHECK(e.connect(error));
    CHECK(announces(e, kCommandMixPlanAb));
    CommandReply r = send(e, mix_plan_ab_request(side_b()));
    CHECK(r.result == DispatchResult::Failed && r.message == kMixPlanStale);
    MixPlanReply plan;
    plan.base_revision = 41;
    plan.steps.push_back({"gain.1", "t", "", {"m1"}, {}});
    e.set_mix_plan(plan);
    e.set_mix_ab_trim_cdb(-250);
    r = send(e, mix_plan_ab_request(side_b()));
    MixPlanAbReply back;
    std::string why;
    CHECK(r.result == DispatchResult::Ok && decode_mix_plan_ab_reply(r.message, back, why) &&
          back == (MixPlanAbReply{MixAbSide::B, -250, true}));
    MixPlanAb a;
    a.plan.base_revision = 41;
    r = send(e, mix_plan_ab_request(a));
    CHECK(r.result == DispatchResult::Ok && decode_mix_plan_ab_reply(r.message, back, why) &&
          back == (MixPlanAbReply{MixAbSide::A, 0, true}));
    CHECK(e.mix_plan_abs().size() == 2 && e.mix_plan_abs()[0] == side_b());
}

}  // namespace

int main() {
    catalog();
    argument_round_trips();
    reply_round_trips();
    fake_needs_both_capabilities();
    fake_answers_the_scripted_trim();
    if (failures == 0) std::printf("api_mix_plan_ab: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
