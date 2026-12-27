// SPDX-License-Identifier: GPL-3.0-or-later
// edit.undo and edit.redo from the agent (ADR-0380 item 9): over its own last
// commit only, while the document is as that commit left it; never over an
// operator's step, and never with changes staged.
#include "agent_session_rig.h"

using namespace agent_rig;

namespace {

void undo_and_redo_step_over_the_agents_commit() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    const std::size_t buses = live.current().edit->buses.size();

    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    // The operator's own track is the only step so far: not the agent's.
    CHECK(!job.run("edit.undo", text) && mentions(text, kAgentPolicy));
    CHECK(live.current().edit->tracks.size() == 1);
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(!job.run("edit.undo", text) && mentions(text, "staged"));
    CHECK(job.commit(text) && live.current().edit->buses.size() == buses + 1);

    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!job.run("edit.redo", text) && mentions(text, kAgentPolicy));
    CHECK(job.run("edit.undo", text) && live.current().edit->buses.size() == buses);
    // One step, not a walk down the operator's history.
    CHECK(!job.run("edit.undo", text) && live.current().edit->tracks.size() == 1);
    CHECK(job.run("edit.redo", text) && live.current().edit->buses.size() == buses + 1);
    CHECK(job.run("edit.undo", text) && live.current().edit->buses.size() == buses);

    // The job goes on from the document as it is, with the revision begin gave.
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text) && live.current().edit->buses.size() == buses + 1);
}

void an_operators_edit_ends_the_agents_undo() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text, error;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text));
    model::SetTrackName rename;
    rename.track = kick;
    rename.name = "Kick In";
    CHECK(live.apply(model::Operation(rename), error));
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!job.run("edit.undo", text) && mentions(text, "operator"));
    CHECK(live.current().edit->tracks[0]->name == "Kick In");
}

// A commit of fader moves alone makes no undo step: the step under the
// pointer is the operator's.
void a_mix_only_commit_is_not_undone_over_the_operators_step() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    const model::TrackMix* mix = live.current().mix.find(kick);
    CHECK(mix != nullptr);
    if (mix == nullptr) return;
    model::SetMix fader;
    fader.mix = *mix;
    fader.mix.gain_db = -3.0f;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("strip.set", {model::Operation(fader)}, text));
    CHECK(job.commit(text));
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!job.run("edit.undo", text) && mentions(text, "not in the undo history"));
    CHECK(live.current().edit->tracks.size() == 1);
}

void another_session_starts_with_nothing_to_undo() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(job.commit(text));
    s.session_opened();   // the revision here stands for an equal one in the new file
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!job.run("edit.undo", text) && mentions(text, kAgentPolicy));
}

}  // namespace

int main() {
    undo_and_redo_step_over_the_agents_commit();
    an_operators_edit_ends_the_agents_undo();
    a_mix_only_commit_is_not_undone_over_the_operators_step();
    another_session_starts_with_nothing_to_undo();
    if (failures == 0) std::printf("agent_undo: ok\n");
    return failures == 0 ? 0 : 1;
}
