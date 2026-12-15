// SPDX-License-Identifier: GPL-3.0-or-later
// The engine session's held destructive command (ADR-0341 amended) and its
// measure render (E2), mirroring FakeAgentSession: a destructive
// agent.command is held in every mode, AwaitingReview, until the operator's
// approve (which checks again: recording keeps it held, a moved document
// drops it) or reject; agent.measure answers later through the host,
// renders the staged copy, never the document, is refused while another
// change is asked, and is ended past its time limit or with the job.
#include "agent_session_rig.h"

using namespace agent_rig;

namespace {

std::vector<AgentAudit> audits(const FakeHost& host) {
    std::vector<AgentAudit> out;
    for (const EngineEvent& e : host.events) {
        AgentAudit a;
        std::string why;
        if (e.kind == EventKind::AgentAudit && agent_audit_from_event(e, a, why)) out.push_back(a);
    }
    return out;
}

bool audited(const FakeHost& host, AgentVerdict v, const std::string& tool, const char* word) {
    for (const AgentAudit& a : audits(host)) {
        if (a.verdict == v && a.tool == tool && mentions(a.op, word)) return true;
    }
    return false;
}

void destructive_is_held_in_every_mode() {
    for (const AgentMode mode : {AgentMode::Auto, AgentMode::Review}) {
        model::Id kick = 0;
        model::History live = operator_session(kick);
        FakeHost host(live);
        AgentSession s(host, AgentGrant{kToken, true});
        Job job{s};
        std::string text;
        CHECK(job.begin(mode, AgentProfile::Full, text));
        CHECK(!job.run("track.commit", text) && mentions(text, kAgentDestructive));
        CHECK(host.ran.empty() && s.command_held());
        CHECK(s.state() == AgentState::AwaitingReview);
        CHECK(audited(host, AgentVerdict::Staged, "track.commit", "track.commit"));
        // Nothing else moves while the operator decides.
        CHECK(!job.run("transport.play", text) && text == kAgentAwaitingReview);
        CHECK(!job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text) &&
              text == kAgentAwaitingReview);
        CHECK(!job.measure(text) && text == kAgentAwaitingReview);
        CHECK(!job.commit(text) && text == kAgentAwaitingReview);
        // The agent never approves its own hold.
        CHECK(!job.simple(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
        CHECK(job.simple(kCommandAgentApprove, text, kOperator));
        CHECK(host.ran == std::vector<std::string>{"track.commit"});
        AgentCommandReply r;
        std::string why;
        CHECK(decode_agent_command_reply(text, r, why) && r.message == "ran track.commit");
        CHECK(!s.command_held() && s.state() == AgentState::Running);
        // Once: approving again finds nothing held.
        CHECK(!job.simple(kCommandAgentApprove, text, kOperator) && mentions(text, kAgentNoSession));
        CHECK(host.ran.size() == 1);
    }
}

void reject_drops_only_the_command() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!job.run("edit.strip_silence", text) && s.command_held());
    CHECK(!job.simple(kCommandAgentReject, text) && text == kAgentOperatorOnly);
    CHECK(job.simple(kCommandAgentReject, text, kOperator));
    CHECK(host.ran.empty() && !s.command_held() && s.open());
    CHECK(s.state() == AgentState::Running);
    CHECK(audited(host, AgentVerdict::Refused, "agent.reject", "edit.strip_silence"));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
}

// As contracts/api's approval_rechecks_the_hold.
void approval_rechecks_the_hold() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text, error;
    CHECK(job.begin(AgentMode::Review, AgentProfile::Full, text));
    CHECK(!job.run("track.commit", text) && s.command_held());

    // A take started while it waited: refused, still held.
    host.recording_now = true;
    CHECK(!job.simple(kCommandAgentApprove, text, kOperator) && mentions(text, kAgentRecording));
    CHECK(s.command_held() && host.ran.empty());
    CHECK(audited(host, AgentVerdict::Refused, "agent.approve", kAgentRecording));
    host.recording_now = false;

    // The operator moved the document: refused and dropped.
    model::SetTrackName rename;
    rename.track = kick;
    rename.name = "Kick In";
    CHECK(live.apply(model::Operation(rename), error));
    CHECK(!job.simple(kCommandAgentApprove, text, kOperator) && mentions(text, kAgentStale));
    CHECK(!s.command_held() && host.ran.empty() && s.state() == AgentState::Running);
    CHECK(audited(host, AgentVerdict::Refused, "agent.approve", kAgentStale));

    // A fresh hold on the document as it is now runs.
    CHECK(!job.run("track.commit", text) && s.command_held());
    CHECK(job.simple(kCommandAgentApprove, text, kOperator));
    CHECK(host.ran == std::vector<std::string>{"track.commit"});
}

void measure_answers_later_and_lets_a_mix_commit() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    job.kind = AgentJob::Mix;
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(!job.commit(text) && mentions(text, kAgentUnmeasured));

    host.measure_ready = false;
    const uint64_t revision = live.current().revision;
    const std::size_t buses = live.current().edit->buses.size();
    CHECK(job.measure(text, 41));
    // The staged copy is rendered, not the document.
    CHECK(host.measures == 1 && host.measured_buses == buses + 1);
    s.follow();
    CHECK(host.replies.empty() && s.measuring());
    CHECK(!job.apply("bus.add", {model::Operation(verb_bus(500))}, text) &&
          mentions(text, kAgentBusy));
    CHECK(!job.commit(text) && mentions(text, kAgentBusy));
    host.measure_ready = true;
    s.follow();
    CHECK(host.replies.size() == 1 && host.replies[0].ok && host.replies[0].seq == 41 &&
          host.replies[0].client == kAgent);
    AgentMeasure m;
    std::string why;
    CHECK(decode_agent_measure(host.replies[0].text, m, why) && m.integrated_lufs == -14.0);
    CHECK(live.current().revision == revision && host.edits == 0);
    CHECK(job.commit(text) && s.state() == AgentState::Done);
}

void measure_refused_while_recording() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    host.recording_now = true;
    CHECK(!job.measure(text) && mentions(text, kAgentRecording));
    CHECK(host.measures == 0 && !s.measuring());
    CHECK(audited(host, AgentVerdict::Refused, "agent.measure", kAgentRecording));
    host.recording_now = false;
    CHECK(job.measure(text) && host.measures == 1);
}

void measure_refused_bounded_and_ended_with_the_job() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, false});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));

    host.measure_ok_start = false;
    CHECK(!job.measure(text) && mentions(text, kAgentPolicy) && !s.measuring());
    host.measure_ok_start = true;

    host.measure_ready = false;
    host.clock_ms = 1000;
    CHECK(job.measure(text, 50));
    host.clock_ms += kAgentMeasureLimitMs;
    s.follow();
    CHECK(s.measuring() && host.cancels == 0);
    host.clock_ms += 1;
    s.follow();
    CHECK(!s.measuring() && host.cancels == 1);
    CHECK(host.replies.size() == 1 && !host.replies[0].ok && host.replies[0].seq == 50);

    CHECK(job.measure(text, 51));
    s.kill("operator");
    CHECK(!s.measuring() && host.cancels == 2);
    CHECK(host.replies.size() == 2 && !host.replies[1].ok && host.replies[1].seq == 51);
}

}  // namespace

int main() {
    destructive_is_held_in_every_mode();
    reject_drops_only_the_command();
    approval_rechecks_the_hold();
    measure_answers_later_and_lets_a_mix_commit();
    measure_refused_bounded_and_ended_with_the_job();
    measure_refused_while_recording();
    if (failures == 0) std::printf("agent_hold: ok\n");
    return failures == 0 ? 0 : 1;
}
