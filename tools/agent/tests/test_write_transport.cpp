// SPDX-License-Identifier: GPL-3.0-or-later
//
// Slice T3a: the transport and record tools over the published schemas, the
// registry, the policy, the hello gate and the contract's FakeAgentSession.
// What must hold on the record path: while a take is in flight only
// transport.stop runs, stop is never destructive, no tool forges a take, a
// Careful job and an engine without agent.control run no transport at all,
// and a typed argument reaches the engine as the text the key router takes.
#include <cstdio>
#include <memory>
#include <string>

#include "../bridge/agent_session.h"
#include "../bridge/engine_gate.h"
#include "../policy/session_policy.h"
#include "../ssp/registry.h"
#include "../ssp/schema_catalog.h"
#include "../ssp/session_provider.h"
#include "../ssp/write_transport.h"
#include "fakes.h"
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

class FakeAgentLink final : public bridge::EngineLink {
public:
    explicit FakeAgentLink(FakeAgentSession& fake) : fake_(fake) {}
    bool capable = true;
    int requests = 0;
    bool ensure_connected() override { return true; }
    bool has_capability(std::string_view n) const override {
        return capable && n == bridge::kAgentCapability;
    }
    Reply request(const char* command, const std::string& argument, std::string& text) override {
        ++requests;
        return fake_.command(api::agent_request(command, argument), text) ? Reply::Ok
                                                                          : Reply::Refused;
    }

private:
    FakeAgentSession& fake_;
};

FakeAgentSession::Config config(bool full_allowed) {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = full_allowed;
    for (const char* id :
         {"transport.play", "transport.stop", "transport.locate", "transport.record",
          "transport.toggle_record", "transport.punch", "transport.record_ready",
          "transport.toggle_loop", "transport.toggle_loop_record", "transport.punch_selection",
          "transport.set_pre_roll", "transport.varispeed", "transport.return_to_zero"})
        c.commands[id] = "ok";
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
    std::unique_ptr<ssp::CommandProvider> command_tools;
    std::unique_ptr<ssp::TransportProvider> transport_tools;
    std::unique_ptr<ssp::Registry> registry;
    testing::NeverCancelledCtx ctx;

    explicit Rig(bool full_allowed)
        : fake(live, config(full_allowed)), session(link, kToken, true, policy) {
        std::string why;
        if (!catalog.load(SSP_SCHEMA_DIR, why)) std::fprintf(stderr, "schemas: %s\n", why.c_str());
        session_tools = std::make_unique<ssp::SessionProvider>(catalog, session, api::AgentMode::Auto);
        command_tools = std::make_unique<ssp::CommandProvider>(catalog, session);
        transport_tools = std::make_unique<ssp::TransportProvider>(catalog, session);
        registry = std::make_unique<ssp::Registry>(
            std::vector<ssp::ToolProvider*>{session_tools.get(), command_tools.get(),
                                            transport_tools.get()},
            gate);
    }

    ssp::ToolResult call(const std::string& tool, const std::string& args) {
        ssp::ToolResult r;
        if (registry->call(tool, testing::parse_or_null(args), ctx, r) !=
            ssp::Registry::CallStatus::Ran) {
            r.is_error = true;
            r.word = "unknown-tool";
        }
        return r;
    }

    bool begin() { return !call("agent.begin", R"({"intent":"take","job":"general"})").is_error; }

    const api::AgentCommand* last() const {
        return fake.ran().empty() ? nullptr : &fake.ran().back();
    }
};

bool refused_with(const ssp::ToolResult& r, const char* word) {
    return r.is_error && r.word == word;
}

// Every hand-written transport tool loads, is served once and by its own
// provider, and no tool records, forges or adds a source.
int test_surface() {
    Rig rig(true);
    std::string why;
    CHECK(rig.registry->valid(why));
    int transport = 0;
    for (const ssp::ToolSpec& t : rig.registry->tools()) {
        if (t.kind == ssp::kTransportKind) ++transport;
        for (const char* never : api::kAgentNeverOps) {
            CHECK(t.name != never);
            for (const std::string& op : t.ops) CHECK(op != never);
        }
    }
    CHECK(transport == 11);
    for (const char* id : {"transport.locate", "transport.play", "transport.punch_selection",
                           "transport.varispeed", "transport.set_post_roll"}) {
        const ssp::ToolSpec* s = rig.catalog.find(id);
        CHECK(s && s->kind == ssp::kTransportKind && s->command == id);
    }
    for (const ssp::ToolSpec& t : rig.command_tools->tools()) CHECK(t.kind != ssp::kTransportKind);
    // The record commands without an argument stay generated, and stop is
    // never destructive: it keeps the take.
    for (const char* id : {"transport.stop", "transport.record", "transport.record_ready",
                           "transport.toggle_record", "transport.punch"}) {
        const ssp::ToolSpec* s = rig.catalog.find(id);
        CHECK(s && s->kind == "command" && s->command == id);
        CHECK(!s->annotations.find("destructiveHint")->as_bool());
        CHECK(!api::agent_command_destructive(id));
    }
    return 0;
}

// Typed fields reach the engine as the key router's argument text.
int test_arguments_reach_the_engine() {
    Rig rig(true);
    CHECK(rig.begin());
    CHECK(!rig.call("transport.locate", R"({"frame":48000,"reason":"to the chorus"})").is_error);
    CHECK(rig.last() && rig.last()->command == "transport.locate" &&
          rig.last()->argument == "48000" && rig.last()->reason == "to the chorus");
    CHECK(!rig.call("transport.play", R"({"reason":"listen"})").is_error);
    CHECK(rig.last()->command == "transport.play" && rig.last()->argument.empty());
    CHECK(!rig.call("transport.play", R"({"from":0,"to":96000,"reason":"listen"})").is_error);
    CHECK(rig.last()->argument == "0-96000");
    CHECK(!rig.call("transport.punch_selection", R"({"from":1000,"to":2000,"reason":"fix"})")
               .is_error);
    CHECK(rig.last()->command == "transport.punch_selection" && rig.last()->argument == "1000-2000");
    CHECK(!rig.call("transport.set_pre_roll", R"({"frames":96000,"reason":"cue"})").is_error);
    CHECK(rig.last()->argument == "96000");
    CHECK(!rig.call("transport.varispeed", R"({"ratio":1.25,"reason":"practice"})").is_error);
    CHECK(rig.last()->argument == "1.25");
    CHECK(!rig.call("transport.varispeed", R"({"ratio":1,"reason":"reset"})").is_error);
    CHECK(rig.last()->argument == "1");
    CHECK(!rig.call("transport.record", R"({"reason":"take 2"})").is_error);
    CHECK(rig.last()->command == "transport.record");
    return 0;
}

// Refused, never clamped, and nothing reaches the engine.
int test_bad_arguments_are_refused() {
    Rig rig(true);
    CHECK(rig.begin());
    const std::size_t before = rig.fake.ran().size();
    const char* bad[][2] = {
        {"transport.locate", R"({"frame":-1,"reason":"x"})"},
        {"transport.locate", R"({"frame":1.5,"reason":"x"})"},
        {"transport.locate", R"({"frame":281474976710657,"reason":"x"})"},
        {"transport.locate", R"({"reason":"x"})"},
        {"transport.play", R"({"from":96000,"to":48000,"reason":"x"})"},
        {"transport.play", R"({"from":0,"reason":"x"})"},
        {"transport.punch_selection", R"({"reason":"x"})"},
        {"transport.varispeed", R"({"ratio":3,"reason":"x"})"},
        {"transport.varispeed", R"({"ratio":0.4999999,"reason":"x"})"},
        {"transport.varispeed", R"({"ratio":1.2345678,"reason":"x"})"},
        {"transport.record", R"({"argument":"take","reason":"x"})"},
    };
    for (const auto& b : bad) {
        const ssp::ToolResult r = rig.call(b[0], b[1]);
        if (!refused_with(r, ssp::kWordInvalidArguments))
            std::fprintf(stderr, "%s %s: not refused (%s)\n", b[0], b[1], r.word.c_str());
        CHECK(refused_with(r, ssp::kWordInvalidArguments));
    }
    CHECK(rig.fake.ran().size() == before);
    return 0;
}

// The recording hold: while a take is in flight every transport and record
// tool but stop is refused with kAgentRecording; stop runs and keeps it.
int test_recording_hold() {
    Rig rig(true);
    CHECK(rig.begin());
    rig.fake.set_recording(true);
    const char* held[][2] = {
        {"transport.locate", R"({"frame":0,"reason":"x"})"},
        {"transport.play", R"({"reason":"x"})"},
        {"transport.record", R"({"reason":"x"})"},
        {"transport.toggle_record", R"({"reason":"x"})"},
        {"transport.punch", R"({"reason":"x"})"},
        {"transport.record_ready", R"({"reason":"x"})"},
        {"transport.toggle_loop_record", R"({"reason":"x"})"},
        {"transport.punch_selection", R"({"from":0,"to":10,"reason":"x"})"},
        {"transport.return_to_zero", R"({"reason":"x"})"},
        {"transport.varispeed", R"({"ratio":1,"reason":"x"})"},
    };
    for (const auto& h : held) {
        const ssp::ToolResult r = rig.call(h[0], h[1]);
        if (!refused_with(r, api::kAgentRecording))
            std::fprintf(stderr, "%s while recording: %s\n", h[0], r.word.c_str());
        CHECK(refused_with(r, api::kAgentRecording));
    }
    CHECK(rig.fake.ran().empty());
    const ssp::ToolResult stop = rig.call("transport.stop", R"({"reason":"end of the take"})");
    CHECK(!stop.is_error);
    CHECK(rig.fake.ran().size() == 1 && rig.last()->command == "transport.stop");
    // The session is still open and nothing was rolled back or discarded.
    CHECK(rig.session.open());
    CHECK(rig.fake.state() != api::AgentState::RolledBack);
    rig.fake.set_recording(false);
    CHECK(!rig.call("transport.locate", R"({"frame":0,"reason":"back"})").is_error);
    return 0;
}

// A Careful job runs no transport, record or file command.
int test_careful_runs_no_transport() {
    Rig rig(false);
    CHECK(rig.begin());
    CHECK(rig.fake.profile() == api::AgentProfile::Careful);
    CHECK(refused_with(rig.call("transport.record", R"({"reason":"x"})"), api::kAgentPolicy));
    CHECK(refused_with(rig.call("transport.locate", R"({"frame":0,"reason":"x"})"),
                       api::kAgentPolicy));
    CHECK(rig.fake.ran().empty());
    return 0;
}

// An engine without agent.control is never asked to record.
int test_no_capability_no_record() {
    Rig rig(true);
    rig.link.capable = false;
    const int before = rig.link.requests;
    CHECK(refused_with(rig.call("transport.record", R"({"reason":"x"})"), ssp::kWordEngineTooOld));
    CHECK(refused_with(rig.call("transport.punch_selection", R"({"from":0,"to":9,"reason":"x"})"),
                       ssp::kWordEngineTooOld));
    CHECK(rig.link.requests == before && rig.fake.ran().empty());
    return 0;
}

// A transport tool the provider has no row for is refused, never run raw.
int test_unknown_rows_are_refused() {
    std::string argument, why;
    CHECK(!ssp::transport_argument("transport.record", testing::parse_or_null("{}"), argument,
                                   why));
    CHECK(!ssp::transport_argument("edit.cut", testing::parse_or_null("{}"), argument, why));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_surface();
    failed += test_arguments_reach_the_engine();
    failed += test_bad_arguments_are_refused();
    failed += test_recording_hold();
    failed += test_careful_runs_no_transport();
    failed += test_no_capability_no_record();
    failed += test_unknown_rows_are_refused();
    if (failed) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::puts("agent_write_transport: ok");
    return 0;
}
