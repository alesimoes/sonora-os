// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0338 §3 on plug-in parameters (E1 follow-up): an insert's values the
// agent stages, on insert.add or insert.set_params, are held to the limit
// their catalogue descriptor maps to (an EQ band's gain to +-12 dB, +-6 dB
// on the Master; an insert's wet to 30 %), to the descriptor's own range,
// and to finite numbers; a parameter that maps to no limit, or a plug-in
// the catalogue does not know, is checked for finiteness only.
#include <cmath>
#include <limits>

#include "agent_session_rig.h"
#include "sonora/agent_param_limits.h"

using namespace agent_rig;

namespace {

PluginParam param(const char* key, const char* unit, float min, float max,
                  const char* curve = "") {
    PluginParam p;
    p.key = key;
    p.name = key;
    p.unit = unit;
    p.min = min;
    p.max = max;
    p.curve_source = curve;
    return p;
}

PluginInfo eq_plugin() {
    PluginInfo info;
    info.id = "urn:sonora:test-eq";
    info.name = "Test EQ";
    info.params = {param("band1_gain", "dB", -24.0f, 24.0f, "response"),
                   param("mix", "%", 0.0f, 100.0f), param("output", "dB", -24.0f, 24.0f)};
    return info;
}

model::AddInsert eq_on(model::Id track, model::Id id, float gain) {
    model::AddInsert add;
    add.track = track;
    add.insert = id;
    add.slot = 0;
    add.plugin.format = model::PluginFormat::Lv2;
    add.plugin.id = "urn:sonora:test-eq";
    add.plugin.name = "Test EQ";
    add.params = {{"band1_gain", gain}};
    return add;
}

model::SetInsertParams set(model::Id id, const char* key, float value) {
    model::SetInsertParams s;
    s.insert = id;
    s.params = {{key, value}};
    return s;
}

void descriptor_maps_the_limit() {
    PluginParam gain = param("g", "dB", -24, 24, "response");
    AgentLimit limit;
    CHECK(agent_param_limit(gain, InsertOwner::Track, limit) && limit == AgentLimit::EqGain);
    CHECK(agent_param_limit(gain, InsertOwner::Master, limit) && limit == AgentLimit::MasterEqGain);
    CHECK(agent_param_limit(param("Wet", "%", 0, 100), InsertOwner::Return, limit) &&
          limit == AgentLimit::ReturnWet);
    CHECK(agent_param_limit(param("ceiling", "dB", -12, 0), InsertOwner::Track, limit) &&
          limit == AgentLimit::LimiterCeiling);
    CHECK(agent_param_limit(param("makeup", "dB", 0, 24), InsertOwner::Track, limit) &&
          limit == AgentLimit::MakeupGain);
    CHECK(!agent_param_limit(param("output", "dB", -24, 24), InsertOwner::Track, limit));
}

void staged_values_meet_the_limits() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    host.plugin = eq_plugin();
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    const model::Id eq = live.current().next_id + 50;
    CHECK(!job.apply("insert.add", {model::Operation(eq_on(kick, eq, 18.0f))}, text));
    CHECK(s.staged_count() == 0);
    CHECK(job.apply("insert.add", {model::Operation(eq_on(kick, eq, 6.0f))}, text));
    CHECK(!job.apply("insert.set_params", {model::Operation(set(eq, "band1_gain", 13.0f))}, text));
    CHECK(!job.apply("insert.set_params", {model::Operation(set(eq, "mix", 50.0f))}, text));
    CHECK(job.apply("insert.set_params", {model::Operation(set(eq, "mix", 30.0f))}, text));
    // Outside the descriptor's own range, or not a number.
    CHECK(!job.apply("insert.set_params", {model::Operation(set(eq, "output", 40.0f))}, text));
    CHECK(!job.apply("insert.set_params",
                     {model::Operation(set(eq, "output", std::numeric_limits<float>::quiet_NaN()))},
                     text));
    // No limit maps to it: its range is enough.
    CHECK(job.apply("insert.set_params", {model::Operation(set(eq, "output", 20.0f))}, text));
    // The catalogue does not know it: finiteness only.
    model::AddInsert other = eq_on(kick, eq + 1, 18.0f);
    other.slot = 1;
    other.plugin.id = "urn:sonora:unknown";
    CHECK(job.apply("insert.add", {model::Operation(other)}, text));
}

}  // namespace

int main() {
    descriptor_maps_the_limit();
    staged_values_meet_the_limits();
    if (failures == 0) std::printf("agent_params: ok\n");
    return failures == 0 ? 0 : 1;
}
