// SPDX-License-Identifier: GPL-3.0-or-later
// The agent session's fake (ADR-0337, ADR-0338): staged writes leave the
// live session alone; forbidden operations and out-of-range values are
// refused with nothing staged; a Mix job cannot commit unmeasured; a commit
// is one undo step labelled "Mix agent applied N changes"; an operator edit
// is rebased once or refused kAgentStale; recording holds the commit.
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/fake_agent_session.h"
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

bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

std::string bytes(const model::Operation& op) {
    std::string out, error;
    if (!model::encode_operation(op, out, error)) std::fprintf(stderr, "encode: %s\n", error.c_str());
    return out;
}

// An operator session: one audio track, "Kick".
model::History operator_session(model::Id& kick) {
    model::History h(model::new_session(model::SessionSettings{}));
    model::Id next = h.current().next_id;
    model::AddTrack add;
    add.track = next++;
    add.playlist = next++;
    add.name = "Kick";
    add.playlist_name = "Kick.01";
    add.mix.input = {0};
    std::string error;
    if (!h.apply(model::Operation(add), error)) std::fprintf(stderr, "setup: %s\n", error.c_str());
    kick = add.track;
    return h;
}

FakeAgentSession::Config config() {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.measure = {-13.1, -1.2, 8.0};
    return c;
}

struct Job {
    FakeAgentSession& fake;
    std::string session;
    uint64_t base = 0;
    AgentMode mode = AgentMode::Auto;

    bool begin(AgentJob job, std::string& text) {
        AgentBegin b{kToken, "mix this session", mode, job};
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
    bool simple(const char* command, std::string& text) {
        return fake.command(agent_request(command, encode_agent_session(session)), text);
    }
    bool commit(std::string& text) {
        AgentCommit c{session, base, "done"};
        return fake.command(agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
    }
    bool operator_says(const char* command, std::string& text) {
        return fake.operator_command(agent_request(command, encode_agent_session(session)), text);
    }
};

model::AddBus verb_bus(model::Id id) {
    model::AddBus bus;
    bus.bus = id;
    bus.name = "Drum Verb";
    bus.mix.gain_db = -6.0f;
    return bus;
}

void token_and_one_session() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession fake(live, config());
    std::string text;
    AgentBegin b{"wrong-token-wrong-token-wrong-token", "x", AgentMode::Auto, AgentJob::General};
    CHECK(!fake.command(agent_request(kCommandAgentBegin, encode_agent_begin(b)), text) &&
          text == kAgentToken);
    Job job{fake};
    CHECK(job.begin(AgentJob::General, text));
    Job second{fake};
    CHECK(!second.begin(AgentJob::General, text) && text == kAgentBusy);
    CHECK(job.simple(kCommandAgentRollback, text));
    CHECK(fake.state() == AgentState::RolledBack);
    CHECK(!job.simple(kCommandAgentDiff, text) && text == kAgentNoSession);
}

void policy_refusals_stage_nothing() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(AgentJob::General, text));
    const model::Id next = live.current().next_id;
    const uint64_t revision = live.current().revision;

    model::RemoveTrack remove;
    remove.track = kick;
    CHECK(!job.apply("strip.set", model::Operation(remove), text) && mentions(text, kAgentPolicy));
    model::AddTrack track;
    track.track = next;
    track.playlist = next + 1;
    track.name = "Agent Track";
    track.playlist_name = "Agent Track.01";
    track.mix.input = {0};
    CHECK(!job.apply("bus.add", model::Operation(track), text) && mentions(text, "AddTrack"));

    model::SetMix loud;
    loud.mix = live.current().mix.find(kick) != nullptr ? *live.current().mix.find(kick)
                                                        : model::TrackMix{};
    loud.mix.track = kick;
    loud.mix.gain_db = 9.0f;
    CHECK(!job.apply("strip.set", model::Operation(loud), text) && mentions(text, "-60..6 dB"));
    loud.mix.gain_db = -20.0f;   // in range, but 20 dB from where the operator left it
    CHECK(!job.apply("strip.set", model::Operation(loud), text) && mentions(text, "fader_change"));

    model::RemoveBus operator_bus;
    operator_bus.bus = 999;
    CHECK(!job.apply("bus.remove", model::Operation(operator_bus), text) &&
          mentions(text, "only on what this agent session added"));
    CHECK(fake.staged_count() == 0);

    // The owner creates no bus: the agent's own aux and its send are staged.
    CHECK(job.apply("aux.add", model::Operation(verb_bus(next)), text));
    model::AddSend send;
    send.strip = kick;
    send.send = next + 1;
    send.bus = next;
    send.mix.level_db = 3.0f;
    CHECK(!job.apply("send.add", model::Operation(send), text) && mentions(text, "-60..0 dB"));
    send.mix.level_db = -12.0f;
    CHECK(job.apply("send.add", model::Operation(send), text));
    CHECK(fake.staged_count() == 2);
    CHECK(live.current().revision == revision && live.undo_depth() == 1);
    // And it may remove what it added.
    model::RemoveSend unsend;
    unsend.send = next + 1;
    CHECK(job.apply("send.remove", model::Operation(unsend), text));
}

void mix_job_measures_then_commits_one_step() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    const model::Snapshot before = live.current();
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(AgentJob::Mix, text));
    const model::Id next = live.current().next_id;
    CHECK(job.apply("bus.add", model::Operation(verb_bus(next)), text));
    CHECK(!job.commit(text) && mentions(text, kAgentUnmeasured));
    CHECK(job.simple(kCommandAgentMeasure, text));
    AgentMeasure m;
    std::string why;
    CHECK(decode_agent_measure(text, m, why) && m.integrated_lufs == -13.1);
    CHECK(job.simple(kCommandAgentDiff, text) && mentions(text, "diff\t"));
    CHECK(job.simple(kCommandAgentRead, text) && mentions(text, "Drum Verb"));
    CHECK(live.undo_depth() == 1);
    CHECK(job.commit(text));
    AgentCommitReply r;
    CHECK(decode_agent_commit_reply(text, r, why) && !r.held && r.changes == 1 &&
          r.label == "Mix agent applied 1 change");
    CHECK(live.undo_depth() == 2 && live.undo_label() == "Mix agent applied 1 change");
    CHECK(fake.state() == AgentState::Done);
    CHECK(live.undo());
    CHECK(model::same_document(live.current(), before));

    bool committed = false, audited = false;
    for (const EngineEvent& e : fake.events()) {
        AgentAudit a;
        if (e.kind == EventKind::AgentAudit && agent_audit_from_event(e, a, why)) {
            audited = audited || (a.verdict == AgentVerdict::Staged && a.tool == "bus.add");
            committed = committed || a.verdict == AgentVerdict::Committed;
        }
    }
    CHECK(audited && committed);
}

void operator_edit_rebases_or_is_stale() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(AgentJob::General, text));
    const model::Id next = live.current().next_id;
    CHECK(job.apply("bus.add", model::Operation(verb_bus(next)), text));
    // The operator takes the id the staged bus holds: the rebase fails.
    std::string error;
    model::AddBus mine = verb_bus(next);
    mine.name = "Operator Bus";
    CHECK(live.apply(model::Operation(mine), error));
    CHECK(!job.commit(text) && mentions(text, kAgentStale));
    CHECK(fake.state() == AgentState::Stale);
    CHECK(job.simple(kCommandAgentRollback, text));

    // A commit naming another base revision is stale too.
    Job again{fake};
    CHECK(again.begin(AgentJob::General, text));
    again.base += 1;
    CHECK(!again.commit(text) && text == kAgentStale);
    CHECK(again.simple(kCommandAgentRollback, text));

    // An edit that does not touch the staged ids is rebased once.
    Job third{fake};
    CHECK(third.begin(AgentJob::General, text));
    const model::Id free_id = live.current().next_id + 10;
    CHECK(third.apply("bus.add", model::Operation(verb_bus(free_id)), text));
    model::SetTrackName rename;
    rename.track = kick;
    rename.name = "Kick In";
    CHECK(live.apply(model::Operation(rename), error));
    CHECK(third.commit(text) && fake.state() == AgentState::Done);
}

void recording_holds() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    fake.set_recording(true);
    CHECK(!job.begin(AgentJob::General, text) && text == kAgentRecording);
    fake.set_recording(false);
    CHECK(job.begin(AgentJob::General, text));
    CHECK(job.apply("bus.add", model::Operation(verb_bus(live.current().next_id)), text));
    fake.set_recording(true);
    const std::size_t depth = live.undo_depth();
    CHECK(job.commit(text));
    AgentCommitReply r;
    std::string why;
    CHECK(decode_agent_commit_reply(text, r, why) && r.held);
    CHECK(fake.state() == AgentState::HeldRecording && live.undo_depth() == depth);
    fake.set_recording(false);
    CHECK(fake.state() == AgentState::Done && live.undo_depth() == depth + 1);
}

void budget_refuses_past_the_job() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession::Config c = config();
    c.budget.calls = 1;
    FakeAgentSession fake(live, c);
    Job job{fake};
    std::string text;
    CHECK(job.begin(AgentJob::General, text));
    CHECK(job.apply("bus.add", model::Operation(verb_bus(live.current().next_id)), text));
    CHECK(!job.apply("bus.add", model::Operation(verb_bus(live.current().next_id + 1)), text) &&
          mentions(text, kAgentBudget));
}

// ADR-0338 §9: a Review job's commit applies nothing until the operator
// approves; the agent can neither approve itself nor keep staging.
void review_commit_waits_for_approve() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession fake(live, config());
    Job job{fake};
    job.mode = AgentMode::Review;
    std::string text;
    CHECK(job.begin(AgentJob::General, text));
    CHECK(job.apply("bus.add", model::Operation(verb_bus(live.current().next_id)), text));
    const std::size_t depth = live.undo_depth();
    const uint64_t revision = live.current().revision;
    CHECK(job.commit(text));
    AgentCommitReply r;
    std::string why;
    CHECK(decode_agent_commit_reply(text, r, why) && r.review && !r.held && r.revision == 0 &&
          r.changes == 1);
    CHECK(fake.state() == AgentState::AwaitingReview);
    CHECK(live.undo_depth() == depth && live.current().revision == revision);
    CHECK(!job.simple(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
    CHECK(!job.apply("bus.add", model::Operation(verb_bus(live.current().next_id + 1)), text) &&
          text == kAgentAwaitingReview);
    CHECK(!job.commit(text) && text == kAgentAwaitingReview);
    CHECK(job.simple(kCommandAgentDiff, text) && mentions(text, "diff\t"));
    CHECK(live.undo_depth() == depth);
    CHECK(job.operator_says(kCommandAgentApprove, text));
    CHECK(decode_agent_commit_reply(text, r, why) && !r.review && r.changes == 1 &&
          r.revision == live.current().revision);
    CHECK(live.undo_depth() == depth + 1 && live.undo_label() == "Mix agent applied 1 change");
    CHECK(fake.state() == AgentState::Done);
    CHECK(!job.operator_says(kCommandAgentApprove, text) && mentions(text, kAgentNoSession));
}

void review_reject_leaves_the_document() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    const model::Snapshot before = live.current();
    FakeAgentSession fake(live, config());
    Job job{fake};
    job.mode = AgentMode::Review;
    std::string text;
    CHECK(!job.operator_says(kCommandAgentReject, text));
    CHECK(job.begin(AgentJob::General, text));
    CHECK(!job.operator_says(kCommandAgentReject, text) && mentions(text, "nothing awaits"));
    CHECK(job.apply("bus.add", model::Operation(verb_bus(live.current().next_id)), text));
    CHECK(job.commit(text) && fake.state() == AgentState::AwaitingReview);
    CHECK(!job.simple(kCommandAgentReject, text) && text == kAgentOperatorOnly);
    CHECK(job.operator_says(kCommandAgentReject, text));
    CHECK(fake.state() == AgentState::RolledBack);
    CHECK(live.undo_depth() == 1 && model::same_document(live.current(), before));
    CHECK(!job.simple(kCommandAgentDiff, text) && text == kAgentNoSession);
    // The next job in Auto mode commits at once again.
    Job next{fake};
    CHECK(next.begin(AgentJob::General, text));
    CHECK(next.apply("bus.add", model::Operation(verb_bus(live.current().next_id)), text));
    CHECK(next.commit(text) && fake.state() == AgentState::Done && live.undo_depth() == 2);
}

// Owner, 2026-11-21: a held destructive command and a Review job's commit
// share the operator's approve/reject but never each other's item: rejecting
// the command leaves the job running, and the job's commit still waits.
void held_command_is_not_the_commit() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeAgentSession::Config c = config();
    c.full_allowed = true;
    c.commands = {{"app.save_as", "saved"}};
    FakeAgentSession fake(live, c);
    std::string text;
    AgentBegin b{kToken, "mix this session", AgentMode::Review, AgentJob::General};
    b.profile = AgentProfile::Full;
    CHECK(fake.command(agent_request(kCommandAgentBegin, encode_agent_begin(b)), text));
    Job job{fake};
    AgentBeginReply r;
    std::string why;
    CHECK(decode_agent_begin_reply(text, r, why));
    job.session = r.session;
    job.base = r.base_revision;
    CHECK(job.apply("bus.add", model::Operation(verb_bus(live.current().next_id)), text));
    AgentCommand cmd{job.session, "app.save_as", "app.save_as", "", "keep a copy"};
    CHECK(!fake.command(agent_request(kCommandAgentCommand, encode_agent_command(cmd)), text) &&
          mentions(text, kAgentDestructive));
    CHECK(fake.state() == AgentState::AwaitingReview && fake.ran().empty());
    CHECK(job.operator_says(kCommandAgentReject, text));
    CHECK(fake.state() == AgentState::Running && fake.staged_count() == 1 && fake.ran().empty());
    const std::size_t depth = live.undo_depth();
    CHECK(job.commit(text) && fake.state() == AgentState::AwaitingReview);
    CHECK(job.operator_says(kCommandAgentApprove, text));
    CHECK(fake.state() == AgentState::Done && live.undo_depth() == depth + 1 && fake.ran().empty());
}

}  // namespace

int main() {
    token_and_one_session();
    policy_refusals_stage_nothing();
    mix_job_measures_then_commits_one_step();
    operator_edit_rebases_or_is_stale();
    recording_holds();
    budget_refuses_past_the_job();
    review_commit_waits_for_approve();
    review_reject_leaves_the_document();
    held_command_is_not_the_commit();
    if (failures != 0) return 1;
    std::puts("api_agent_fake_session: ok");
    return 0;
}
