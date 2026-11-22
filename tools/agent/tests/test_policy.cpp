// SPDX-License-Identifier: GPL-3.0-or-later
//
// The server half of ADR-0338/0341 over the real ssp/1 schemas: the
// contract's checks applied with the granted profile, the job's budget,
// rate and wall time, the commit rule, agent.command, and the hello gate.
#include <string>

#include "../bridge/engine_gate.h"
#include "../policy/session_policy.h"
#include "../ssp/refusal.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "fakes.h"

using namespace sonora::agent;
using sonora::json::Value;
namespace api = sonora::api;

namespace {

const Value kNoArgs = Value::object();

ssp::ToolResult ok_result() {
    ssp::ToolResult r;
    r.data = Value::object();
    return r;
}

policy::GrantedJob granted(api::AgentProfile profile, api::AgentJob job = api::AgentJob::General,
                           api::AgentMode mode = api::AgentMode::Auto) {
    return policy::GrantedJob{profile, mode, job, api::agent_budget(profile)};
}

ssp::ToolSpec command_spec(const std::string& tool, const std::string& command) {
    ssp::ToolSpec s;
    s.name = tool;
    s.kind = "command";
    s.command = command;
    return s;
}

int test_values_by_profile(const ssp::SchemaCatalog& catalog) {
    const ssp::ToolSpec* send = catalog.find("send.add");
    CHECK(send && send->limits.size() == 1 && send->limits[0].limit == "send_level");
    const Value hot = testing::parse_or_null(R"({"strip":"trk:1","bus":"bus:1","level_db":1.5,"reason":"r"})");
    const Value fine = testing::parse_or_null(R"({"strip":"trk:1","bus":"bus:1","level_db":-6,"reason":"r"})");
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    // Outside a job nothing is spent; the engine answers kAgentNoSession.
    CHECK(p.admit(*send, hot).allowed);

    p.job_began(granted(api::AgentProfile::Careful));
    const ssp::Admission a = p.admit(*send, hot);
    CHECK(!a.allowed && a.word == std::string(api::kAgentPolicy));
    CHECK(a.message.find("-60..0") != std::string::npos);   // names the range, never clamps
    CHECK(p.admit(*send, fine).allowed);

    p.job_began(granted(api::AgentProfile::Full));
    CHECK(p.admit(*send, hot).allowed);
    return 0;
}

int test_ops_by_profile() {
    ssp::ToolSpec add_track;
    add_track.name = "track.new";
    add_track.kind = "write";
    add_track.ops = {"AddTrack"};
    ssp::ToolSpec midi = add_track;
    midi.ops = {"EditMidi"};
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    p.job_began(granted(api::AgentProfile::Careful));
    CHECK(!p.admit(add_track, kNoArgs).allowed);
    p.job_began(granted(api::AgentProfile::Full));
    CHECK(p.admit(add_track, kNoArgs).allowed);
    CHECK(!p.admit(midi, kNoArgs).allowed);   // kAgentNeverOps in every profile

    ssp::ToolSpec unknown;
    unknown.name = "made.up";
    const ssp::Admission u = p.admit(unknown, kNoArgs);
    CHECK(!u.allowed && u.word == std::string(api::kAgentPolicy));
    return 0;
}

int test_budget_rate_and_wall_time(const ssp::SchemaCatalog& catalog) {
    const ssp::ToolSpec* bypass = catalog.find("insert.bypass");
    const ssp::ToolSpec* read = catalog.find("session.read");
    CHECK(bypass && read);
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    policy::GrantedJob job = granted(api::AgentProfile::Careful);
    job.budget.ops = 2;
    job.budget.calls = 25;
    p.job_began(job);
    const Value args = testing::parse_or_null(R"({"insert":"ins:1/1","bypass":true,"reason":"r"})");
    for (int i = 0; i < 2; ++i) {
        CHECK(p.admit(*bypass, args).allowed);
        p.record(*bypass, ok_result());
    }
    const ssp::Admission over = p.admit(*bypass, args);
    CHECK(!over.allowed && over.word == std::string(api::kAgentBudget));
    // The engine's count wins: a preset that staged several.
    ssp::ToolResult staged = ok_result();
    staged.data.set("staged", Value::integer(1));
    p.record(*bypass, staged);
    CHECK(p.usage().ops == 1);

    clock.now += 1000;
    int admitted = 0;
    while (p.admit(*read, kNoArgs).allowed) ++admitted;
    CHECK(admitted == 20);   // calls_per_second
    clock.now += 1000;
    while (p.admit(*read, kNoArgs).allowed) ++admitted;
    CHECK(p.usage().calls == 25);

    policy::SessionPolicy q(clock);
    q.job_began(granted(api::AgentProfile::Careful));
    clock.now += 1200 * 1000;
    const ssp::Admission late = q.admit(*read, kNoArgs);
    CHECK(!late.allowed && late.word == std::string(api::kAgentBudget));
    return 0;
}

int test_commit_needs_measurement_for_mix(const ssp::SchemaCatalog& catalog) {
    const ssp::ToolSpec* strip = catalog.find("strip.set");
    const ssp::ToolSpec* measure = catalog.find("measure.render");
    const ssp::ToolSpec* commit = catalog.find("agent.commit");
    CHECK(strip && measure && commit);
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    p.job_began(granted(api::AgentProfile::Careful, api::AgentJob::Mix));
    p.record(*strip, ok_result());
    const ssp::Admission early = p.admit(*commit, kNoArgs);
    CHECK(!early.allowed && early.word == std::string(api::kAgentUnmeasured));
    CHECK(p.admit(*measure, kNoArgs).allowed);
    p.record(*measure, ok_result());
    CHECK(p.usage().renders == 1);
    CHECK(p.admit(*commit, kNoArgs).allowed);

    p.job_began(granted(api::AgentProfile::Careful, api::AgentJob::General));
    p.record(*strip, ok_result());
    CHECK(p.admit(*commit, kNoArgs).allowed);
    return 0;
}

int test_commands_by_profile_and_mode() {
    const ssp::ToolSpec play = command_spec("transport.play", "transport.play");
    const ssp::ToolSpec quit = command_spec("app.quit", "app.quit");
    const ssp::ToolSpec bounce = command_spec("bounce.mix", "mix.bounce");
    const ssp::ToolSpec forged = command_spec("transport.play", "app.save_as");
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    p.job_began(granted(api::AgentProfile::Careful));
    CHECK(!p.admit(play, kNoArgs).allowed);
    p.job_began(granted(api::AgentProfile::Full));
    CHECK(p.admit(play, kNoArgs).allowed);
    CHECK(p.admit(bounce, kNoArgs).allowed);
    CHECK(!p.admit(quit, kNoArgs).allowed);
    CHECK(!p.admit(forged, kNoArgs).allowed);
    // Review: the destructive command goes on to the engine, which queues
    // it for the operator.
    p.job_began(granted(api::AgentProfile::Full, api::AgentJob::General, api::AgentMode::Review));
    CHECK(p.admit(bounce, kNoArgs).allowed);
    p.job_ended();
    CHECK(!p.in_job());
    return 0;
}

int test_engine_gate_and_registry_order() {
    testing::FakeEngine engine;
    testing::StepClock clock;
    policy::SessionPolicy p(clock);
    bridge::EngineGate gate(engine, p);
    testing::FakeProvider provider;
    ssp::Registry registry({&provider}, gate);
    const testing::NeverCancelledCtx ctx;
    ssp::ToolResult r;
    const Value args = testing::parse_or_null(R"({"strip":"trk:1","gain_db":-1})");

    engine.agent = false;
    registry.call("strip.set", args, ctx, r);
    CHECK(r.is_error && r.word == ssp::kWordEngineTooOld);
    engine.agent = true;
    engine.up = false;
    registry.call("strip.set", args, ctx, r);
    CHECK(r.is_error && r.word == ssp::kWordEngineTooOld);
    CHECK(provider.calls.empty());
    // The fake's specs have no kind: not ssp/1 tools, refused by policy.
    engine.up = true;
    registry.call("strip.set", args, ctx, r);
    CHECK(r.is_error && r.word == std::string(api::kAgentPolicy));
    CHECK(provider.calls.empty());
    return 0;
}

}  // namespace

int main() {
    ssp::SchemaCatalog catalog;
    std::string why;
    if (!catalog.load(SSP_SCHEMA_DIR, why)) {
        std::fprintf(stderr, "FAIL loading schemas: %s\n", why.c_str());
        return 1;
    }
    int failed = 0;
    failed += test_values_by_profile(catalog);
    failed += test_ops_by_profile();
    failed += test_budget_rate_and_wall_time(catalog);
    failed += test_commit_needs_measurement_for_mix(catalog);
    failed += test_commands_by_profile_and_mode();
    failed += test_engine_gate_and_registry_order();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_policy: ok");
    return 0;
}
