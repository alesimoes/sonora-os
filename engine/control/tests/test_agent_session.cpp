// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's agent session (ADR-0337, ADR-0338, ADR-0341) on a History,
// with the server faked: approve and reject sent with the agent's own
// client (the token holder) are refused kAgentOperatorOnly; Full is refused
// without the launch grant; a job is one undo step; recording holds the
// commit and refuses every command but transport.stop; a destructive
// command never runs on the agent's word, in any mode (test_agent_hold); no event carries the token; the kill
// switch and a session open discard the job.
#include "agent_session_rig.h"

using namespace agent_rig;

namespace {

void operator_only_gate_refuses_the_agent_token_holder() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Review, AgentProfile::Careful, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text));
    CHECK(s.state() == AgentState::AwaitingReview);
    const std::size_t depth = live.undo_depth();
    // The client that presented the agent token approves and rejects nothing.
    CHECK(!job.simple(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
    CHECK(!job.simple(kCommandAgentReject, text) && text == kAgentOperatorOnly);
    CHECK(live.undo_depth() == depth && host.edits == 0);
    // Nor does the agent's begin work from another client while it is open.
    Job other{s, kOperator};
    CHECK(!other.begin(AgentMode::Auto, AgentProfile::Careful, text) && mentions(text, kAgentBusy));
    // Staging from a client that is not the holder is refused.
    CHECK(!job.apply("bus.add", {model::Operation(verb_bus(500))}, text, kOperator) &&
          text == kAgentToken);
    // The operator's client approves: one undo step.
    CHECK(job.simple(kCommandAgentApprove, text, kOperator));
    CHECK(s.state() == AgentState::Done && live.undo_depth() == depth + 1);
}

void profile_grant_lives_in_the_launch_configuration() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession careful_only(host, AgentGrant{kToken, false});
    Job job{careful_only};
    std::string text;
    CHECK(!job.begin(AgentMode::Auto, AgentProfile::Full, text) && mentions(text, kAgentPolicy));
    CHECK(!careful_only.open());
    CHECK(!job.begin(AgentMode::Auto, AgentProfile::Careful, text, "short") && text == kAgentToken);
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(careful_only.profile() == AgentProfile::Careful);

    AgentSession granted(host, AgentGrant{kToken, true});
    Job full{granted};
    CHECK(full.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(granted.profile() == AgentProfile::Full);
    // R-3: History cannot group compounds, so Full commits 256 ops at most.
    AgentBeginReply r;
    std::string why;
    CHECK(decode_agent_begin_reply(text, r, why));
    CHECK(r.budget.ops == model::kMaxCompoundMembers && r.budget.calls == 5000);

    AgentSession disabled(host, AgentGrant{});
    Job none{disabled};
    CHECK(!disabled.enabled());
    CHECK(!none.begin(AgentMode::Auto, AgentProfile::Careful, text, "") && text == kAgentToken);
}

void one_undo_per_job() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    const model::Id id = live.current().next_id;
    const std::size_t buses = live.current().edit->buses.size();
    const std::size_t depth = live.undo_depth();
    model::AddBus second = verb_bus(id + 1);
    second.name = "Vocal Delay";
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(id))}, text));
    CHECK(job.apply("aux.add", {model::Operation(second)}, text));
    CHECK(live.undo_depth() == depth && host.edits == 0);
    CHECK(job.commit(text));
    CHECK(host.edits == 1 && live.undo_depth() == depth + 1);
    CHECK(live.undo_label() == "Mix agent applied 2 changes");
    CHECK(live.current().edit->buses.size() == buses + 2);
    CHECK(live.undo());
    CHECK(live.current().edit->buses.size() == buses);
}

void recording_holds_and_refuses_commands() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    host.recording_now = true;
    CHECK(!job.begin(AgentMode::Auto, AgentProfile::Full, text) && text == kAgentRecording);
    host.recording_now = false;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    host.recording_now = true;
    CHECK(!job.run("transport.locate", text) && mentions(text, kAgentRecording));
    CHECK(!job.run("app.save", text) && mentions(text, kAgentRecording));
    CHECK(job.run("transport.stop", text));
    CHECK(host.ran == std::vector<std::string>{"transport.stop"});
    const std::size_t depth = live.undo_depth();
    CHECK(job.commit(text));
    AgentCommitReply r;
    std::string why;
    CHECK(decode_agent_commit_reply(text, r, why) && r.held);
    s.follow();
    CHECK(s.state() == AgentState::HeldRecording && live.undo_depth() == depth);
    // The holder leaving does not drop a held commit.
    s.client_gone(kAgent);
    host.recording_now = false;
    s.follow();
    CHECK(s.state() == AgentState::Done && live.undo_depth() == depth + 1);
}

void commands_by_profile_and_review() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job careful{s};
    std::string text;
    CHECK(careful.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(!careful.run("transport.play", text) && mentions(text, kAgentPolicy));
    CHECK(careful.simple(kCommandAgentRollback, text));

    Job review{s};
    CHECK(review.begin(AgentMode::Review, AgentProfile::Full, text));
    CHECK(!review.run("app.quit", text) && mentions(text, kAgentPolicy));
    CHECK(host.ran.empty());
    CHECK(review.run("transport.play", text));
    AgentCommandReply r;
    std::string why;
    CHECK(decode_agent_command_reply(text, r, why) && r.message == "ran transport.play");
    CHECK(!review.run("track.commit", text) && mentions(text, kAgentDestructive));
    CHECK(host.ran.size() == 1);
    CHECK(review.simple(kCommandAgentRollback, text));

    // ADR-0341 amended: Auto holds a destructive command as Review does.
    Job automatic{s};
    CHECK(automatic.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!automatic.run("track.commit", text) && mentions(text, kAgentDestructive));
    CHECK(s.command_held() && host.ran.back() == "transport.play");
}

void stale_and_rebase() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text, error;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    const model::Id next = live.current().next_id;
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(next))}, text));
    model::AddBus mine = verb_bus(next);
    mine.name = "Operator Bus";
    CHECK(live.apply(model::Operation(mine), error));
    CHECK(!job.commit(text) && mentions(text, kAgentStale));
    CHECK(s.state() == AgentState::Stale);
    CHECK(job.simple(kCommandAgentRollback, text));

    Job third{s};
    CHECK(third.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(third.apply("bus.add", {model::Operation(verb_bus(live.current().next_id + 10))}, text));
    model::SetTrackName rename;
    rename.track = kick;
    rename.name = "Kick In";
    CHECK(live.apply(model::Operation(rename), error));
    CHECK(third.commit(text) && s.state() == AgentState::Done);
}

void kill_switch_and_session_open() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Review, AgentProfile::Careful, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text) && s.state() == AgentState::AwaitingReview);
    s.session_opened();
    CHECK(!s.open() && s.state() == AgentState::RolledBack && host.edits == 0);
    CHECK(!job.simple(kCommandAgentApprove, text, kOperator) && mentions(text, kAgentNoSession));

    Job again{s};
    CHECK(again.begin(AgentMode::Auto, AgentProfile::Careful, text));
    s.client_gone(kOperator);
    CHECK(s.open());
    s.client_gone(kAgent);
    CHECK(!s.open() && host.edits == 0);

    Job third{s};
    CHECK(third.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(third.simple(kCommandAgentRollback, text, kOperator));
    CHECK(!s.open());
}

void no_event_carries_the_token() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(!job.begin(AgentMode::Auto, AgentProfile::Careful, text,
                     "ffffffffffffffffffffffffffffffffwrong") &&
          !mentions(text, kToken));
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(!mentions(text, kToken));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text));
    CHECK(!host.events.empty());
    bool committed = false;
    for (const EngineEvent& e : host.events) {
        CHECK(!mentions(e.text, kToken));
        AgentAudit a;
        std::string why;
        if (e.kind == EventKind::AgentAudit && agent_audit_from_event(e, a, why)) {
            committed = committed || a.verdict == AgentVerdict::Committed;
        }
    }
    CHECK(committed);
}

}  // namespace

int main() {
    operator_only_gate_refuses_the_agent_token_holder();
    profile_grant_lives_in_the_launch_configuration();
    one_undo_per_job();
    recording_holds_and_refuses_commands();
    commands_by_profile_and_review();
    stale_and_rebase();
    kill_switch_and_session_open();
    no_event_carries_the_token();
    if (failures == 0) std::printf("agent_session: ok\n");
    return failures == 0 ? 0 : 1;
}
