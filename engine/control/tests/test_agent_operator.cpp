// SPDX-License-Identifier: GPL-3.0-or-later
// The operator's side of the agent session (ADR-0380 item 9): a held command
// is named in agent.diff; a job whose agent left while it waited ends when
// the operator settles it, so it blocks no later job; a busy refusal says
// what waits; agent.choice sets how the next jobs run and is never the
// agent's; a save that would miss the staged work is refused, or, when it
// writes over a file, held with what it leaves out named.
#include "agent_session_rig.h"

#include "sonora/api/agent_operator.h"

using namespace agent_rig;

namespace {

bool choose(AgentSession& s, const AgentChoice& c, std::string& text, uint64_t from = kOperator) {
    return s.command(from, agent_request(kCommandAgentChoice, encode_agent_choice(c)), text);
}

AgentChoiceState asked(AgentSession& s) {
    std::string text, why;
    AgentChoiceState out;
    CHECK(s.command(kOperator, agent_request(kCommandAgentChoice, ""), text));
    CHECK(decode_agent_choice_state(text, out, why));
    return out;
}

void a_held_command_is_named_in_the_diff() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(!job.run("track.commit", text) && s.command_held());
    CHECK(job.simple(kCommandAgentDiff, text, kOperator));
    CHECK(mentions(text, "diff\t") && mentions(text, "\nheld\ttrack.commit: why"));
    CHECK(job.simple(kCommandAgentReject, text, kOperator));
    CHECK(job.simple(kCommandAgentDiff, text, kOperator) && !mentions(text, "held\t"));
}

// The agent's process ended while the operator had not answered yet.
void a_settled_job_without_its_agent_ends() {
    for (const char* answer : {kCommandAgentApprove, kCommandAgentReject}) {
        model::Id kick = 0;
        model::History live = operator_session(kick);
        FakeHost host(live);
        AgentSession s(host, AgentGrant{kToken, true});
        Job job{s};
        std::string text;
        CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
        CHECK(!job.run("track.commit", text) && s.command_held());
        s.client_gone(kAgent);
        // Still there for the operator, and a new agent is told what blocks it.
        CHECK(s.open() && s.command_held());
        Job next{s, kAgent + 1};
        CHECK(!next.begin(AgentMode::Auto, AgentProfile::Full, text));
        CHECK(text.compare(0, std::string(kAgentBusy).size(), kAgentBusy) == 0);
        CHECK(mentions(text, "agent:1") && mentions(text, "track.commit"));
        CHECK(job.simple(answer, text, kOperator));
        CHECK(host.ran.size() == (std::string(answer) == kCommandAgentApprove ? 1u : 0u));
        CHECK(!s.open() && s.state() == AgentState::RolledBack);
        CHECK(next.begin(AgentMode::Auto, AgentProfile::Full, text));
    }
}

// An approved commit the document no longer takes leaves the job open for its
// agent to read again; with the agent gone it must end instead.
void a_stale_approval_without_its_agent_ends() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text, error;
    CHECK(job.begin(AgentMode::Review, AgentProfile::Full, text));
    model::RemoveTrack remove;
    remove.track = kick;
    CHECK(job.apply("track.delete", {model::Operation(remove)}, text));
    CHECK(job.commit(text) && s.state() == AgentState::AwaitingReview);
    s.client_gone(kAgent);
    CHECK(s.open());
    CHECK(live.apply(model::Operation(remove), error));   // the operator deleted it first
    CHECK(!job.simple(kCommandAgentApprove, text, kOperator) && mentions(text, kAgentStale));
    CHECK(!s.open());
}

void the_operators_choice_decides_mode_and_profile() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    AgentChoiceState now = asked(s);
    CHECK(!now.mode && now.profile == AgentProfile::Full && now.full_granted && now.session.empty());

    CHECK(choose(s, {AgentMode::Review, std::nullopt}, text));
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    now = asked(s);
    CHECK(now.session == job.session && now.job_mode == AgentMode::Review &&
          now.job_profile == AgentProfile::Full);
    // Nobody changes it under an open job; the agent least of all.
    CHECK(!choose(s, {AgentMode::Auto, std::nullopt}, text) && mentions(text, kAgentPolicy));
    CHECK(!choose(s, {AgentMode::Auto, std::nullopt}, text, kAgent) && text == kAgentOperatorOnly);
    // An Auto job that waits now: the choice reached the engine.
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text) && s.state() == AgentState::AwaitingReview && host.edits == 0);
    CHECK(job.simple(kCommandAgentReject, text, kOperator));

    // Careful is a ceiling: Full is refused, Careful begins.
    CHECK(choose(s, {std::nullopt, AgentProfile::Careful}, text));
    CHECK(asked(s).mode == AgentMode::Review);   // what was not named stayed
    CHECK(!job.begin(AgentMode::Auto, AgentProfile::Full, text) && mentions(text, kAgentPolicy));
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Careful, text));
    CHECK(job.simple(kCommandAgentRollback, text));
    // Full raises no job that asked for less.
    CHECK(choose(s, {AgentMode::Auto, AgentProfile::Full}, text));
    CHECK(job.begin(AgentMode::Review, AgentProfile::Careful, text));
    CHECK(s.profile() == AgentProfile::Careful && asked(s).job_mode == AgentMode::Auto);
}

void the_agent_never_makes_the_choice() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    std::string text;
    // Between two jobs nobody holds the session: a client that chooses then
    // begins would drop its own review.
    CHECK(choose(s, {AgentMode::Auto, std::nullopt}, text, kAgent));
    Job job{s};
    CHECK(!job.begin(AgentMode::Auto, AgentProfile::Full, text) && mentions(text, kAgentOperatorOnly));
    CHECK(!s.open());

    AgentSession careful(host, AgentGrant{kToken, false});
    CHECK(!choose(careful, {std::nullopt, AgentProfile::Full}, text) && mentions(text, kAgentPolicy));
    CHECK(!asked(careful).full_granted && asked(careful).profile == AgentProfile::Careful);
}

// Every save here takes a free name, so none is held.
struct FreeNameHost : FakeHost {
    using FakeHost::FakeHost;
    bool file_overwrites(const std::string&, const std::string&) const override { return false; }
};

void a_save_that_misses_the_staged_work_is_refused() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FreeNameHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.run("app.save", text) && host.ran.size() == 1);   // nothing staged: as ever
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    for (const char* save : {"app.save", "app.save_as", "app.save_copy_in"}) {
        CHECK(!job.run(save, text));
        CHECK(mentions(text, kAgentPolicy) && mentions(text, "1 staged change") &&
              mentions(text, "agent.commit"));
        CHECK(!s.command_held() && host.ran.size() == 1);
    }
    CHECK(job.commit(text));
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.run("app.save", text) && host.ran.size() == 2);
}

// Writing over a file waits for the operator with staged work or without it.
void an_overwriting_save_is_held_and_names_the_staged_work() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);   // every file act overwrites
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(!job.run("app.save_as", text) && mentions(text, kAgentDestructive));
    CHECK(s.command_held() && s.state() == AgentState::AwaitingReview && host.ran.empty());
    CHECK(job.simple(kCommandAgentDiff, text, kOperator));
    CHECK(mentions(text, "leaves out this job's 1 staged change"));
    CHECK(job.simple(kCommandAgentReject, text, kOperator));
    CHECK(s.state() == AgentState::Running && host.ran.empty());
    CHECK(job.commit(text) && host.edits == 1);   // the staged work was kept
}

}  // namespace

int main() {
    a_held_command_is_named_in_the_diff();
    a_settled_job_without_its_agent_ends();
    a_stale_approval_without_its_agent_ends();
    the_operators_choice_decides_mode_and_profile();
    the_agent_never_makes_the_choice();
    a_save_that_misses_the_staged_work_is_refused();
    an_overwriting_save_is_held_and_names_the_staged_work();
    if (failures == 0) std::printf("agent_operator: ok\n");
    return failures == 0 ? 0 : 1;
}
