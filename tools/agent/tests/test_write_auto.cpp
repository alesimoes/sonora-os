// SPDX-License-Identifier: GPL-3.0-or-later
//
// The automation and marker write tools (slice T3e) through the whole
// server against the contract's FakeAgentSession: arguments become the
// op_codec member the engine stages, the commit changes the live model, and
// a bad argument is refused before anything is staged.
#include <cstdio>
#include <memory>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../mcp/server.h"
#include "../policy/session_policy.h"
#include "../ssp/about_provider.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_auto.h"
#include "fakes.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"

using namespace sonora::agent;
using sonora::json::Value;
namespace api = sonora::api;
namespace model = sonora::model;
using api::testing::FakeAgentSession;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";

class FakeAgentLink final : public bridge::EngineLink {
public:
    explicit FakeAgentLink(FakeAgentSession& fake) : fake_(fake) {}
    bool ensure_connected() override { return true; }
    bool has_capability(std::string_view n) const override { return n == bridge::kAgentCapability; }
    Reply request(const char* command, const std::string& argument, std::string& text) override {
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok
                                                                          : Reply::Refused;
    }

private:
    FakeAgentSession& fake_;
};

model::History make_live(model::Id& track, model::Id& marker) {
    model::History live{model::new_session(model::SessionSettings{})};
    std::string why;
    model::AddTrack add;
    add.track = live.current().next_id;
    add.playlist = add.track + 1;
    add.name = "Kick";
    add.playlist_name = "Kick.01";
    add.mix.input.assign(1, 0);
    track = add.track;
    live.apply(model::Operation{add}, why);
    model::AddMarker m;
    m.marker.id = live.current().next_id;
    m.marker.position = 1000;
    m.marker.name = "Verse";
    marker = m.marker.id;
    live.apply(model::Operation{m}, why);
    return live;
}

struct Rig {
    model::Id track = 0, marker = 0;
    model::History live;
    FakeAgentSession fake;
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session;
    ssp::SchemaCatalog catalog;
    ssp::AboutProvider about;
    std::unique_ptr<ssp::SessionProvider> session_tools;
    std::unique_ptr<ssp::WriteAutoProvider> auto_tools;
    std::unique_ptr<ssp::Registry> registry;
    std::unique_ptr<mcp::Server> server;
    int next_id = 1;

    static FakeAgentSession::Config config(bool full) {
        FakeAgentSession::Config c;
        c.token = kToken;
        c.full_allowed = full;
        return c;
    }

    explicit Rig(bool full)
        : live(make_live(track, marker)), fake(live, config(full)),
          session(link, kToken, true, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        auto_tools = std::make_unique<ssp::WriteAutoProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{&about, session_tools.get(), auto_tools.get()}, gate);
        server = std::make_unique<mcp::Server>(*registry, mcp::Framing::Jsonl);
    }

    Value call(const std::string& id, const std::string& args) {
        std::string reply;
        const std::string line = R"({"id":)" + std::to_string(next_id++) + R"(,"tool":")" + id +
                                 R"(","arguments":)" + args + "}";
        if (!server->handle(line, reply)) return Value::null();
        return testing::parse_or_null(reply);
    }
};

bool ok(const Value& v) { return v.is_object() && v.find("ok") && v.find("ok")->as_bool(); }

std::string word(const Value& v) {
    const Value* w = v.is_object() ? v.find("word") : nullptr;
    return w ? w->text() : std::string();
}

bool begin(Rig& rig) {
    return ok(rig.call("agent.begin", R"({"intent":"automation","job":"general"})"));
}

std::string track_id(const Rig& rig) { return "trk:" + std::to_string(rig.track); }

int test_the_tools_are_offered() {
    Rig rig(true);
    int found = 0;
    for (const ssp::ToolSpec& t : rig.registry->tools()) {
        if (t.name == "automation.edit" || t.name == "marker.move" || t.name == "marker.remove") {
            ++found;
            CHECK(t.kind == "write" && !t.ops.empty());
        }
    }
    CHECK(found == 3);
    return 0;
}

int test_automation_edit_writes_a_lane() {
    Rig rig(true);
    CHECK(begin(rig));
    const std::string args = R"({"strip":")" + track_id(rig) +
        R"(","param":"volume","from":0,"to":96000,"points":[{"at":0,"value":-6},{"at":48000,"value":-3.5}],"reason":"ride"})";
    const Value r = rig.call("automation.edit", args);
    CHECK(ok(r));
    CHECK(ok(rig.call("agent.commit", R"({"summary":"rode the kick"})")));
    const auto& lanes = rig.live.current().edit->tracks[0]->automation;
    CHECK(lanes.size() == 1 && lanes[0]->param == model::AutomationParam::Volume);
    CHECK(lanes[0]->points.size() == 2 && lanes[0]->points[1].at == 48000 &&
          lanes[0]->points[1].value == -3.5f);

    // The same range with no points clears it; the empty lane goes.
    CHECK(begin(rig));
    CHECK(ok(rig.call("automation.edit", R"({"strip":")" + track_id(rig) +
                      R"(","param":"volume","from":0,"to":96000,"points":[],"reason":"clear"})")));
    CHECK(ok(rig.call("agent.commit", R"({"summary":"cleared"})")));
    CHECK(rig.live.current().edit->tracks[0]->automation.empty());
    return 0;
}

int test_the_master_lane() {
    Rig rig(true);
    CHECK(begin(rig));
    CHECK(ok(rig.call("automation.edit",
                      R"({"strip":"master","param":"volume","from":0,"to":1000,"points":[{"at":0,"value":-1}],"reason":"fade"})")));
    CHECK(ok(rig.call("agent.commit", R"({"summary":"master"})")));
    CHECK(rig.live.current().edit->master_automation.size() == 1);
    return 0;
}

int test_markers_move_and_go() {
    Rig rig(true);
    CHECK(begin(rig));
    const std::string id = "mrk:" + std::to_string(rig.marker);
    CHECK(ok(rig.call("marker.move", R"({"marker":")" + id + R"(","position":5000,"reason":"downbeat"})")));
    CHECK(ok(rig.call("agent.commit", R"({"summary":"moved"})")));
    CHECK(rig.live.current().edit->markers->markers.size() == 1 &&
          rig.live.current().edit->markers->markers[0].position == 5000);

    CHECK(begin(rig));
    CHECK(ok(rig.call("marker.move", R"({"marker":")" + id +
                                         R"(","position":6000,"length":2000,"reason":"the fill"})")));
    CHECK(ok(rig.call("agent.commit", R"({"summary":"ranged"})")));
    CHECK(rig.live.current().edit->markers->markers[0].position == 6000 &&
          rig.live.current().edit->markers->markers[0].length == 2000);

    CHECK(begin(rig));
    CHECK(ok(rig.call("marker.remove", R"({"marker":"mk:)" + std::to_string(rig.marker) +
                                           R"(","reason":"duplicate"})")));   // timeline.read's earlier form
    CHECK(ok(rig.call("agent.commit", R"({"summary":"removed"})")));
    CHECK(rig.live.current().edit->markers->markers.empty());
    return 0;
}

// A bad argument never reaches the engine: the model sees what to fix.
int test_bad_arguments_are_refused_before_staging() {
    Rig rig(true);
    CHECK(begin(rig));
    const std::string t = track_id(rig);
    const std::string head = R"({"strip":")" + t + R"(","param":"volume",)";
    // Out of order, outside the range, three at a frame, a lane's own keys.
    const char* bad[] = {
        R"("from":0,"to":100,"points":[{"at":50,"value":0},{"at":10,"value":0}],"reason":"r"})",
        R"("from":0,"to":100,"points":[{"at":100,"value":0}],"reason":"r"})",
        R"("from":0,"to":100,"points":[{"at":5,"value":0},{"at":5,"value":1},{"at":5,"value":2}],"reason":"r"})",
        R"("from":100,"to":100,"points":[],"reason":"r"})",
        R"("from":0,"to":100,"points":[],"send":"snd:1","reason":"r"})",
    };
    for (const char* tail : bad) {
        const Value r = rig.call("automation.edit", head + tail);
        CHECK(!ok(r) && word(r) == "invalid-arguments");
    }
    CHECK(!ok(rig.call("automation.edit", R"({"strip":"drums","param":"pan","from":0,"to":9,"points":[],"reason":"r"})")));
    CHECK(!ok(rig.call("marker.move", R"({"marker":"trk:3","position":1,"reason":"r"})")));
    CHECK(!ok(rig.call("marker.remove", R"({"marker":"mrk:abc","reason":"r"})")));
    CHECK(rig.fake.staged_count() == 0);
    return 0;
}

// Careful never edits automation or markers: the engine's word reaches the model.
int test_careful_refuses() {
    Rig rig(false);
    CHECK(begin(rig));
    const Value r = rig.call("marker.move", R"({"marker":"mrk:1","position":1,"reason":"r"})");
    CHECK(!ok(r) && word(r) == api::kAgentPolicy);
    CHECK(rig.fake.staged_count() == 0);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_the_tools_are_offered();
    failed += test_automation_edit_writes_a_lane();
    failed += test_the_master_lane();
    failed += test_markers_move_and_go();
    failed += test_bad_arguments_are_refused_before_staging();
    failed += test_careful_refuses();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_write_auto: ok");
    return 0;
}
