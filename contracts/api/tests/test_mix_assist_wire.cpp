// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant's wire (ADR-0307, protocol 106): the scope, the plan
// reply and the apply argument round-trip, member bytes cross intact,
// malformed text is refused with a reason, the commands are in the catalog
// as Engine commands taking what they read, and the fake announces them
// only beside mix.assist and answers with the contract's text.
#include <algorithm>
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/mix_assist.h"
#include "sonora/api/wire.h"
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

bool mentions(const std::string& text, const char* what) {
    if (text.find(what) != std::string::npos) return true;
    std::fprintf(stderr, "  expected \"%s\" in: %s\n", what, text.c_str());
    return false;
}

// op_codec bytes are binary: every byte the escape names, and a high one.
std::string awkward_member() {
    return std::string("a\tb\nc\\d\re\0f\xff", 13);
}

MixPlanReply two_steps() {
    MixPlanReply r;
    r.base_revision = 41;
    r.steps.push_back({"gain.1", "Trim Vox -2.5 dB", "peak -3.1 dBFS\tabove target", {"m1"}, {}});
    r.steps.push_back({"buses.1", "Add verb send on Vox", "", {"m2", awkward_member()}, {}});
    // ADR-0347: notes under a step, escaped like every field.
    r.steps[0].notes = {"refused (send_too_wet): Vox -> Wide Hall", "tab\there"};
    r.diff = {"Vox fader -3.0 -> -5.5 dB", "Vox send A off -> -12.0 dB"};
    return r;
}

void commands_and_version() {
    CHECK(kProtocolVersion == 115);
    CHECK(std::string(kCapabilityMixAssist) == "mix.assist");
    const sonora::CommandSpec* propose = sonora::find_command(kCommandProposeMixPlan);
    const sonora::CommandSpec* features = sonora::find_command(kCommandMixFeatures);
    const sonora::CommandSpec* apply = sonora::find_command(kCommandApplyMixPlan);
    CHECK(propose != nullptr && propose->takes_argument && sonora::is_engine_command(propose->id));
    CHECK(features != nullptr && !features->takes_argument &&
          sonora::is_engine_command(features->id));
    CHECK(apply != nullptr && apply->takes_argument && sonora::is_engine_command(apply->id));
    // Capability-gated, as audio.elastic: never in the always-on list the
    // engine/control test compares with what the engine installs.
    for (const std::string& id : FakeEngine::engine_commands()) {
        CHECK(id != kCommandProposeMixPlan && id != kCommandMixFeatures &&
              id != kCommandApplyMixPlan);
    }
}

void scope_round_trips() {
    const MixPlanScope all[] = {MixPlanScope::Gain, MixPlanScope::Buses, MixPlanScope::Parallel,
                                MixPlanScope::Space, MixPlanScope::All};
    for (const MixPlanScope s : all) {
        MixPlanScope back = MixPlanScope::Gain;
        std::string why;
        CHECK(decode_mix_plan_scope(encode_mix_plan_scope(s), back, why) && back == s);
    }
    CHECK(encode_mix_plan_scope(MixPlanScope::Space) == "which=space");
    CHECK(propose_mix_plan_request(MixPlanScope::All).argument == "which=all");
    MixPlanScope back{};
    std::string why;
    for (const char* bad : {"", "which=", "which=loud", "gain", "which=gain ", "WHICH=gain"}) {
        why.clear();
        CHECK(!decode_mix_plan_scope(bad, back, why) && mentions(why, "which="));
    }
}

// ADR-0336: the optional space style after the scope.
void style_request_round_trips() {
    MixPlanScope back{};
    std::string style = "x", why;
    CHECK(encode_mix_plan_request(MixPlanScope::Space, "wide_hall") == "which=space;style=wide_hall");
    CHECK(encode_mix_plan_request(MixPlanScope::All, "") == "which=all");
    CHECK(decode_mix_plan_request("which=space;style=wide_hall", back, style, why) &&
          back == MixPlanScope::Space && style == "wide_hall");
    CHECK(decode_mix_plan_request("which=gain", back, style, why) && back == MixPlanScope::Gain &&
          style.empty());
    for (const char* bad : {"which=space;style=", "which=space;style=Wide Hall",
                            "which=space;style=../x", "which=loud;style=wide_hall",
                            "which=space;style=abcdefghijklmnopqrstuvwxyzabcdefg",
                            "which=gain;style=wide_hall"}) {
        why.clear();
        CHECK(!decode_mix_plan_request(bad, back, style, why) && !why.empty());
    }
    // ADR-0346: a reference style id, never a path.
    CHECK(decode_mix_plan_request("which=space;style=refx:ab12_c", back, style, why) &&
          style == "refx:ab12_c");
    CHECK(encode_mix_plan_request(MixPlanScope::All, "refx:t1") == "which=all;style=refx:t1");
    CHECK(is_refx_style_id("refx:" + std::string(27, 'a')) &&
          !is_refx_style_id("refx:" + std::string(28, 'a')));
    for (const char* bad : {"which=space;style=refx:", "which=space;style=refx:A1",
                            "which=space;style=refx:a/b", "which=space;style=refx:a.wav",
                            "which=space;style=refx:a:b", "which=space;style=wide1",
                            "which=gain;style=refx:a1"}) {
        why.clear();
        CHECK(!decode_mix_plan_request(bad, back, style, why) && !why.empty());
    }
}

void reply_round_trips() {
    const MixPlanReply sent = two_steps();
    const std::string text = encode_mix_plan_reply(sent);
    CHECK(text.rfind("revision\t41\nstep\tgain.1\tTrim Vox -2.5 dB\tpeak -3.1 dBFS\\tabove", 0) == 0);
    MixPlanReply back;
    std::string why;
    CHECK(decode_mix_plan_reply(text, back, why) && back == sent);
    CHECK(back.steps[1].members[1] == awkward_member());
    CHECK(text.find("member\tm1\nnote\trefused (send_too_wet): Vox -> Wide Hall\nnote\ttab\\there\n") !=
          std::string::npos);
    CHECK(back.steps[0].notes.size() == 2 && back.steps[1].notes.empty());
    // An empty plan is a revision and nothing else: the engine fails a
    // propose with no steps, but the text itself is well formed.
    MixPlanReply none;
    none.base_revision = 7;
    CHECK(decode_mix_plan_reply(encode_mix_plan_reply(none), back, why) && back == none);
    // It crosses the wire as a reply's message.
    CommandReply r{3, DispatchResult::Ok, text, 0};
    std::string bytes, error;
    wire::encode(r, bytes);
    CommandReply got;
    CHECK(wire::decode(bytes, got, error) && got.message == text);
}

void reply_refusals() {
    MixPlanReply back;
    const auto refused = [&](const std::string& text, const char* what) {
        std::string why;
        return !decode_mix_plan_reply(text, back, why) && mentions(why, what);
    };
    CHECK(refused("", "revision"));
    CHECK(refused("step\ta\tt\tr\nmember\tm\n", "revision"));
    CHECK(refused("revision\t-1\n", "revision"));
    CHECK(refused("revision\t1\nrevision\t2\n", "does not write"));
    CHECK(refused("revision\t1\nmember\tm\n", "outside a step"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\t\n", "empty"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\n", "no member"));
    CHECK(refused("revision\t1\nstep\t\tt\tr\nmember\tm\n", "repeated id"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\tm\nstep\ta\tt\tr\nmember\tm\n",
                  "repeated id"));
    CHECK(refused("revision\t1\nstep\ta\tt\nmember\tm\n", "does not write"));
    CHECK(refused("revision\t1\nnote\tx\n", "outside a step"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\tm\nnote\t\n", "empty"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\tm\nnote\tn\nmember\tm2\n",
                  "after its notes"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\tm\ndiff\tx\nnote\tn\n",
                  "does not write"));
    MixPlanReply chatty;
    chatty.base_revision = 1;
    chatty.steps.push_back({"a", "t", "", {"m"}, {}});
    chatty.steps[0].notes.assign(kMaxMixPlanStepNotes + 1, "n");
    CHECK(refused(encode_mix_plan_reply(chatty), "more notes"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\tm\\q\n", "bad escape"));
    CHECK(refused("revision\t1\nstep\ta\tt\tr\nmember\tm\\\n", "bad escape"));
    // The diff follows every step.
    CHECK(refused("revision\t1\ndiff\tx\nstep\ta\tt\tr\nmember\tm\n", "does not write"));
    MixPlanReply big;
    for (std::size_t i = 0; i <= kMaxMixPlanMembers; ++i) {
        big.steps.push_back({"s" + std::to_string(i), "t", "", {"m"}, {}});
    }
    CHECK(refused(encode_mix_plan_reply(big), "more"));
}

void apply_round_trips() {
    MixPlanApply sent;
    sent.base_revision = 41;
    sent.members = {"m1", awkward_member()};
    const CommandRequest r = apply_mix_plan_request(sent);
    CHECK(r.command == std::string(kCommandApplyMixPlan));
    MixPlanApply back;
    std::string why;
    CHECK(decode_mix_plan_apply(r.argument, back, why) && back == sent);
    CHECK(!decode_mix_plan_apply("revision\t41\n", back, why) && mentions(why, "no member"));
    CHECK(!decode_mix_plan_apply("member\tm\n", back, why) && mentions(why, "revision"));
    CHECK(!decode_mix_plan_apply("revision\t1\nmember\t\n", back, why));
    CHECK(!decode_mix_plan_apply("revision\t1\nstep\ta\tt\tr\n", back, why));
    MixPlanApply big;
    big.members.assign(kMaxMixPlanMembers + 1, "m");
    CHECK(!decode_mix_plan_apply(encode_mix_plan_apply(big), back, why) && mentions(why, "more"));
}

struct Rig {
    FakeEngine e;
    Inbox in;
    std::string error;

    explicit Rig(bool capable) : e(config(capable)) { CHECK(e.connect(error)); }

    static FakeEngine::Config config(bool capable) {
        FakeEngine::Config c;
        c.tracks = 2;
        if (capable) c.capabilities.push_back(kCapabilityMixAssist);
        return c;
    }

    bool announces(const char* id) const {
        const auto& impl = e.hello().implemented_commands;
        return std::find(impl.begin(), impl.end(), id) != impl.end();
    }

    CommandReply send(const CommandRequest& r) {
        const uint64_t seq = e.send(r);
        in.clear();
        e.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply", 0};
    }
};

void fake_without_the_capability() {
    Rig rig(false);
    CHECK(!rig.announces(kCommandProposeMixPlan) && !rig.announces(kCommandMixFeatures) &&
          !rig.announces(kCommandApplyMixPlan));
    CHECK(rig.send(mix_features_request()).result == DispatchResult::NotImplemented);
}

void fake_with_the_capability() {
    Rig rig(true);
    CHECK(rig.announces(kCommandProposeMixPlan) && rig.announces(kCommandMixFeatures) &&
          rig.announces(kCommandApplyMixPlan));
    CommandReply c = rig.send(propose_mix_plan_request(MixPlanScope::Gain));
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "session is empty"));
    rig.e.set_mix_plan(two_steps());
    c = rig.send(propose_mix_plan_request(MixPlanScope::All));
    MixPlanReply plan;
    std::string why;
    CHECK(c.result == DispatchResult::Ok && decode_mix_plan_reply(c.message, plan, why) &&
          plan == two_steps());
    CHECK(rig.e.mix_plan_scopes().size() == 2 &&
          rig.e.mix_plan_scopes()[1] == MixPlanScope::All);
    CommandRequest bad = propose_mix_plan_request(MixPlanScope::Gain);
    bad.argument = "which=loud";
    c = rig.send(bad);
    CHECK(c.result == DispatchResult::Failed && mentions(c.message, "which="));

    rig.e.set_mix_features("{\"base_revision\": 41}\n");
    c = rig.send(mix_features_request());
    CHECK(c.result == DispatchResult::Ok && c.message == "{\"base_revision\": 41}\n");

    MixPlanApply apply;
    apply.base_revision = 40;
    apply.members = {"m1"};
    c = rig.send(apply_mix_plan_request(apply));
    CHECK(c.result == DispatchResult::Failed && c.message == kMixPlanStale);
    CHECK(rig.e.mix_plan_applied().empty());
    apply.base_revision = 41;
    c = rig.send(apply_mix_plan_request(apply));
    CHECK(c.result == DispatchResult::Ok && c.message.empty());
    CHECK(rig.e.mix_plan_applied().size() == 1 && rig.e.mix_plan_applied()[0] == apply);
}

}  // namespace

int main() {
    commands_and_version();
    scope_round_trips();
    style_request_round_trips();
    reply_round_trips();
    reply_refusals();
    apply_round_trips();
    fake_without_the_capability();
    fake_with_the_capability();
    if (failures == 0) std::printf("api_mix_assist: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
