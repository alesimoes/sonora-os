// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice T3f: the session, file, import and bounce tools through the whole
// server (published schemas, registry, policy, gate, agent session) against
// the contract's FakeAgentSession. The argument each sends, the command it
// runs, Review holding the destructive ones, the staged edits, and that
// every tool's destructiveHint is the contract's word on its command.
#include <cstdio>
#include <memory>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../mcp/server.h"
#include "../policy/session_policy.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_session.h"
#include "fakes.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/autosave_restore.h"
#include "sonora/api/bounce.h"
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
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok : Reply::Refused;
    }

private:
    FakeAgentSession& fake_;
};

FakeAgentSession::Config config() {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = true;
    c.commands["mix.bounce"] = "bouncing";
    c.commands["app.save"] = "saved";
    c.commands["app.save_as"] = "saved as";
    c.commands["session.import_audio"] = "imported";
    return c;
}

struct Rig {
    model::History live{model::new_session(model::SessionSettings{})};
    FakeAgentSession fake{live, config()};
    FakeAgentLink link{fake};
    testing::StepClock clock;
    policy::SessionPolicy policy{clock};
    bridge::EngineGate gate{link, policy};
    bridge::AgentSession session{link, kToken, true, policy};
    ssp::SchemaCatalog catalog;
    std::unique_ptr<ssp::SessionProvider> session_tools;
    std::unique_ptr<ssp::CommandProvider> command_tools;
    std::unique_ptr<ssp::SessionWriteProvider> write_tools;
    std::unique_ptr<ssp::Registry> registry;
    std::unique_ptr<mcp::Server> server;

    Rig() {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        command_tools = std::make_unique<ssp::CommandProvider>(catalog, session);
        write_tools = std::make_unique<ssp::SessionWriteProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{session_tools.get(), command_tools.get(), write_tools.get()},
            gate);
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

std::string word(const Value& v) {
    const Value* w = v.is_object() ? v.find("word") : nullptr;
    return w ? w->text() : std::string();
}

int test_registry_is_valid() {
    Rig rig;
    std::string why;
    CHECK(rig.registry->valid(why));
    if (!why.empty()) std::fprintf(stderr, "%s\n", why.c_str());
    CHECK(rig.write_tools->tools().size() == ssp::kSessionWriteToolCount);
    return 0;
}

// The hint is the contract's: x-ssp-runs names the table's command and its
// destructiveHint is agent_command_destructive() of it, never the schema's own.
int test_hints_follow_the_contract() {
    Rig rig;
    for (const ssp::ToolSpec& t : rig.write_tools->tools()) {
        const Value* d = t.annotations.find("destructiveHint");
        CHECK(d != nullptr);
        if (t.command.empty()) {
            CHECK(t.kind == "write" && !d->as_bool());
        } else {
            CHECK(t.kind == "file" && d->as_bool() == api::agent_command_destructive(t.command));
        }
    }
    CHECK(api::agent_command_destructive("mix.bounce"));
    CHECK(api::agent_command_destructive("app.save_as"));
    return 0;
}

int test_arguments() {
    std::string arg, why;
    Value a = testing::parse_or_null(
        R"({"mode":"realtime","file":"wav","format":"int16","start":48000,"end":96000,)"
        R"("normalise_lufs":-14,"stop_on_dropout":true,"name":"Mix v2","reason":"r"})");
    CHECK(ssp::session_command_argument("bounce.mix", a, arg, why));
    api::BounceOptions o;
    CHECK(api::parse_bounce_argument(arg, o, why));
    CHECK(o.mode == api::BounceMode::RealTime && o.file == api::BounceFile::Wav &&
          o.format == api::BounceFormat::Int16 && o.start == 48000 && o.end == 96000 &&
          o.normalise && o.target_lufs == -14.0 && o.stop_on_dropout && o.name == "Mix v2");
    // Refused, naming the field: a dropout stop offline, a range backwards,
    // a path as a name, a 32-bit float FLAC (the engine's own parser).
    CHECK(!ssp::session_command_argument(
        "bounce.mix", testing::parse_or_null(R"({"stop_on_dropout":true})"), arg, why));
    CHECK(!ssp::session_command_argument(
        "bounce.mix", testing::parse_or_null(R"({"start":10,"end":5})"), arg, why));
    CHECK(!ssp::session_command_argument(
        "bounce.mix", testing::parse_or_null(R"({"name":"../x"})"), arg, why));
    CHECK(!ssp::session_command_argument(
        "bounce.mix", testing::parse_or_null(R"({"file":"flac","format":"float32"})"), arg, why));

    CHECK(ssp::session_command_argument(
        "session.save_as", testing::parse_or_null(R"({"file":"/s/Song/Song v2.sonora"})"), arg, why));
    CHECK(arg == "/s/Song/Song v2.sonora");
    CHECK(!ssp::session_command_argument(
        "session.save_as", testing::parse_or_null(R"({"file":"Song.sonora"})"), arg, why));
    CHECK(!ssp::session_command_argument(
        "session.save_as", testing::parse_or_null(R"({"file":"/s/../t/Song.sonora"})"), arg, why));
    CHECK(ssp::session_command_argument(
        "session.open", testing::parse_or_null(R"({"file":"/s/A.sonora","restore_autosave":true})"),
        arg, why));
    CHECK(arg == std::string(api::kLoadRestoreAutosavePrefix) + "/s/A.sonora");
    CHECK(!ssp::session_command_argument(
        "session.import", testing::parse_or_null(R"({"file":"loop.wav"})"), arg, why));
    return 0;
}

int test_auto_runs_and_review_holds() {
    {
        Rig rig;
        CHECK(ok(rig.call("agent.begin", R"({"intent":"deliver","job":"general"})")));
        // bounce.mix is destructive: Auto holds it for the operator
        // (ADR-0341 C3) and the approve runs it with its argument.
        const Value held = rig.call("bounce.mix", R"({"file":"wav","name":"Mix","reason":"print"})");
        CHECK(!ok(held) && word(held) == api::kAgentDestructive);
        CHECK(rig.fake.state() == api::AgentState::AwaitingReview && rig.fake.ran().empty());
        std::string text;
        CHECK(rig.fake.operator_command(
            api::agent_request(api::kCommandAgentApprove, api::encode_agent_session(rig.fake.session())),
            text));
        CHECK(rig.fake.state() == api::AgentState::Running);
        CHECK(ok(rig.call("session.save", R"({"reason":"keep"})")));
        CHECK(rig.fake.ran().size() == 2);
        if (rig.fake.ran().size() == 2) {
            CHECK(rig.fake.ran()[0].command == "mix.bounce" && rig.fake.ran()[0].tool == "bounce.mix");
            CHECK(rig.fake.ran()[0].argument.find("file=wav") != std::string::npos);
            CHECK(rig.fake.ran()[1].command == "app.save" && rig.fake.ran()[1].argument.empty());
        }
    }
    {
        // Review: a destructive command never runs before the operator.
        Rig rig;
        CHECK(ok(rig.call("agent.begin", R"({"intent":"deliver","mode":"review","job":"general"})")));
        // ADR-0341 C3: each is held in turn; the operator's reject drops it
        // unrun, and nothing else runs while one waits.
        std::string text;
        const auto reject = [&rig, &text] {
            return rig.fake.operator_command(
                api::agent_request(api::kCommandAgentReject, api::encode_agent_session(rig.fake.session())),
                text);
        };
        const Value b = rig.call("bounce.mix", R"({"reason":"print"})");
        CHECK(!ok(b) && word(b) == api::kAgentDestructive);
        const Value waiting = rig.call("session.save", R"({"reason":"keep"})");
        CHECK(!ok(waiting) && word(waiting) == api::kAgentAwaitingReview);
        CHECK(reject());
        const Value s = rig.call("session.save_as", R"({"file":"/s/Song/v2.sonora","reason":"v2"})");
        CHECK(!ok(s) && word(s) == api::kAgentDestructive);
        CHECK(reject());
        CHECK(rig.fake.ran().empty());
        // A plain save is not destructive and runs.
        CHECK(ok(rig.call("session.save", R"({"reason":"keep"})")));
        CHECK(rig.fake.ran().size() == 1);
    }
    return 0;
}

// Until the contract maps and classifies them, the tools that would drop
// unsaved work refuse without reaching the engine.
int test_unclassified_commands_stay_closed() {
    Rig rig;
    CHECK(ok(rig.call("agent.begin", R"({"intent":"x","job":"general"})")));
    const Value o = rig.call("session.open", R"({"file":"/s/A.sonora","reason":"switch"})");
    CHECK(!ok(o) && word(o) == api::kAgentPolicy);
    const Value d = rig.call("session.discard_autosave", R"({"reason":"revert"})");
    CHECK(!ok(d) && word(d) == api::kAgentPolicy);
    CHECK(rig.fake.ran().empty());
    return 0;
}

// ADR-0348: session.import is mapped and destructive, so the import waits
// for the operator in every mode and never runs on the agent's word.
int test_import_is_held_for_the_operator() {
    CHECK(api::agent_command_mapped("session.import", "session.import_audio"));
    CHECK(api::agent_command_destructive("session.import_audio"));
    for (const char* mode : {"auto", "review"}) {
        Rig rig;
        CHECK(ok(rig.call("agent.begin", std::string(R"({"intent":"x","mode":")") + mode +
                                             R"(","job":"general"})")));
        const Value i = rig.call("session.import", R"({"file":"/a/loop.wav","reason":"add"})");
        CHECK(!ok(i) && word(i) == api::kAgentDestructive);
        CHECK(rig.fake.ran().empty() && rig.fake.state() == api::AgentState::AwaitingReview);
    }
    return 0;
}

int test_staged_edits() {
    Rig rig;
    CHECK(ok(rig.call("agent.begin", R"({"intent":"tidy","job":"general"})")));
    const Value s = rig.call("session.settings", R"j({"name":"Song (final)","reason":"rename"})j");
    CHECK(ok(s));
    CHECK(rig.fake.staged_count() == 1);
    // A relink of a source the session does not have is the engine's to
    // refuse; the tool stages nothing then.
    const Value r = rig.call("session.relink", R"({"source":999,"path":"/m/a.wav","reason":"found"})");
    CHECK(!ok(r));
    CHECK(rig.fake.staged_count() == 1);
    const Value bad = rig.call("session.relink", R"({"source":0,"path":"/m/a.wav","reason":"x"})");
    CHECK(!ok(bad) && word(bad) == ssp::kWordInvalidArguments);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_registry_is_valid();
    failed += test_hints_follow_the_contract();
    failed += test_arguments();
    failed += test_auto_runs_and_review_holds();
    failed += test_unclassified_commands_stay_closed();
    failed += test_import_is_held_for_the_operator();
    failed += test_staged_edits();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_write_session: ok");
    return 0;
}
