// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0341's policy profiles: Careful is ADR-0338's tables unchanged; Full
// admits every operation outside kAgentNeverOps with no mix ranges and the
// larger budget; agent.command runs only in Full, never the appliance's
// commands, only Stop while recording, and a destructive one waits for the
// operator in Review. The fake agent session obeys the profile it was
// begun with, and its commit is held while recording in both profiles.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/command.h"
#include "sonora/model/history.h"
#include "sonora/model/op_codec.h"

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
constexpr AgentProfile kCareful = AgentProfile::Careful;
constexpr AgentProfile kFull = AgentProfile::Full;

bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

bool never(const std::string& op) {
    for (const char* n : kAgentNeverOps) {
        if (op == n) return true;
    }
    return false;
}

void careful_is_adr_0338() {
    std::string why;
    for (const AgentOpRule& r : kAgentAllowedOps) CHECK(check_agent_op(kCareful, r.op, r.tool, why));
    for (const char* f : kAgentForbiddenOps) {
        CHECK(!check_agent_op(kCareful, f, "strip.set", why) && mentions(why, kAgentPolicy) &&
              mentions(why, f));
    }
    CHECK(!check_agent_op(kCareful, "Teleport", "strip.set", why) && mentions(why, "allow-list"));
    CHECK(agent_budget(kCareful) == AgentBudget{});
    const AgentBudget b = agent_budget(kCareful);
    CHECK(b.ops == 256 && b.calls == 200 && b.renders == 30 && b.seconds == 1200 &&
          b.calls_per_second == 20);
    for (const AgentRange& r : kAgentRanges) {
        CHECK(check_agent_value(kCareful, r.limit, r.min, why));
        CHECK(check_agent_value(kCareful, r.limit, r.max, why));
        CHECK(!check_agent_value(kCareful, r.limit, r.max + 1.0, why) && mentions(why, r.name));
        CHECK(!check_agent_value(kCareful, r.limit, r.min - 1.0, why));
    }
    AgentUsage u;
    CHECK(!check_agent_budget(kCareful, u, 257, false, why) && mentions(why, "256"));
}

void full_admits_all_but_never() {
    std::string why;
    // Every op Careful forbids, except the never list, is open in Full,
    // whatever tool stages it: the model validates it at apply.
    for (const char* f : kAgentForbiddenOps) {
        const bool ok = check_agent_op(kFull, f, "track.new", why);
        CHECK(ok == !never(f));
    }
    for (const AgentOpRule& r : kAgentAllowedOps) CHECK(check_agent_op(kFull, r.op, "x", why));
    for (const char* n : kAgentNeverOps) {
        CHECK(!check_agent_op(kFull, n, "track.new", why) && mentions(why, kAgentPolicy) &&
              mentions(why, n) && mentions(why, "any profile"));
        CHECK(!check_agent_op(kCareful, n, "strip.set", why) && mentions(why, n));
    }
    for (const char* n : {"AddMidiSource", "Compound", "RecordTake", "AddSource"}) {
        CHECK(never(n));
    }
    // No mix ranges in Full, but never a non-finite value.
    CHECK(check_agent_value(kFull, AgentLimit::TrackFader, 12.0, why));
    CHECK(check_agent_value(kFull, AgentLimit::FaderChange, 40.0, why));
    CHECK(check_agent_value(kFull, AgentLimit::MasterFader, 3.0, why));
    CHECK(!check_agent_value(kFull, AgentLimit::TrackFader, NAN, why) &&
          mentions(why, "non-finite"));
    CHECK(!check_agent_value(kFull, AgentLimit::SendLevel, INFINITY, why));

    const AgentBudget b = agent_budget(kFull);
    CHECK(b.ops == 4096 && b.calls == 5000 && b.renders == 200 && b.seconds == 14400 &&
          b.calls_per_second == 20);
    AgentUsage u;
    CHECK(check_agent_budget(kFull, u, 4096, false, why));
    CHECK(!check_agent_budget(kFull, u, 4097, false, why) && mentions(why, kAgentBudget) &&
          mentions(why, "4096 staged operations"));
}

void commands_by_profile() {
    std::string why;
    const AgentMode autom = AgentMode::Auto;
    const AgentMode review = AgentMode::Review;
    CHECK(!check_agent_command(kCareful, autom, "transport.play", false, false, why) &&
          mentions(why, kAgentPolicy) && mentions(why, "full profile"));
    CHECK(check_agent_command(kFull, autom, "transport.play", false, false, why));
    for (const char* n : kAgentNeverCommands) {
        CHECK(sonora::find_command(n) != nullptr);
        CHECK(!check_agent_command(kFull, autom, n, false, false, why) &&
              mentions(why, kAgentPolicy) && mentions(why, n));
    }
    CHECK(sonora::find_command(kAgentStopCommand) != nullptr);
    // The recording hold: only Stop, which keeps the take.
    CHECK(!check_agent_command(kFull, autom, "transport.locate", false, true, why) &&
          mentions(why, kAgentRecording));
    CHECK(!check_agent_command(kFull, autom, "app.save", false, true, why) &&
          mentions(why, kAgentRecording));
    CHECK(check_agent_command(kFull, autom, kAgentStopCommand, false, true, why));
    CHECK(!check_agent_command(kCareful, autom, kAgentStopCommand, false, true, why));
    // Destructive: runs in Auto, waits for the operator in Review.
    CHECK(check_agent_command(kFull, autom, "app.save_as", true, false, why));
    CHECK(!check_agent_command(kFull, review, "app.save_as", true, false, why) &&
          mentions(why, kAgentDestructive) && mentions(why, "app.save_as"));
    CHECK(check_agent_command(kFull, review, "transport.play", false, false, why));
}

std::string bytes(const model::Operation& op) {
    std::string out, error;
    if (!model::encode_operation(op, out, error)) std::fprintf(stderr, "encode: %s\n", error.c_str());
    return out;
}

FakeAgentSession::Config config() {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.commands = {{"transport.play", "playing"}, {"transport.stop", "stopped"},
                  {"app.save_as", "saved"}};
    c.destructive = {"app.save_as"};
    return c;
}

struct Job {
    FakeAgentSession& fake;
    std::string session;
    uint64_t base = 0;

    bool begin(AgentProfile profile, AgentMode mode, std::string& text) {
        AgentBegin b{kToken, "do everything", mode, AgentJob::General};
        b.profile = profile;
        if (!fake.command(agent_request(kCommandAgentBegin, encode_agent_begin(b)), text)) {
            return false;
        }
        AgentBeginReply r;
        std::string why;
        decode_agent_begin_reply(text, r, why);
        session = r.session;
        base = r.base_revision;
        return true;
    }
    bool apply(const char* tool, const model::Operation& op, std::string& text) {
        AgentApply a{session, tool, "because", {bytes(op)}};
        return fake.command(agent_request(kCommandAgentApply, encode_agent_apply(a)), text);
    }
    bool run(const char* command, std::string& text) {
        AgentCommand c{session, command, command, "", "because"};
        return fake.command(agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
    }
    bool commit(std::string& text) {
        AgentCommit c{session, base, "done"};
        return fake.command(agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
    }
};

model::AddTrack new_track(const model::History& live) {
    model::AddTrack t;
    t.track = live.current().next_id;
    t.playlist = t.track + 1;
    t.name = "Agent Track";
    t.playlist_name = "Agent Track.01";
    return t;
}

void fake_follows_the_profile() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    std::string text;
    Job careful{fake};
    CHECK(careful.begin(kCareful, AgentMode::Auto, text));
    AgentBeginReply r;
    std::string why;
    CHECK(decode_agent_begin_reply(text, r, why) && r.budget == agent_budget(kCareful));
    CHECK(fake.profile() == kCareful);
    CHECK(!careful.apply("track.new", model::Operation(new_track(live)), text) &&
          mentions(text, kAgentPolicy));
    CHECK(!careful.run("transport.play", text) && mentions(text, kAgentPolicy));
    CHECK(fake.ran().empty() && fake.staged_count() == 0);
    CHECK(careful.commit(text));

    Job full{fake};
    CHECK(full.begin(kFull, AgentMode::Auto, text));
    CHECK(decode_agent_begin_reply(text, r, why) && r.budget == agent_budget(kFull));
    CHECK(full.apply("track.new", model::Operation(new_track(live)), text));
    CHECK(fake.staged_count() == 1);
    CHECK(full.run("transport.play", text));
    AgentCommandReply cr;
    CHECK(decode_agent_command_reply(text, cr, why) && cr.message == "playing" && cr.seq > 0);
    CHECK(fake.ran().size() == 1 && fake.ran()[0].command == "transport.play");
    AgentAudit last;
    CHECK(agent_audit_from_event(fake.events().back(), last, why) &&
          last.verdict == AgentVerdict::Ran && last.op == "transport.play");
    CHECK(!full.run("app.quit", text) && mentions(text, "any profile"));
    CHECK(!full.run("transport.rewind", text) && mentions(text, "unknown command"));
    CHECK(full.run("app.save_as", text));

    // The recording hold in Full: only Stop runs, and the commit waits.
    fake.set_recording(true);
    CHECK(!full.run("transport.play", text) && mentions(text, kAgentRecording));
    const uint64_t before = live.current().revision;
    CHECK(full.commit(text));
    AgentCommitReply commit;
    CHECK(decode_agent_commit_reply(text, commit, why) && commit.held);
    CHECK(live.current().revision == before);
    fake.set_recording(false);
    CHECK(live.current().revision != before && fake.state() == AgentState::Done);
}

void review_queues_destructive_commands() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(kFull, AgentMode::Review, text));
    CHECK(!job.run("app.save_as", text) && mentions(text, kAgentDestructive));
    CHECK(job.run("transport.play", text));
    CHECK(fake.ran().size() == 1);
}

void token_may_withhold_full() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession::Config c = config();
    c.full_allowed = false;
    FakeAgentSession fake(live, c);
    Job job{fake};
    std::string text;
    CHECK(!job.begin(kFull, AgentMode::Auto, text) && mentions(text, "careful profile"));
    CHECK(job.begin(kCareful, AgentMode::Auto, text));
}

}  // namespace

int main() {
    careful_is_adr_0338();
    full_admits_all_but_never();
    commands_by_profile();
    fake_follows_the_profile();
    review_queues_destructive_commands();
    token_may_withhold_full();
    if (failures != 0) return 1;
    std::puts("api_agent_policy_profile: ok");
    return 0;
}
