// SPDX-License-Identifier: GPL-3.0-or-later
//
// The server half of ADR-0338: allow-list, budgets, rate, commit rule,
// ranges, the per-launch token and the engine hello gate.
#include <cmath>
#include <string>

#include "../bridge/engine_gate.h"
#include "../policy/ranges.h"
#include "../policy/refusal.h"
#include "../policy/session_policy.h"
#include "../policy/token.h"
#include "../ssp/registry.h"
#include "fakes.h"

using namespace sonora::agent;
using policy::ApplyMode;
using policy::ToolFamily;
using sonora::json::Value;

namespace {

const Value kNoArgs = Value::object();

ssp::ToolResult ok_result() {
    ssp::ToolResult r;
    r.data = Value::object();
    return r;
}

int test_allow_list() {
    CHECK(policy::family_of("bus.add") == ToolFamily::Write);
    CHECK(policy::family_of("insert.set_params") == ToolFamily::Write);
    CHECK(policy::family_of("session.read") == ToolFamily::Read);
    CHECK(policy::family_of("measure.render") == ToolFamily::Measure);
    CHECK(policy::family_of("agent.commit") == ToolFamily::Commit);
    for (const char* forbidden : {"track.remove", "track.add", "region.remove",
                                  "settings.set", "transport.play", "record.arm",
                                  "file.read", ""})
        CHECK(policy::family_of(forbidden) == ToolFamily::Forbidden);

    const policy::Limits limits;
    testing::StepClock clock;
    policy::SessionPolicy p(limits, clock, ApplyMode::AutoApply, "mix");
    const ssp::Admission a = p.admit("track.remove", kNoArgs);
    CHECK(!a.allowed && a.word == policy::kWordPolicy);
    CHECK(p.admit("session.read", kNoArgs).allowed);
    return 0;
}

int test_staged_op_budget() {
    policy::Limits limits;
    limits.max_staged_ops = 3;
    limits.max_calls_per_second = 1000;
    testing::StepClock clock;
    policy::SessionPolicy p(limits, clock, ApplyMode::AutoApply, "edit");
    for (int i = 0; i < 3; ++i) {
        CHECK(p.admit("send.add", kNoArgs).allowed);
        p.record("send.add", ok_result());
    }
    const ssp::Admission over = p.admit("send.add", kNoArgs);
    CHECK(!over.allowed && over.word == policy::kWordBudget);
    // A refused write stages nothing.
    ssp::ToolResult refused;
    refused.is_error = true;
    p.record("send.add", refused);
    CHECK(p.staged_ops() == 3);
    // A preset counts every operation it expands to.
    p.reset();
    ssp::ToolResult preset = ok_result();
    preset.data.set("staged_ops", Value::integer(3));
    p.record("preset.apply", preset);
    CHECK(p.staged_ops() == 3);
    CHECK(!p.admit("insert.add", kNoArgs).allowed);
    p.record("agent.rollback", ok_result());
    CHECK(p.admit("insert.add", kNoArgs).allowed);
    return 0;
}

int test_call_budget_rate_and_wall_time() {
    policy::Limits limits;
    limits.max_tool_calls = 25;
    testing::StepClock clock;
    policy::SessionPolicy p(limits, clock, ApplyMode::AutoApply, "edit");
    for (int i = 0; i < 20; ++i) CHECK(p.admit("session.read", kNoArgs).allowed);
    const ssp::Admission fast = p.admit("session.read", kNoArgs);
    CHECK(!fast.allowed && fast.word == policy::kWordBudget);
    clock.now += 1000;
    for (int i = 0; i < 5; ++i) CHECK(p.admit("session.read", kNoArgs).allowed);
    clock.now += 1000;
    CHECK(!p.admit("session.read", kNoArgs).allowed);
    CHECK(p.tool_calls() == 25);

    policy::SessionPolicy q(limits, clock, ApplyMode::AutoApply, "edit");
    CHECK(q.admit("session.read", kNoArgs).allowed);
    clock.now += limits.max_wall_ms + 1;
    const ssp::Admission late = q.admit("session.read", kNoArgs);
    CHECK(!late.allowed && late.message.find("20 minute") != std::string::npos);
    return 0;
}

int test_commit_needs_measurement_for_mix() {
    const policy::Limits limits;
    testing::StepClock clock;
    policy::SessionPolicy p(limits, clock, ApplyMode::AutoApply, "mix");
    CHECK(p.admit("strip.set", kNoArgs).allowed);
    p.record("strip.set", ok_result());
    CHECK(!p.admit("agent.commit", kNoArgs).allowed);
    CHECK(p.admit("measure.render", kNoArgs).allowed);
    p.record("measure.render", ok_result());
    CHECK(p.measure_renders() == 1);
    CHECK(p.admit("agent.commit", kNoArgs).allowed);
    CHECK(!p.commit_waits_for_operator());

    policy::SessionPolicy edit(limits, clock, ApplyMode::ReviewDiff, "edit");
    edit.record("strip.set", ok_result());
    CHECK(edit.admit("agent.commit", kNoArgs).allowed);
    CHECK(edit.commit_waits_for_operator());
    return 0;
}

int test_ranges_refuse_never_clamp() {
    const policy::Limits l;
    using policy::StripKind;
    CHECK(policy::check_fader_db(l, StripKind::Track, 6.0).allowed);
    const ssp::Admission hot = policy::check_fader_db(l, StripKind::Track, 6.5);
    CHECK(!hot.allowed && hot.word == policy::kWordPolicy);
    CHECK(hot.message.find("-60..6 dB") != std::string::npos);
    CHECK(!policy::check_fader_db(l, StripKind::Master, -7.0).allowed);
    CHECK(!policy::check_fader_db(l, StripKind::Master, 0.5).allowed);
    CHECK(!policy::check_send_db(l, 1.0).allowed);
    CHECK(policy::check_eq_gain_db(l, false, -12.0).allowed);
    CHECK(!policy::check_eq_gain_db(l, true, 7.0).allowed);
    CHECK(!policy::check_makeup_db(l, 12.5).allowed);
    CHECK(!policy::check_ceiling_dbtp(l, 0.0).allowed);
    CHECK(policy::check_ceiling_dbtp(l, -1.0).allowed);
    CHECK(policy::check_wet_pct(l, true, 100.0).allowed);
    CHECK(!policy::check_wet_pct(l, false, 31.0).allowed);
    CHECK(!policy::check_return_highpass_hz(l, 40.0).allowed);
    CHECK(!policy::check_fader_db(l, StripKind::Track, std::nan("")).allowed);

    policy::StripChangeBudget budget(l);
    for (int i = 0; i < 6; ++i) {
        CHECK(budget.check("trk:1", 0.0, 2.0).allowed);
        budget.spend("trk:1", 0.0, 2.0);
    }
    CHECK(!budget.check("trk:1", 0.0, -0.5).allowed);
    CHECK(budget.check("trk:2", 0.0, -12.0).allowed);
    return 0;
}

int test_token() {
    CHECK(policy::token_matches("s3cret-token", "s3cret-token"));
    CHECK(!policy::token_matches("s3cret-token", "s3cret-tokeN"));
    CHECK(!policy::token_matches("s3cret-token", "s3cret"));
    CHECK(!policy::token_matches("", ""));
    return 0;
}

int test_engine_gate_and_registry_order() {
    testing::FakeEngine engine;
    const policy::Limits limits;
    testing::StepClock clock;
    policy::SessionPolicy p(limits, clock, ApplyMode::AutoApply, "edit");
    bridge::EngineGate gate(engine, p);
    testing::FakeProvider provider;
    ssp::Registry registry({&provider}, gate);
    const testing::NeverCancelledCtx ctx;
    ssp::ToolResult r;
    const Value args = testing::parse_or_null(R"({"strip":"trk:1","gain_db":-1})");

    engine.agent = false;
    registry.call("strip.set", args, ctx, r);
    CHECK(r.is_error && r.word == policy::kWordEngineTooOld);
    engine.agent = true;
    engine.up = false;
    registry.call("strip.set", args, ctx, r);
    CHECK(r.is_error && r.word == policy::kWordEngineTooOld);
    CHECK(provider.calls.empty());

    engine.up = true;
    registry.call("strip.set", args, ctx, r);
    CHECK(!r.is_error);
    CHECK(p.staged_ops() == 1);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_allow_list();
    failed += test_staged_op_budget();
    failed += test_call_budget_rate_and_wall_time();
    failed += test_commit_needs_measurement_for_mix();
    failed += test_ranges_refuse_never_clamp();
    failed += test_token();
    failed += test_engine_gate_and_registry_order();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_policy: ok");
    return 0;
}
