// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0341's policy profiles: Careful is ADR-0338's tables unchanged; Full
// admits every operation outside kAgentNeverOps with no mix ranges and the
// larger budget; agent.command runs only in Full, never the appliance's
// commands, only Stop while recording, and a destructive one is held for the
// operator's approval in every mode and profile (owner, 2026-11-21). The fake agent session obeys the profile it was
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
    const char* play = "transport.play";
    CHECK(!check_agent_command(kCareful, autom, play, play, false, why) &&
          mentions(why, kAgentPolicy) && mentions(why, "full profile"));
    CHECK(check_agent_command(kFull, autom, play, play, false, why));
    for (const char* n : kAgentNeverCommands) {
        CHECK(sonora::find_command(n) != nullptr);
        CHECK(!check_agent_command(kFull, autom, n, n, false, why) &&
              mentions(why, kAgentPolicy) && mentions(why, n));
    }
    CHECK(sonora::find_command(kAgentStopCommand) != nullptr);
    // The recording hold: only Stop, which keeps the take.
    CHECK(!check_agent_command(kFull, autom, "transport.locate", "transport.locate", true, why) &&
          mentions(why, kAgentRecording));
    CHECK(!check_agent_command(kFull, autom, "session.save", "app.save", true, why) &&
          mentions(why, kAgentRecording));
    CHECK(check_agent_command(kFull, autom, kAgentStopCommand, kAgentStopCommand, true, why));
    CHECK(!check_agent_command(kCareful, autom, kAgentStopCommand, kAgentStopCommand, true, why));
    // Destructive: held for the operator in Auto as in Review.
    CHECK(!check_agent_command(kFull, autom, "app.save_as", "app.save_as", false, why) &&
          mentions(why, kAgentDestructive) && mentions(why, "app.save_as"));
    for (const char* d : kAgentDestructiveCommands) {
        CHECK(!check_agent_command(kFull, autom, d, d, false, why) &&
              mentions(why, kAgentDestructive));
    }
    CHECK(!check_agent_command(kFull, review, "app.save_as", "app.save_as", false, why) &&
          mentions(why, kAgentDestructive) && mentions(why, "app.save_as"));
    CHECK(check_agent_command(kFull, review, play, play, false, why));
}

// Destructiveness is the command id's, never the tool's claim, and a tool
// runs only the command it is mapped to.
void commands_cannot_launder() {
    std::string why;
    const AgentMode review = AgentMode::Review;
    for (const char* d : kAgentDestructiveCommands) {
        CHECK(sonora::find_command(d) != nullptr);
        CHECK(agent_command_destructive(d));
    }
    CHECK(!agent_command_destructive("transport.locate"));
    CHECK(agent_command_destructive("edit.strip_silence"));
    // Each writes a new file (EEXIST-refusing open) and keeps the old one:
    // sample_edit.cpp and consolidate.cpp; clip.gain_render is Consolidate.
    for (const char* kept : {"clip.gain_render", "edit.consolidate", "session.consolidate",
                             "sample.edit", "sample.repair",
                             "sample.draw", "sample.silence", "sample.reverse", "sample.invert",
                             "sample.gain", "sample.normalize", "sample.fade_in",
                             "sample.fade_out"}) {
        CHECK(sonora::find_command(kept) != nullptr);
        CHECK(!agent_command_destructive(kept));
    }
    for (const AgentCommandTool& t : kAgentCommandTools) {
        CHECK(sonora::find_command(t.command) != nullptr);
        CHECK(agent_command_mapped(t.tool, t.command));
    }
    // A harmless tool carrying a destructive id: not mapped, refused.
    CHECK(!check_agent_command(kFull, AgentMode::Auto, "transport.locate", "track.delete", false,
                               why) &&
          mentions(why, kAgentPolicy) && mentions(why, "does not run"));
    CHECK(!check_agent_command(kFull, review, "transport.locate", "track.delete", false, why));
    // A mapped composite tool whose command is destructive still waits in
    // Review: the hint is the id's.
    CHECK(!check_agent_command(kFull, review, "session.save_as", "app.save_as", false, why) &&
          mentions(why, kAgentDestructive));
    CHECK(!check_agent_command(kFull, review, "bounce.mix", "mix.bounce", false, why) &&
          mentions(why, kAgentDestructive));
    CHECK(check_agent_command(kFull, review, "session.save", "app.save", false, why));
    CHECK(!check_agent_command(kFull, AgentMode::Auto, "session.save", "app.save_as", false,
                               why) &&
          mentions(why, "does not run"));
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
                  {"app.save_as", "saved"}, {"track.delete", "deleted"}};
    c.full_allowed = true;   // the panel's token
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
    bool run(const char* command, std::string& text) { return run_as(command, command, text); }
    // ADR-0348: a CommandTarget::Track id (track.delete) names the track
    // it acts on; without one the policy refuses it before the hold.
    bool run_on(const char* command, int32_t target, std::string& text) {
        return run_as(command, command, text, target);
    }
    bool run_as(const char* tool, const char* command, std::string& text, int32_t target = -1) {
        AgentCommand c{session, tool, command, "", "because"};
        c.target = target;
        return fake.command(agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
    }
    bool commit(std::string& text) {
        AgentCommit c{session, base, "done"};
        return fake.command(agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
    }
    bool operator_says(const char* command, std::string& text) {
        return fake.operator_command(agent_request(command, encode_agent_session(session)), text);
    }
};

model::AddTrack new_track(const model::History& live) {
    model::AddTrack t;
    t.track = live.current().next_id;
    t.playlist = t.track + 1;
    t.name = "Agent Track";
    t.playlist_name = "Agent Track.01";
    t.mix.input = {0};   // a mono track needs one capture channel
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
    // A destructive command is held even in Full + Auto; reject discards it.
    CHECK(!full.run("app.save_as", text) && mentions(text, kAgentDestructive));
    CHECK(fake.state() == AgentState::AwaitingReview && fake.ran().size() == 1);
    CHECK(full.operator_says(kCommandAgentReject, text));
    CHECK(fake.state() == AgentState::Running && fake.ran().size() == 1);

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
    CHECK(fake.state() == AgentState::AwaitingReview);
    CHECK(job.operator_says(kCommandAgentReject, text) && fake.state() == AgentState::Running);
    CHECK(job.run("transport.play", text));
    // A destructive id under a harmless tool is refused, never run or held.
    CHECK(!job.run_as("transport.play", "track.delete", text) && mentions(text, kAgentPolicy));
    CHECK(fake.state() == AgentState::Running);
    CHECK(!job.run_as("session.save_as", "app.save_as", text) &&
          mentions(text, kAgentDestructive));
    CHECK(job.operator_says(kCommandAgentReject, text));
    CHECK(fake.ran().size() == 1);
}

// Owner, 2026-11-21: Full + Auto holds every destructive command for the
// operator. Approve runs it exactly once; the agent cannot approve it; the
// job goes on running non-destructive commands at once afterwards.
void auto_holds_destructive_until_approved() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text, why;
    CHECK(job.begin(kFull, AgentMode::Auto, text));
    CHECK(job.run("transport.play", text) && fake.ran().size() == 1);
    CHECK(!job.run_on("track.delete", 0, text) && mentions(text, kAgentDestructive) &&
          mentions(text, "track.delete"));
    CHECK(fake.state() == AgentState::AwaitingReview);
    AgentAudit held;
    CHECK(agent_audit_from_event(fake.events()[fake.events().size() - 2], held, why) &&
          held.verdict == AgentVerdict::Staged && held.op == "track.delete");
    CHECK(fake.ran().size() == 1);
    // Nothing else runs while it waits, and the agent cannot approve it.
    CHECK(!job.run("transport.stop", text) && text == kAgentAwaitingReview);
    CHECK(!job.run("app.save_as", text) && text == kAgentAwaitingReview);
    CHECK(!job.commit(text) && text == kAgentAwaitingReview);
    CHECK(!job.fake.command(agent_request(kCommandAgentApprove, encode_agent_session(job.session)),
                            text) &&
          text == kAgentOperatorOnly);
    CHECK(fake.ran().size() == 1);
    CHECK(job.operator_says(kCommandAgentApprove, text));
    AgentCommandReply r;
    CHECK(decode_agent_command_reply(text, r, why) && r.message == "deleted");
    CHECK(fake.ran().size() == 2 && fake.ran()[1].command == "track.delete");
    AgentAudit ran;
    CHECK(agent_audit_from_event(fake.events()[fake.events().size() - 2], ran, why) &&
          ran.verdict == AgentVerdict::Ran && ran.op == "track.delete");
    CHECK(fake.state() == AgentState::Running);
    CHECK(!job.operator_says(kCommandAgentApprove, text) && mentions(text, kAgentNoSession));
    CHECK(fake.ran().size() == 2);
    CHECK(job.run("transport.stop", text) && fake.ran().size() == 3);
    CHECK(job.commit(text) && fake.state() == AgentState::Done);
}

// Approval is checked again: a take that started while the command waited
// keeps it held, and a document that changed under it makes it stale.
void approval_rechecks_the_hold() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text, why;
    CHECK(job.begin(kFull, AgentMode::Auto, text));
    CHECK(!job.run_on("track.delete", 0, text) && mentions(text, kAgentDestructive));
    fake.set_recording(true);
    CHECK(!job.operator_says(kCommandAgentApprove, text) && mentions(text, kAgentRecording));
    AgentAudit refused;
    CHECK(agent_audit_from_event(fake.events().back(), refused, why) &&
          refused.verdict == AgentVerdict::Refused && refused.tool == "agent.approve");
    CHECK(fake.state() == AgentState::AwaitingReview && fake.ran().empty());
    fake.set_recording(false);
    CHECK(job.operator_says(kCommandAgentApprove, text));
    CHECK(fake.ran().size() == 1 && fake.ran()[0].command == "track.delete");
    CHECK(!job.operator_says(kCommandAgentApprove, text) && fake.ran().size() == 1);

    // Stale: the operator edits while it waits; approve refuses and drops it.
    CHECK(!job.run("app.save_as", text) && mentions(text, kAgentDestructive));
    std::string error;
    CHECK(live.apply(model::Operation(new_track(live)), error));
    CHECK(!job.operator_says(kCommandAgentApprove, text) && mentions(text, kAgentStale));
    CHECK(fake.state() == AgentState::Running && fake.ran().size() == 1);
    CHECK(!job.operator_says(kCommandAgentApprove, text) && mentions(text, kAgentNoSession));
    CHECK(fake.ran().size() == 1);
}

// A default configuration grants no Full: the token's grant is never assumed.
void default_config_refuses_full() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession::Config c;
    c.token = kToken;
    CHECK(!c.full_allowed);
    FakeAgentSession fake(live, c);
    Job job{fake};
    std::string text;
    CHECK(!job.begin(kFull, AgentMode::Auto, text) && mentions(text, kAgentPolicy) &&
          mentions(text, "careful profile"));
    CHECK(fake.state() == AgentState::Idle);
    CHECK(job.begin(kCareful, AgentMode::Auto, text) && fake.profile() == kCareful);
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
    commands_cannot_launder();
    default_config_refuses_full();
    fake_follows_the_profile();
    review_queues_destructive_commands();
    auto_holds_destructive_until_approved();
    approval_rechecks_the_hold();
    token_may_withhold_full();
    if (failures != 0) return 1;
    std::puts("api_agent_policy_profile: ok");
    return 0;
}
