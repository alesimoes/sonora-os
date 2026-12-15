// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 §2-§4: source.import_file's argument round-trips and refuses a
// relative path; the command the engine stages (an import) is never held, a bounce or save-as writing over nothing runs at once,
// one writing over a file waits for the operator, and the agent's own
// client cannot approve it. The fake answers as the engine does.
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_import_file.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora;
using namespace sonora::api;
using sonora::api::testing::FakeAgentSession;

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";

bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

void argument_round_trips() {
    AgentImportFile a{"/home/me/Takes/kick in.wav", 12, 48000, "Kick\tIn"};
    AgentImportFile b;
    std::string why;
    CHECK(decode_agent_import_file(encode_agent_import_file(a), b, why) && b == a);
    // Only the path: a new track at frame 0, named after the file.
    AgentImportFile bare{"/a/loop.wav", 0, 0, ""};
    CHECK(encode_agent_import_file(bare) == "path\t/a/loop.wav");
    CHECK(decode_agent_import_file("/a/loop.wav", b, why) && b == bare);
    CHECK(!decode_agent_import_file("loop.wav", b, why) && mentions(why, "absolute"));
    CHECK(!decode_agent_import_file("path\tloop.wav", b, why) && mentions(why, "absolute"));
    CHECK(!decode_agent_import_file("path\t/a.wav\nat\tsoon", b, why) && mentions(why, "number"));
    CHECK(!decode_agent_import_file("path\t/a.wav\nfrom\tx", b, why) && mentions(why, "unknown"));
    CHECK(!decode_agent_import_file("path\t/a.wav\npath\t/b.wav", b, why));
    CHECK(kAgentImportMaxBytes == 4294967296ull);
}

void held_rule() {
    CHECK(agent_command_mapped("source.import_file", "session.import_audio"));
    CHECK(agent_command_staged("source.import_file", "session.import_audio"));
    CHECK(!agent_command_staged("session.import", "session.import_audio"));
    CHECK(!agent_command_held("source.import_file", "session.import_audio", false));
    CHECK(agent_command_held("session.import", "session.import_audio", false));
    CHECK(!agent_command_held("track.delete", "track.delete", false));   // E2 stages it
    CHECK(agent_command_held("edit.strip_silence", "edit.strip_silence", false));   // not staged
    CHECK(!agent_command_held("mix.bounce", "mix.bounce", false));
    CHECK(agent_command_held("mix.bounce", "mix.bounce", true));
    CHECK(agent_command_held("session.trash.purge", "session.trash.purge", false));
    // Staged since plan slice E2: undo takes it back, so it is not held.
    CHECK(!agent_command_held("edit.clear", "edit.clear", false));
    CHECK(!agent_command_held("transport.play", "transport.play", true));
}

struct Job {
    FakeAgentSession& fake;
    std::string session;

    bool begin() {
        std::string text;
        AgentBegin b{kToken, "mix", AgentMode::Auto, AgentJob::General, AgentProfile::Full};
        if (!fake.command(agent_request(kCommandAgentBegin, encode_agent_begin(b)), text)) return false;
        AgentBeginReply r;
        std::string why;
        decode_agent_begin_reply(text, r, why);
        session = r.session;
        return true;
    }
    bool run(const char* tool, const char* command, const std::string& arg, std::string& text) {
        AgentCommand c{session, tool, command, arg, "because"};
        return fake.command(agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
    }
};

FakeAgentSession::Config config() {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.commands = {{"mix.bounce", "bounced"},
                  {"app.save_as", "saved"},
                  {"session.import_audio", "staged"},
                  {"edit.clear", "cleared"}};
    return c;
}

void fake_runs_what_writes_over_nothing() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession::Config c = config();
    c.fresh = {"mix.bounce", "app.save_as"};
    FakeAgentSession fake(live, c);
    Job job{fake};
    std::string text;
    CHECK(job.begin());
    CHECK(job.run("bounce.mix", "mix.bounce", "", text));
    CHECK(job.run("session.save_as", "app.save_as", "/s/New.sonora", text));
    const std::string arg = encode_agent_import_file({"/a/loop.wav", 0, 0, ""});
    CHECK(job.run("source.import_file", "session.import_audio", arg, text));
    CHECK(fake.state() == AgentState::Running && fake.ran().size() == 3);
    // The older tool stays held: it applies outside the job's undo step.
    CHECK(!job.run("session.import", "session.import_audio", "/a/loop.wav", text) &&
          mentions(text, kAgentDestructive));
}

void fake_holds_an_overwrite_for_the_operator() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());   // the bounce's file is not said to be new
    Job job{fake};
    std::string text;
    CHECK(job.begin());
    CHECK(!job.run("bounce.mix", "mix.bounce", "", text) && mentions(text, kAgentDestructive));
    CHECK(fake.state() == AgentState::AwaitingReview && fake.ran().empty());
    // The agent's client never approves its own held act.
    CHECK(!fake.command(agent_request(kCommandAgentApprove, encode_agent_session(job.session)), text) &&
          text == kAgentOperatorOnly);
    CHECK(fake.ran().empty());
    CHECK(fake.operator_command(agent_request(kCommandAgentApprove, encode_agent_session(job.session)),
                                text));
    CHECK(fake.ran().size() == 1 && fake.ran()[0].command == "mix.bounce");
}

}  // namespace

int main() {
    argument_round_trips();
    held_rule();
    fake_runs_what_writes_over_nothing();
    fake_holds_an_overwrite_for_the_operator();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
