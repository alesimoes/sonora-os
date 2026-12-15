// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mixer, insert, send, bus and routing write tools, and the track
// target of per-track commands (ADR-0348), against the contract's
// FakeAgentSession through the registry and the policy as the server runs
// them. Each scenario commits and reads the live document. The policy is
// the contract's: a value out of range is refused by the schema, an
// operator's insert cannot be removed in Careful.
#include <cstdio>
#include <memory>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../policy/session_policy.h"
#include "../ssp/command_target.h"
#include "../ssp/refusal.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_track_provider.h"
#include "fakes.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"

using namespace sonora::agent;
namespace api = sonora::api;
namespace model = sonora::model;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";
constexpr model::Id kKick = 100;
constexpr model::Id kSnare = 200;
constexpr model::Id kInsert = 300;

class FakeAgentLink final : public bridge::EngineLink {
public:
    explicit FakeAgentLink(api::testing::FakeAgentSession& fake) : fake_(fake) {}
    bool ensure_connected() override { return true; }
    bool has_capability(std::string_view n) const override { return n == bridge::kAgentCapability; }
    Reply request(const char* command, const std::string& argument, std::string& text) override {
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok : Reply::Refused;
    }

private:
    api::testing::FakeAgentSession& fake_;
};

api::testing::FakeAgentSession::Config config(bool full) {
    api::testing::FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = full;
    c.commands = {{"track.toggle_mute", "muted"}, {"track.arm", "armed"}};
    return c;
}

model::AddTrack track(model::Id id, const char* name, std::uint16_t input) {
    model::AddTrack t;
    t.track = id;
    t.playlist = id + 1;
    t.name = name;
    t.playlist_name = std::string(name) + "_01";
    t.mix.input = {input};
    t.mix.pan = -0.5f;
    return t;
}

// Kick and Snare; Kick carries the operator's LV2 insert in slot 2.
struct Rig {
    model::History live{model::new_session(model::SessionSettings{})};
    api::testing::FakeAgentSession fake;
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session;
    ssp::SchemaCatalog catalog;
    std::unique_ptr<ssp::SessionProvider> session_tools;
    std::unique_ptr<ssp::CommandProvider> command_tools;
    std::unique_ptr<ssp::WriteTrackProvider> write_tools;
    std::unique_ptr<ssp::Registry> registry;
    testing::NeverCancelledCtx ctx;

    explicit Rig(bool full) : fake(live, config(full)), session(link, kToken, full, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        command_tools = std::make_unique<ssp::CommandProvider>(catalog, session);
        write_tools = std::make_unique<ssp::WriteTrackProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{session_tools.get(), command_tools.get(), write_tools.get()},
            gate);
        model::AddInsert ins;
        ins.track = kKick;
        ins.insert = kInsert;
        ins.slot = 2;
        ins.plugin.format = model::PluginFormat::Lv2;
        ins.plugin.id = "urn:sonora:test:eq";
        ins.plugin.name = "EQ";
        ins.params = {{"low", 1.0f}, {"high", 2.0f}};
        if (!live.apply(model::Operation(track(kKick, "Kick", 0)), why) ||
            !live.apply(model::Operation(track(kSnare, "Snare", 1)), why) ||
            !live.apply(model::Operation(ins), why))
            std::fprintf(stderr, "setup: %s\n", why.c_str());
    }

    ssp::ToolResult call(const std::string& tool, const std::string& args) {
        ssp::ToolResult r;
        if (registry->call(tool, testing::parse_or_null(args), ctx, r) != ssp::Registry::CallStatus::Ran) {
            r.is_error = true;
            r.word = "unknown-tool";
        }
        return r;
    }
    bool ok(const std::string& tool, const std::string& args) {
        const ssp::ToolResult r = call(tool, args);
        if (r.is_error) std::fprintf(stderr, "%s: %s\n", tool.c_str(), r.message.c_str());
        return !r.is_error;
    }
    bool begin() { return ok("agent.begin", R"({"intent":"mix","job":"general"})"); }
    bool commit() { return ok("agent.commit", R"({"summary":"done"})"); }
    const model::MixState& mix() const { return live.current().mix; }
    const model::EditState& edit() const { return *live.current().edit; }
};

int test_every_mixer_tool_is_served() {
    Rig rig(true);
    std::string why;
    CHECK(rig.registry->valid(why));
    for (const char* t : {"strip.set", "bus.add", "aux.add", "bus.set", "bus.remove", "send.add",
                          "send.set", "send.remove", "route.set_output", "route.set_hardware",
                          "monitor.set", "insert.move", "insert.bypass", "insert.active",
                          "insert.remove", "insert.key", "insert.set_params", "insert.add",
                          "insert.replace", "insert.state"}) {
        bool found = false;
        for (const ssp::ToolSpec& s : rig.write_tools->tools()) found = found || s.name == t;
        CHECK(found);
    }
    return 0;
}

// Only what the call names moves: the pan the operator set stays.
int test_strip_set_keeps_what_it_does_not_name() {
    Rig rig(false);
    CHECK(rig.begin());
    CHECK(rig.ok("strip.set", R"({"strip":"trk:100","gain_db":-4,"mute":true,"reason":"r"})"));
    CHECK(rig.commit());
    const model::TrackMix* m = rig.mix().find(kKick);
    CHECK(m && m->gain_db == -4.0f && m->mute && m->pan == -0.5f && !m->solo);
    return 0;
}

// ADR-0338's ranges bind Careful; Full admits any finite value by the
// contract (check_agent_value), so the refusal is checked where it applies.
int test_strip_set_out_of_range_is_refused_not_clamped() {
    Rig rig(false);
    CHECK(rig.begin());
    const ssp::ToolResult r = rig.call("strip.set", R"({"strip":"trk:100","gain_db":7,"reason":"r"})");
    CHECK(r.is_error);
    CHECK(rig.call("strip.set", R"({"strip":"bus:9","gain_db":0,"reason":"r"})").is_error);
    CHECK(rig.call("strip.set", R"({"strip":"trk:100","reason":"r"})").is_error);
    CHECK(rig.mix().find(kKick)->gain_db == 0.0f);
    return 0;
}

int test_aux_send_and_routing() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(rig.ok("aux.add", R"({"name":"Verb","gain_db":-3,"reason":"r"})"));
    CHECK(rig.commit());
    CHECK(rig.edit().buses.size() == 1);
    const model::Id bus = rig.edit().buses[0].id;
    const std::string b = "bus:" + std::to_string(bus);

    CHECK(rig.begin());
    CHECK(rig.ok("send.add", R"({"strip":"trk:100","bus":")" + b + R"(","level_db":-12,"reason":"r"})"));
    CHECK(rig.ok("route.set_output", R"({"strip":"trk:200","output":")" + b + R"(","reason":"r"})"));
    CHECK(rig.ok("bus.set", R"({"bus":")" + b + R"(","mute":true,"reason":"r"})"));
    CHECK(rig.commit());
    const model::TrackEdit& kick = *rig.edit().tracks[0];
    CHECK(kick.sends.size() == 1 && kick.sends[0].bus == bus);
    const model::Id send = kick.sends[0].id;
    CHECK(rig.mix().find_send(send)->level_db == -12.0f);
    CHECK(rig.edit().tracks[1]->output == bus);
    CHECK(rig.mix().find_bus(bus)->mute && rig.mix().find_bus(bus)->gain_db == -3.0f);

    CHECK(rig.begin());
    CHECK(rig.ok("send.set", R"({"send":"snd:)" + std::to_string(send) + R"(","pan":0.25,"reason":"r"})"));
    CHECK(rig.commit());
    const model::SendMix* sm = rig.mix().find_send(send);
    CHECK(sm && sm->pan == 0.25f && !sm->follow_pan && sm->level_db == -12.0f);
    return 0;
}

int test_insert_params_merge_and_bypass() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(rig.ok("insert.set_params",
                 R"({"insert":"ins:100/2","params":[{"id":"high","value":4}],"reason":"r"})"));
    CHECK(rig.ok("insert.bypass", R"({"insert":"ins:100/2","bypass":true,"reason":"r"})"));
    CHECK(rig.call("insert.bypass", R"({"insert":"ins:100/5","bypass":true,"reason":"r"})").is_error);
    CHECK(rig.commit());
    const model::InsertMix* m = rig.mix().find_insert(kInsert);
    CHECK(m && m->bypass && m->params.size() == 2);
    CHECK(m && m->params[0].key == "low" && m->params[0].value == 1.0f);
    CHECK(m && m->params[1].key == "high" && m->params[1].value == 4.0f);
    return 0;
}

// The policy decides, not the tool: Careful never removes what the agent
// did not add.
int test_careful_cannot_remove_the_operators_insert() {
    Rig rig(false);
    CHECK(rig.begin());
    const ssp::ToolResult r = rig.call("insert.remove", R"({"insert":"ins:100/2","reason":"r"})");
    CHECK(r.is_error);
    CHECK(rig.edit().tracks[0]->inserts.size() == 1);
    return 0;
}

// ADR-0380 slice T1: a plug-in by its catalogue URI, in a free slot of a
// track, a bus or the Master, with its starting values.
int test_insert_add_by_uri() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(rig.ok("insert.add", R"({"strip":"trk:200","uri":"urn:sonora:test:comp","slot":0,)"
                               R"("params":[{"id":"ratio","value":4}],"reason":"r"})"));
    CHECK(rig.ok("insert.add", R"({"strip":"master","uri":"urn:sonora:test:limit","slot":0,"reason":"r"})"));
    // The operator's EQ holds Kick's slot 2: refused, never replaced.
    ssp::ToolResult r = rig.call("insert.add", R"({"strip":"trk:100","uri":"urn:sonora:test:comp","slot":2,"reason":"r"})");
    CHECK(r.is_error && r.message.find("holds an insert") != std::string::npos);
    r = rig.call("insert.add", R"({"strip":"trk:100","uri":"vst3:12AB","slot":0,"reason":"r"})");
    CHECK(r.is_error && r.message.find("32 hex") != std::string::npos);
    r = rig.call("insert.add", R"({"strip":"trk:100","uri":"comp","slot":0,"reason":"r"})");
    CHECK(r.is_error);
    r = rig.call("insert.add", R"({"strip":"trk:999","uri":"urn:sonora:test:comp","slot":0,"reason":"r"})");
    CHECK(r.is_error);
    CHECK(rig.commit());
    const model::TrackEdit& snare = *rig.edit().tracks[1];
    CHECK(snare.inserts.size() == 1);
    if (snare.inserts.size() == 1) {
        const model::Insert& in = snare.inserts[0];
        CHECK(in.slot == 0 && in.plugin.format == model::PluginFormat::Lv2 &&
              in.plugin.id == "urn:sonora:test:comp" && in.plugin.name == "comp");
        const model::InsertMix* m = rig.mix().find_insert(in.id);
        CHECK(m && m->params.size() == 1 && m->params[0].key == "ratio" && m->params[0].value == 4.0f);
    }
    CHECK(rig.edit().master_inserts.size() == 1);
    return 0;
}

int test_insert_replace_and_state() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(rig.ok("insert.replace", R"({"insert":"ins:100/2","uri":"vst3:0123456789abcdef0123456789ABCDEF",)"
                                   R"("name":"Other EQ","reason":"r"})"));
    CHECK(rig.commit());
    const model::TrackEdit& kick = *rig.edit().tracks[0];
    CHECK(kick.inserts.size() == 1);
    if (kick.inserts.size() == 1) {
        const model::Insert& in = kick.inserts[0];
        CHECK(in.slot == 2 && in.plugin.format == model::PluginFormat::Vst3 &&
              in.plugin.id == "0123456789ABCDEF0123456789ABCDEF" && in.plugin.name == "Other EQ");
    }
    CHECK(rig.begin());
    CHECK(rig.ok("insert.add", R"({"strip":"trk:200","uri":"urn:sonora:test:comp","slot":1,"reason":"r"})"));
    CHECK(rig.commit());
    CHECK(rig.begin());
    // Defaults; another plug-in's state is refused.
    CHECK(rig.ok("insert.state", R"({"insert":"ins:100/2","reason":"r"})"));
    const ssp::ToolResult r =
        rig.call("insert.state", R"({"insert":"ins:100/2","state":"ins:200/1","reason":"r"})");
    CHECK(r.is_error && r.message.find("another plug-in") != std::string::npos);
    CHECK(rig.call("agent.rollback", "{}").is_error == false);

    // Careful has no ReplaceInsert.
    Rig careful(false);
    CHECK(careful.begin());
    CHECK(careful.call("insert.replace", R"({"insert":"ins:100/2","uri":"urn:x:y","reason":"r"})").is_error);
    return 0;
}

int test_track_command_carries_its_target() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(rig.ok("track.toggle_mute", R"({"target":"trk:200","reason":"r"})"));
    CHECK(rig.fake.ran().size() == 1 && rig.fake.ran()[0].target == 1);
    // A target that is not a track never reaches the engine.
    const ssp::ToolResult r = rig.call("track.arm", R"({"target":"trk:999","reason":"r"})");
    CHECK(r.is_error && r.word == ssp::kWordInvalidArguments);
    CHECK(rig.fake.ran().size() == 1);
    CHECK(rig.ok("track.arm", R"({"target":"trk:100","reason":"r"})"));
    CHECK(rig.fake.ran().size() == 2 && rig.fake.ran()[1].target == 0);
    return 0;
}

int test_track_index_of() {
    model::History h{model::new_session(model::SessionSettings{})};
    std::string why;
    h.apply(model::Operation(track(kKick, "Kick", 0)), why);
    int32_t index = -1;
    CHECK(ssp::track_index_of(h.current(), "trk:100", index, why) && index == 0);
    CHECK(!ssp::track_index_of(h.current(), "bus:100", index, why));
    CHECK(!ssp::track_index_of(h.current(), "trk:7", index, why));
    return 0;
}

}  // namespace

int main() {
    if (int r = test_every_mixer_tool_is_served()) return r;
    if (int r = test_strip_set_keeps_what_it_does_not_name()) return r;
    if (int r = test_strip_set_out_of_range_is_refused_not_clamped()) return r;
    if (int r = test_aux_send_and_routing()) return r;
    if (int r = test_insert_params_merge_and_bypass()) return r;
    if (int r = test_careful_cannot_remove_the_operators_insert()) return r;
    if (int r = test_insert_add_by_uri()) return r;
    if (int r = test_insert_replace_and_state()) return r;
    if (int r = test_track_command_carries_its_target()) return r;
    if (int r = test_track_index_of()) return r;
    std::puts("agent_write_mix_tools: ok");
    return 0;
}
