// SPDX-License-Identifier: GPL-3.0-or-later
//
// render.subset and render.solo (plan finisher.role_rack G1) through the
// whole server (published schemas, registry, policy, gate, agent session)
// against the contract's FakeAgentSession: the argument each sends, the one
// command both run, the render id each answers, and that neither is
// destructive nor runs in Careful (agent.command is Full only).
#include <cstdio>
#include <memory>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../mcp/server.h"
#include "../policy/session_policy.h"
#include "../ssp/registry.h"
#include "../ssp/render_provider.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "fakes.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/api/subset_render.h"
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

FakeAgentSession::Config config(bool full) {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = full;
    c.commands["mix.render_subset"] = "bouncing";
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
    std::unique_ptr<ssp::RenderProvider> render_tools;
    std::unique_ptr<ssp::Registry> registry;
    std::unique_ptr<mcp::Server> server;

    explicit Rig(bool full = true) : fake(live, config(full)), session(link, kToken, full, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        render_tools = std::make_unique<ssp::RenderProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{session_tools.get(), render_tools.get()}, gate);
        server = std::make_unique<mcp::Server>(*registry, mcp::Framing::Jsonl);
    }

    Value call(const std::string& id, const std::string& args) {
        std::string reply;
        if (!server->handle(R"({"id":1,"tool":")" + id + R"(","arguments":)" + args + "}", reply))
            return Value::null();
        return testing::parse_or_null(reply);
    }
};

bool ok(const Value& v) { return v.is_object() && v.find("ok") && v.find("ok")->as_bool(); }

int test_tools_and_hints() {
    Rig rig;
    std::string why;
    CHECK(rig.registry->valid(why));
    CHECK(rig.render_tools->tools().size() == 2);
    for (const ssp::ToolSpec& t : rig.render_tools->tools()) {
        CHECK(t.command == api::kCommandRenderSubset);
        const Value* d = t.annotations.find("destructiveHint");
        const Value* ro = t.annotations.find("readOnlyHint");
        CHECK(d && !d->as_bool() && ro && ro->as_bool());
    }
    CHECK(api::agent_command_mapped("render.subset", "mix.render_subset"));
    CHECK(api::agent_command_mapped("render.solo", "mix.render_subset"));
    CHECK(!api::agent_command_destructive("mix.render_subset"));
    return 0;
}

int test_arguments() {
    std::string arg, why;
    api::SubsetRenderArgs a;
    CHECK(ssp::render_command_argument(
        "render.subset",
        testing::parse_or_null(R"({"strips":["trk:1","bus:2"],"range":{"start_s":1.5,"end_s":3}})"),
        "render-x", arg, why));
    CHECK(api::parse_subset_render_argument(arg, a, why));
    CHECK(a.strips.size() == 2 && a.strips[0] == "trk:1" && a.strips[1] == "bus:2" && a.start_s == 1.5 &&
          a.end_s == 3.0 && a.sends == api::SubsetRenderSends::Include && a.name == "render-x");
    // render.solo: the room is left out unless asked for.
    CHECK(ssp::render_command_argument(
        "render.solo", testing::parse_or_null(R"({"strip":"trk:4","range":{"start_s":0,"end_s":30}})"),
        "r1", arg, why));
    CHECK(api::parse_subset_render_argument(arg, a, why) && a.sends == api::SubsetRenderSends::Private &&
          a.strips.size() == 1 && a.strips[0] == "trk:4");
    CHECK(ssp::render_command_argument(
        "render.solo",
        testing::parse_or_null(R"({"strip":"trk:4","range":{"start_s":0,"end_s":30},"include_room":true})"),
        "r2", arg, why));
    CHECK(api::parse_subset_render_argument(arg, a, why) && a.sends == api::SubsetRenderSends::Include);
    // Refused: a backwards range, a strip id with a space in it.
    CHECK(!ssp::render_command_argument(
        "render.solo", testing::parse_or_null(R"({"strip":"trk:4","range":{"start_s":5,"end_s":2}})"), "r",
        arg, why));
    CHECK(!ssp::render_command_argument(
        "render.subset", testing::parse_or_null(R"({"strips":["trk 1"],"range":{"start_s":0,"end_s":2}})"),
        "r", arg, why));
    // The parser refuses what the formatter never writes.
    CHECK(!api::parse_subset_render_argument("strips=trk:1 start_s=0 end_s=1 sends=include", a, why));
    CHECK(!api::parse_subset_render_argument("strips=trk:1 start_s=0 end_s=1 sends=all name=x", a, why));
    CHECK(!api::parse_subset_render_argument("strips=trk:1 strips=trk:2 start_s=0 end_s=1 sends=include name=x",
                                             a, why));
    CHECK(!api::parse_subset_render_argument("strips=trk:1 start_s=0 end_s=1 sends=include name=../x", a, why));
    return 0;
}

int test_full_runs_the_command() {
    Rig rig;
    CHECK(ok(rig.call("agent.begin", R"({"intent":"measure","job":"general"})")));
    CHECK(ok(rig.call("render.solo", R"({"strip":"trk:4","range":{"start_s":0,"end_s":2}})")));
    CHECK(ok(rig.call("render.subset", R"({"strips":["trk:1"],"range":{"start_s":0,"end_s":2}})")));
    CHECK(rig.fake.ran().size() == 2);
    if (rig.fake.ran().size() != 2) return 1;
    api::SubsetRenderArgs a, b;
    std::string why;
    CHECK(rig.fake.ran()[0].command == "mix.render_subset" && rig.fake.ran()[0].tool == "render.solo");
    CHECK(rig.fake.ran()[1].command == "mix.render_subset" && rig.fake.ran()[1].tool == "render.subset");
    CHECK(api::parse_subset_render_argument(rig.fake.ran()[0].argument, a, why));
    CHECK(api::parse_subset_render_argument(rig.fake.ran()[1].argument, b, why));
    // Each call its own render id.
    CHECK(a.name.compare(0, 7, "render-") == 0 && a.name != b.name);
    return 0;
}

int test_careful_runs_nothing() {
    Rig rig(false);
    CHECK(ok(rig.call("agent.begin", R"({"intent":"measure","job":"general"})")));
    CHECK(!ok(rig.call("render.solo", R"({"strip":"trk:4","range":{"start_s":0,"end_s":2}})")));
    CHECK(rig.fake.ran().empty());
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_tools_and_hints();
    failed += test_arguments();
    failed += test_full_runs_the_command();
    failed += test_careful_runs_nothing();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_render_tools: ok");
    return 0;
}
