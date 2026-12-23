// SPDX-License-Identifier: GPL-3.0-or-later
//
// latency.report (plan engine.bounce_realtime_lead B2) through the whole
// server (published schemas, registry, policy, gate, agent session) against
// the contract's FakeAgentSession, which answers the command with the
// report's JSON as the engine does: the tool maps to the engine's command,
// its data is the parsed report with every number the fake published, a
// reply that is not a report is refused, and Careful runs nothing.
#include <cstdio>
#include <memory>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../mcp/server.h"
#include "../policy/session_policy.h"
#include "../ssp/registry.h"
#include "../ssp/latency_provider.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "fakes.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/api/latency_report.h"
#include "sonora/command.h"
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
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok : Reply::Refused;
    }

private:
    FakeAgentSession& fake_;
};

// What the engine answers: built by the contract's own encoder.
std::string report_text() {
    api::LatencyReport r;
    r.sample_rate = 48000;
    r.compensation_frames = 2048;
    r.compensation_shortfall_frames = 64;
    r.master_latency_frames = 128;
    api::LatencyStrip t;
    t.id = "trk:3";
    t.name = "Kick";
    t.shortfall_frames = 64;
    t.inserts.push_back({0, "Limiter", 2048, false});
    api::LatencyStrip m;
    m.kind = api::LatencyStripKind::Master;
    m.id = "master";
    m.name = "Master";
    r.strips = {t, m};
    return api::latency_report_json(r);
}

FakeAgentSession::Config config(bool full, bool scripted) {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = full;
    if (scripted) c.commands["latency.report"] = report_text();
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
    std::unique_ptr<ssp::SessionProvider> session_tools;
    std::unique_ptr<ssp::LatencyProvider> latency_tools;
    std::unique_ptr<ssp::Registry> registry;
    std::unique_ptr<mcp::Server> server;

    explicit Rig(bool full = true, bool scripted = true) : fake(live, config(full, scripted)), session(link, kToken, full, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        latency_tools = std::make_unique<ssp::LatencyProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{session_tools.get(), latency_tools.get()}, gate);
        server = std::make_unique<mcp::Server>(*registry, mcp::Framing::Jsonl);
    }

    Value call(const std::string& id, const std::string& args) {
        std::string reply;
        if (!server->handle(R"({"id":1,"tool":")" + id + R"(","arguments":)" + args + "}", reply))
            return Value::null();
        return testing::parse_or_null(reply);
    }
};

std::int64_t num(const Value* v) {
    std::int64_t n = -1;
    return v != nullptr && v->to_int64(n) ? n : -1;
}

bool ok(const Value& v) { return v.is_object() && v.find("ok") && v.find("ok")->as_bool(); }

int test_tool_and_command() {
    Rig rig;
    std::string why;
    CHECK(rig.registry->valid(why));
    const auto tools = rig.latency_tools->tools();
    CHECK(tools.size() == 1 && tools[0].name == "latency.report" && tools[0].command == "latency.report");
    if (tools.size() != 1) return 1;
    const Value* ro = tools[0].annotations.find("readOnlyHint");
    const Value* d = tools[0].annotations.find("destructiveHint");
    CHECK(ro && ro->as_bool() && d && !d->as_bool());
    CHECK(!api::agent_command_destructive("latency.report"));
    CHECK(api::agent_command_mapped("latency.report", "latency.report"));
    CHECK(sonora::find_command("latency.report") != nullptr);
    return 0;
}

int test_full_answers_the_numbers() {
    Rig rig;
    CHECK(ok(rig.call("agent.begin", R"({"intent":"read latency","job":"general"})")));
    const Value r = rig.call("latency.report", "{}");
    CHECK(ok(r));
    CHECK(rig.fake.ran().size() == 1 && rig.fake.ran()[0].command == "latency.report" &&
          rig.fake.ran()[0].tool == "latency.report" && rig.fake.ran()[0].argument.empty());
    const Value* data = r.find("data");
    CHECK(data != nullptr && data->is_object());
    if (data == nullptr || !data->is_object()) return 1;
    CHECK(num(data->find("compensation_frames")) == 2048);
    CHECK(num(data->find("compensation_shortfall_frames")) == 64);
    CHECK(num(data->find("master_latency_frames")) == 128);
    const Value* strips = data->find("strips");
    CHECK(strips != nullptr && strips->items().size() == 2);
    if (strips == nullptr || strips->items().size() != 2) return 1;
    const Value& kick = strips->items()[0];
    CHECK(kick.find("id")->text() == "trk:3" && num(kick.find("shortfall_frames")) == 64);
    CHECK(num(kick.find("inserts")->items()[0].find("latency_frames")) == 2048);
    return 0;
}

int test_reply_that_is_not_a_report() {
    sonora::json::Value data;
    ssp::ToolResult refusal;
    CHECK(!ssp::latency_report_data("not json", data, refusal) && refusal.is_error);
    CHECK(!ssp::latency_report_data("[1,2]", data, refusal));
    CHECK(ssp::latency_report_data("{\"strips\":[]}", data, refusal));
    return 0;
}

int test_careful_runs_nothing() {
    Rig rig(false);
    CHECK(ok(rig.call("agent.begin", R"({"intent":"read latency","job":"general"})")));
    CHECK(!ok(rig.call("latency.report", "{}")));
    CHECK(rig.fake.ran().empty());
    return 0;
}

// The engine failing the command (no state published yet) is an error to the
// caller, never a report of zeros.
int test_engine_refusal_is_an_error() {
    Rig rig(true, false);
    CHECK(ok(rig.call("agent.begin", R"({"intent":"read latency","job":"general"})")));
    const Value r = rig.call("latency.report", "{}");
    CHECK(!ok(r) && r.find("data") == nullptr);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_tool_and_command();
    failed += test_full_answers_the_numbers();
    failed += test_reply_that_is_not_a_report();
    failed += test_careful_runs_nothing();
    failed += test_engine_refusal_is_an_error();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_latency_tools: ok");
    return 0;
}
