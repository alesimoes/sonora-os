// SPDX-License-Identifier: GPL-3.0-or-later
//
// The whole server (schemas from docs/protocol/ssp/v1, registry, policy,
// hello gate, agent session) against the contract's FakeAgentSession, in
// both framings: MCP tools/call with underscored names, and --jsonl with
// ssp ids. Each scenario runs once per framing and must answer the same.
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../mcp/server.h"
#include "../policy/session_policy.h"
#include "../server_tools.h"
#include "../ssp/about_provider.h"
#include "../ssp/read_provider.h"
#include "../ssp/refusal.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_transport.h"
#include "fakes.h"
#include "sonora/api/agent_import_file.h"
#include "sonora/api/agent_operator.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"

using namespace sonora::agent;
using sonora::json::Value;
namespace api = sonora::api;
namespace model = sonora::model;
using api::testing::FakeAgentSession;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";

// The engine's side of the control socket, without the socket.
class FakeAgentLink final : public bridge::EngineLink {
public:
    explicit FakeAgentLink(FakeAgentSession& fake) : fake_(fake) {}
    bool ensure_connected() override { return true; }
    bool has_capability(std::string_view n) const override { return n == bridge::kAgentCapability; }
    Reply request(const char* command, const std::string& argument, std::string& text) override {
        ++requests;
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok
                                                                          : Reply::Refused;
    }
    int requests = 0;

private:
    FakeAgentSession& fake_;
};

FakeAgentSession::Config config(bool full_allowed) {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = full_allowed;
    c.measure = {-14.0, -1.0, 9.0};
    c.commands["transport.play"] = "playing";
    c.commands["mix.bounce"] = "bounced";
    return c;
}

struct Rig {
    model::History live{model::new_session(model::SessionSettings{})};
    FakeAgentSession fake;
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session;
    ssp::SchemaCatalog catalog;
    ssp::AboutProvider about;
    ssp::AgentSessionSource read_source{session};
    std::unique_ptr<ssp::ReadProvider> read_tools;
    std::unique_ptr<ssp::SessionProvider> session_tools;
    std::unique_ptr<ssp::CommandProvider> command_tools;
    std::unique_ptr<ssp::TransportProvider> transport_tools;
    std::unique_ptr<ssp::Registry> registry;
    std::unique_ptr<mcp::Server> server;
    mcp::Framing framing;
    int next_id = 1;

    Rig(mcp::Framing f, bool full_allowed, const std::string& token = kToken)
        : fake(live, config(full_allowed)), session(link, token, true, policy), framing(f) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why))
            std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        command_tools = std::make_unique<ssp::CommandProvider>(catalog, session);
        read_tools = std::make_unique<ssp::ReadProvider>(catalog, read_source);
        transport_tools = std::make_unique<ssp::TransportProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{&about, session_tools.get(), command_tools.get(),
                                            read_tools.get(), transport_tools.get()},
            gate);
        server = std::make_unique<mcp::Server>(*registry, framing);
        if (framing == mcp::Framing::Mcp) send(R"({"jsonrpc":"2.0","id":0,"method":"initialize","params":{}})");
    }

    Value send(const std::string& line) {
        std::string reply;
        if (!server->handle(line, reply)) return Value::null();
        return testing::parse_or_null(reply);
    }

    // The tool payload {"ok", "data" | "word", "message"}, whichever framing.
    Value call(const std::string& id, const std::string& args) {
        const std::string n = std::to_string(next_id++);
        if (framing == mcp::Framing::Jsonl)
            return send(R"({"id":)" + n + R"(,"tool":")" + id + R"(","arguments":)" + args + "}");
        const Value r = send(R"({"jsonrpc":"2.0","id":)" + n +
                             R"(,"method":"tools/call","params":{"name":")" +
                             ssp::mcp_tool_name(id) + R"(","arguments":)" + args + "}}");
        const Value* result = r.find("result");
        const Value* payload = result ? result->find("structuredContent") : nullptr;
        if (!payload) return Value::null();
        // isError mirrors the payload, so a client reading either agrees.
        if (result->find("isError")->as_bool() == payload->find("ok")->as_bool()) return Value::null();
        return *payload;
    }
};

bool ok(const Value& v) { return v.is_object() && v.find("ok") && v.find("ok")->as_bool(); }

std::string word(const Value& v) {
    const Value* w = v.is_object() ? v.find("word") : nullptr;
    return w ? w->text() : std::string();
}

std::string data_text(const Value& v, const char* key) {
    const Value* d = v.is_object() ? v.find("data") : nullptr;
    const Value* f = d ? d->find(key) : nullptr;
    return f && f->is_string() ? f->text() : std::string();
}

const char* framing_name(mcp::Framing f) { return f == mcp::Framing::Mcp ? "mcp" : "jsonl"; }

// The token does not grant Full: the server asks, the engine refuses, the
// job runs careful, and careful runs no command.
int test_degrades_to_careful(mcp::Framing f) {
    Rig rig(f, false);
    const Value begun = rig.call("agent.begin", R"({"intent":"tidy","job":"general"})");
    CHECK(ok(begun));
    CHECK(data_text(begun, "profile") == "careful");
    CHECK(rig.fake.profile() == api::AgentProfile::Careful);
    CHECK(rig.policy.in_job() && rig.policy.job().profile == api::AgentProfile::Careful);

    const int asked = rig.link.requests;
    const Value play = rig.call("transport.play", R"({"reason":"listen"})");
    CHECK(!ok(play) && word(play) == api::kAgentPolicy);
    CHECK(rig.link.requests == asked);   // refused in the server, never sent
    CHECK(rig.fake.ran().empty());

    CHECK(ok(rig.call("agent.note", R"({"text":"looking at the drums"})")));
    const Value diff = rig.call("agent.diff", "{}");
    CHECK(ok(diff) && diff.find("data")->find("lines")->is_array());
    CHECK(ok(rig.call("agent.rollback", "{}")));
    CHECK(!rig.policy.in_job());
    CHECK(rig.fake.state() == api::AgentState::RolledBack);
    return 0;
}

// The operator's approve, which the agent has no tool for.
bool approve(Rig& rig) {
    std::string text;
    return rig.fake.operator_command(
               api::agent_request(api::kCommandAgentApprove, api::encode_agent_session(rig.fake.session())),
               text) &&
           rig.fake.state() == api::AgentState::Running;
}

int test_full_runs_commands(mcp::Framing f) {
    Rig rig(f, true);
    const Value begun = rig.call("agent.begin", R"({"intent":"play it","job":"mix"})");
    CHECK(ok(begun) && data_text(begun, "profile") == "full");
    const Value play = rig.call("transport.play", R"({"reason":"listen"})");
    CHECK(ok(play) && data_text(play, "message") == "playing");
    CHECK(rig.fake.ran().size() == 1 && rig.fake.ran()[0].command == "transport.play");
    CHECK(rig.fake.ran()[0].reason == "listen");
    // A composite tool runs its own catalogue id, from the contract's table.
    // mix.bounce is destructive, so Auto holds it for the operator
    // (ADR-0341 C3); the approve runs that same catalogue id once.
    const Value bounce = rig.call("mix.bounce", R"({"reason":"print"})");
    CHECK(!ok(bounce) && word(bounce) == api::kAgentDestructive);
    CHECK(rig.fake.state() == api::AgentState::AwaitingReview && rig.fake.ran().size() == 1);
    CHECK(approve(rig));
    CHECK(rig.fake.ran().size() == 2 && rig.fake.ran()[1].command == "mix.bounce");

    const Value m = rig.call("measure.render", R"({"scope":"master"})");
    CHECK(ok(m) && m.find("data")->find("integrated_lufs") != nullptr);
    const Value c = rig.call("agent.commit", R"({"summary":"nothing to change"})");
    CHECK(ok(c));
    CHECK(rig.fake.state() == api::AgentState::Done);
    CHECK(!rig.policy.in_job() && !rig.session.open());
    return 0;
}

// Refusals keep the engine's kAgent* word through the server.
int test_engine_words_reach_the_model(mcp::Framing f) {
    Rig rig(f, true);
    rig.fake.set_recording(true);
    const Value held = rig.call("agent.begin", R"({"intent":"x","job":"general"})");
    CHECK(!ok(held) && word(held) == api::kAgentRecording);
    rig.fake.set_recording(false);

    const Value none = rig.call("agent.commit", R"({"summary":"s"})");
    CHECK(!ok(none) && word(none) == api::kAgentNoSession);

    CHECK(ok(rig.call("agent.begin", R"({"intent":"x","job":"mix"})")));
    const Value again = rig.call("agent.begin", R"({"intent":"y","job":"mix"})");
    CHECK(!ok(again) && word(again) == api::kAgentBusy);
    // A mix job measures before commit; the engine says so too.
    const Value early = rig.call("agent.commit", R"({"summary":"s"})");
    CHECK(!ok(early) && word(early) == api::kAgentUnmeasured);

    const Value bad = rig.call("agent.begin", R"({"intent":"x","job":"party"})");
    CHECK(!ok(bad) && word(bad) == ssp::kWordInvalidArguments);
    return 0;
}

// Review: the commit waits for the operator, the session stays open for
// rollback, the agent has no approve tool, and a destructive command is
// the engine's to queue.
int test_review_mode(mcp::Framing f) {
    Rig rig(f, true);
    CHECK(ok(rig.call("agent.begin", R"({"intent":"x","mode":"review","job":"general"})")));
    const Value bounce = rig.call("mix.bounce", R"({"reason":"print"})");
    CHECK(!ok(bounce) && word(bounce) == api::kAgentDestructive);
    // ADR-0341 C3: the held command blocks the job until the operator rules.
    CHECK(rig.fake.state() == api::AgentState::AwaitingReview);
    CHECK(!ok(rig.call("agent.commit", R"({"summary":"s"})")));
    CHECK(approve(rig));
    const Value c = rig.call("agent.commit", R"({"summary":"s"})");
    CHECK(ok(c) && c.find("data")->find("review")->as_bool());
    CHECK(rig.fake.state() == api::AgentState::AwaitingReview);
    CHECK(rig.session.open());
    CHECK(rig.registry->id_of_mcp_name("agent_approve").empty());
    CHECK(ok(rig.call("agent.rollback", "{}")));
    CHECK(!rig.session.open());
    return 0;
}

int test_without_token_nothing_is_sent(mcp::Framing f) {
    Rig rig(f, true, "short");
    const Value r = rig.call("agent.begin", R"({"intent":"x","job":"general"})");
    CHECK(!ok(r) && word(r) == api::kAgentToken);
    CHECK(rig.link.requests == 0);
    return 0;
}

// The read tools over the real engine copy: refused before agent.begin,
// answered from the staged document after it, and no tool or resource
// registered twice by another provider.
int test_reads(mcp::Framing f) {
    Rig rig(f, true);
    std::string why;
    CHECK(rig.registry->valid(why));
    const Value early = rig.call("session.info", "{}");
    CHECK(!ok(early) && word(early) == api::kAgentNoSession);
    CHECK(ok(rig.call("agent.begin", R"({"intent":"look","job":"general"})")));
    const Value info = rig.call("session.info", "{}");
    CHECK(ok(info) && info.find("data")->find("counts") != nullptr);
    const Value strips = rig.call("session.read", R"({"limit":5})");
    CHECK(ok(strips) && strips.find("data")->find("strips")->find("items")->is_array());
    CHECK(ok(rig.call("transport.read", "{}")));
    const Value bad = rig.call("track.get", R"({"track":"trk:999"})");
    CHECK(!ok(bad) && word(bad) == ssp::kWordInvalidArguments);
    CHECK(!ok(rig.call("tracks.list", R"({"limit":0})")));
    Value resource;
    std::string error;
    CHECK(rig.registry->read("ssp://mixer", resource, error));
    CHECK(resource.find("items") != nullptr);
    CHECK(rig.registry->read("ssp://mixer?offset=0&limit=1", resource, error));
    CHECK(resource.find("items")->items().size() == 1);
    CHECK(!rig.registry->read("ssp://mixer?first", resource, error));
    if (f == mcp::Framing::Mcp) {
        const Value r = rig.send(R"({"jsonrpc":"2.0","id":98,"method":"resources/templates/list"})");
        const Value* list = r.find("result") ? r.find("result")->find("resourceTemplates") : nullptr;
        CHECK(list && list->items().size() == 6);
    }
    return 0;
}

// The operator settled the job in Sonora: the agent's next begin is not told
// that its old one is still open.
int test_begin_after_the_operator_settled(mcp::Framing f) {
    for (const char* answer : {api::kCommandAgentApprove, api::kCommandAgentReject}) {
        Rig rig(f, true);
        CHECK(ok(rig.call("agent.begin", R"({"intent":"x","mode":"review","job":"general"})")));
        CHECK(ok(rig.call("agent.commit", R"({"summary":"s"})")));
        CHECK(!ok(rig.call("agent.begin", R"({"intent":"y","job":"general"})")));
        std::string text;
        CHECK(rig.fake.operator_command(
            api::agent_request(answer, api::encode_agent_session(rig.fake.session())), text));
        CHECK(ok(rig.call("agent.begin", R"({"intent":"y","job":"general"})")));
        CHECK(rig.policy.in_job());
    }
    return 0;
}

// The operator chose Review: an Auto begin answers the mode it really got.
int test_begin_reports_the_operators_mode(mcp::Framing f) {
    Rig rig(f, true);
    std::string text;
    CHECK(rig.fake.operator_command(
        api::agent_request(api::kCommandAgentChoice,
                           api::encode_agent_choice({api::AgentMode::Review, std::nullopt})),
        text));
    const Value begun = rig.call("agent.begin", R"({"intent":"x","mode":"auto","job":"general"})");
    CHECK(ok(begun) && data_text(begun, "mode") == "review");
    CHECK(rig.policy.job().mode == api::AgentMode::Review);
    return 0;
}

int test_tool_list() {
    Rig rig(mcp::Framing::Mcp, false);
    const Value r = rig.send(R"({"jsonrpc":"2.0","id":99,"method":"tools/list"})");
    const Value* tools = r.find("result") ? r.find("result")->find("tools") : nullptr;
    CHECK(tools && tools->items().size() >= 8);
    bool saw_begin = false;
    for (const Value& t : tools->items()) {
        const std::string name = t.find("name")->text();
        CHECK(name.find('.') == std::string::npos);
        CHECK(name.size() <= 64);
        CHECK(t.find("annotations") && t.find("annotations")->find("destructiveHint"));
        if (name == "agent_begin") saw_begin = true;
    }
    CHECK(saw_begin);
    return 0;
}

// The server as main() builds it (ServerTools), on the contract's fake.
struct ServerRig {
    model::History live{model::new_session(model::SessionSettings{})};
    FakeAgentSession fake;
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session;
    ssp::SchemaCatalog catalog;
    std::unique_ptr<ServerTools> tools;
    std::unique_ptr<ssp::Registry> registry;
    std::unique_ptr<mcp::Server> server;
    int next_id = 1;

    ServerRig() : fake(live, server_config()), session(link, kToken, true, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        tools = std::make_unique<ServerTools>(catalog, session, api::AgentMode::Auto, "");
        registry = std::make_unique<ssp::Registry>(tools->providers(), gate);
        server = std::make_unique<mcp::Server>(*registry, mcp::Framing::Jsonl);
    }
    static FakeAgentSession::Config server_config() {
        FakeAgentSession::Config c = config(true);
        c.commands["session.import_audio"] = "staged: AddSource; AddTrack; PlaceRegion";
        c.commands["zoom.fit_session"] = "sent to the interface: zoom.fit_session";
        c.commands["edit.sync_tracks"] = "sent to the interface: edit.sync_tracks";
        return c;
    }
    Value call(const std::string& id, const std::string& args) {
        std::string reply;
        const std::string line = R"({"id":)" + std::to_string(next_id++) + R"(,"tool":")" + id +
                                 R"(","arguments":)" + args + "}";
        if (!server->handle(line, reply)) return Value::null();
        return testing::parse_or_null(reply);
    }
};

// ADR-0380 slice T1: every coverage.json row that names a tool is served by
// the server main() builds; a row whose tool no provider registers (as
// insert.add was) fails here, not in the agent's first mix.
int test_every_coverage_tool_is_registered() {
    ServerRig rig;
    std::string why;
    CHECK(rig.registry->valid(why));
    std::ifstream in(std::string(SSP_SCHEMA_DIR) + "/coverage.json", std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    Value table;
    sonora::json::Error error;
    CHECK(in && sonora::json::parse(ss.str(), table, error) && table.find("entries"));
    int tools = 0, missing = 0, excluded = 0;
    for (const Value& e : table.find("entries")->items()) {
        const Value* tool = e.find("tool");
        if (!tool || !tool->is_string()) {
            ++excluded;
            continue;
        }
        ++tools;
        if (rig.registry->id_of_mcp_name(ssp::mcp_tool_name(tool->text())).empty()) {
            std::fprintf(stderr, "coverage row %s: tool %s is not registered\n",
                         e.find("id")->text().c_str(), tool->text().c_str());
            ++missing;
        }
        // ADR-0380 T2: a command row's tool may run its id, so the agent.command
        // the tool sends is not refused as unmapped. The agent.* rows and
        // plan.propose have wire commands of their own, not agent.command.
        const std::string id = e.find("id")->text();
        const bool own_wire = id.compare(0, 6, "agent.") == 0 || id == "mix.plan.propose";
        if (e.find("source")->text() == "command" && !own_wire &&
            !api::agent_command_mapped(tool->text(), id)) {
            std::fprintf(stderr, "coverage row %s: tool %s may not run it\n", id.c_str(),
                         tool->text().c_str());
            ++missing;
        }
    }
    // Appendix A of the plan: only carriers, the operator's decisions,
    // app.quit, the features Sonora lacks and MIDI stay without a tool.
    CHECK(tools > 330 && missing == 0 && excluded < 35);
    return 0;
}

// ADR-0380 U2: ui.command relays a view id through agent.command and never
// carries a document command; sync.tracks opens Sync Tracks.
int test_ui_tools_relay() {
    ServerRig rig;
    CHECK(ok(rig.call("agent.begin", R"({"intent":"look","job":"general"})")));
    const Value zoom = rig.call("ui.command", R"({"command":"zoom.fit_session","reason":"see it all"})");
    CHECK(ok(zoom));
    CHECK(rig.fake.ran().size() == 1);
    if (rig.fake.ran().size() == 1) {
        CHECK(rig.fake.ran()[0].tool == "ui.command" && rig.fake.ran()[0].command == "zoom.fit_session");
    }
    const Value doc = rig.call("ui.command", R"({"command":"track.delete","reason":"sneak"})");
    CHECK(!ok(doc) && word(doc) == ssp::kWordInvalidArguments);
    CHECK(ok(rig.call("sync.tracks", R"({"reason":"align the kit"})")));
    CHECK(rig.fake.ran().size() == 2);
    if (rig.fake.ran().size() == 2) {
        CHECK(rig.fake.ran()[1].tool == "sync.tracks" && rig.fake.ran()[1].command == "edit.sync_tracks");
    }
    return 0;
}

// What a read names, a write takes: the ids go from one to the other as they
// are, with nothing rewritten on the way.
int test_read_ids_feed_the_writes() {
    ServerRig rig;
    model::Id next = rig.live.current().next_id;
    model::AddTrack track;
    track.track = next++;
    track.playlist = next++;
    track.name = "Kick";
    track.playlist_name = "Kick.01";
    track.mix.input = {0};
    model::AddSource source;
    source.source.id = next++;
    source.source.path = "audio/kick.wav";
    source.source.length = 960000;
    model::PlaceRegion place;
    place.playlist = track.playlist;
    place.region.id = next++;
    place.region.name = "take";
    place.region.length = 48000;
    place.region.channels = {model::SourceRef{source.source.id, 0}};
    place.split_right_id = next + 10;
    std::string error;
    CHECK(rig.live.apply(model::Operation(track), error));
    CHECK(rig.live.apply(model::Operation(source), error));
    CHECK(rig.live.apply(model::Operation(place), error));

    CHECK(ok(rig.call("agent.begin", R"({"intent":"edit","job":"general"})")));
    const std::string ref = "trk:" + std::to_string(track.track);
    const Value read = rig.call("regions.list", R"({"track":")" + ref + "\"}");
    CHECK(ok(read));
    if (!ok(read)) return 1;
    const Value* data = read.find("data");
    const std::string playlist = data->find("playlist")->text();
    const Value& region = data->find("regions")->find("items")->items()[0];
    const std::string id = region.find("id")->text();
    std::string channels, why;
    CHECK(sonora::json::write(*region.find("channels"), channels, why));
    CHECK(ok(rig.call("region.move", R"({"playlist":")" + playlist + R"(","region":")" + id +
                                         R"(","position":96000,"reason":"later"})")));
    CHECK(ok(rig.call("region.place", R"({"playlist":")" + playlist +
                                          R"(","position":0,"length":48000,"channels":)" + channels +
                                          R"(,"reason":"again"})")));
    const Value files = rig.call("sources.list", "{}");
    CHECK(ok(files) && files.find("data")->find("items")->items()[0].find("id")->text() ==
                           region.find("channels")->items()[0].find("source")->text());
    // The form the reads gave before is still taken.
    CHECK(ok(rig.call("region.move", R"({"playlist":")" + playlist + R"(","region":"reg:)" +
                                         std::to_string(place.region.id) +
                                         R"(","position":192000,"reason":"later"})")));
    return 0;
}

// source.import_file is the contract's staged pair: it runs at once, never
// held, with the argument the engine decodes.
int test_import_file_runs_staged() {
    ServerRig rig;
    CHECK(ok(rig.call("agent.begin", R"({"intent":"print the drums","job":"general"})")));
    const Value r = rig.call("source.import_file", R"({"path":"/home/me/drums.wav","track":"trk:12",)"
                                                   R"("at":48000,"name":"Drums","reason":"print"})");
    CHECK(ok(r) && rig.fake.state() == api::AgentState::Running);
    CHECK(rig.fake.ran().size() == 1);
    if (rig.fake.ran().size() == 1) {
        const api::AgentCommand& c = rig.fake.ran()[0];
        CHECK(c.tool == "source.import_file" && c.command == "session.import_audio");
        api::AgentImportFile got;
        std::string why;
        CHECK(api::decode_agent_import_file(c.argument, got, why));
        CHECK(got.path == "/home/me/drums.wav" && got.track == 12 && got.at == 48000 &&
              got.name == "Drums");
    }
    const Value rel = rig.call("source.import_file", R"({"path":"drums.wav","reason":"x"})");
    CHECK(!ok(rel) && word(rel) == api::kAgentPolicy);
    const Value bad = rig.call("source.import_file", R"({"path":"/a.wav","track":"bus:3","reason":"x"})");
    CHECK(!ok(bad) && word(bad) == api::kAgentPolicy);
    CHECK(rig.fake.ran().size() == 1);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    for (mcp::Framing f : {mcp::Framing::Mcp, mcp::Framing::Jsonl}) {
        const int before = failed;
        failed += test_degrades_to_careful(f);
        failed += test_full_runs_commands(f);
        failed += test_engine_words_reach_the_model(f);
        failed += test_review_mode(f);
        failed += test_without_token_nothing_is_sent(f);
        failed += test_reads(f);
        failed += test_begin_after_the_operator_settled(f);
        failed += test_begin_reports_the_operators_mode(f);
        if (failed != before) std::fprintf(stderr, "in framing %s\n", framing_name(f));
    }
    failed += test_tool_list();
    failed += test_every_coverage_tool_is_registered();
    failed += test_import_file_runs_staged();
    failed += test_ui_tools_relay();
    failed += test_read_ids_feed_the_writes();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_conformance: ok");
    return 0;
}
