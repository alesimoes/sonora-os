// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0348 on the engine session, as FakeAgentSession does it: a job that
// staged PlaceRegion, MoveRegion or TrimRegion commits only after the
// operator's agent.approve, in Auto as in Review; and agent.command carries
// its track target to the host, refusing a Track id without one and a
// stray target on any other id.
#include "agent_session_rig.h"

using namespace agent_rig;

namespace {

// The operator's Kick with one recorded region on its playlist.
struct Recorded {
    model::Id kick = 0;
    model::Id playlist = 0;
    model::Id region = 0;
    model::History live;

    Recorded() : live(operator_session(kick)) {
        playlist = live.current().edit->tracks[0]->active_playlist;
        model::Id next = live.current().next_id;
        model::AddSource src;
        src.source.id = next++;
        src.source.path = "audio/kick.wav";
        src.source.channels = 1;
        src.source.length = 960000;
        model::PlaceRegion p;
        p.playlist = playlist;
        p.region.id = region = next++;
        p.region.name = "r";
        p.region.length = 96000;
        p.region.channels = {model::SourceRef{src.source.id, 0}};
        p.split_right_id = next + 100;
        std::string error;
        if (!live.apply(model::Operation(src), error) || !live.apply(model::Operation(p), error)) {
            std::fprintf(stderr, "setup: %s\n", error.c_str());
        }
    }
    model::Operation move() const {
        model::MoveRegion m;
        m.playlist = playlist;
        m.region = region;
        m.position = 48000;
        m.split_right_id = live.current().next_id + 200;
        return model::Operation(m);
    }
};

void region_edit_commit_is_held_in_every_mode() {
    for (const AgentMode mode : {AgentMode::Auto, AgentMode::Review}) {
        Recorded r;
        FakeHost host(r.live);
        AgentSession s(host, AgentGrant{kToken, true});
        Job job{s};
        std::string text, why;
        CHECK(job.begin(mode, AgentProfile::Full, text));
        CHECK(job.apply("region.move", {r.move()}, text));
        CHECK(job.commit(text));
        AgentCommitReply reply;
        CHECK(decode_agent_commit_reply(text, reply, why) && reply.review && reply.changes == 1);
        // Nothing reached the document: the operator decides.
        CHECK(host.edits == 0 && s.state() == AgentState::AwaitingReview);
        CHECK(!job.simple(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
        CHECK(job.simple(kCommandAgentApprove, text, kOperator));
        CHECK(host.edits == 1 && s.state() == AgentState::Done);
    }
}

void reject_leaves_the_take_and_the_next_job_commits() {
    Recorded r;
    FakeHost host(r.live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(job.apply("region.move", {r.move()}, text));
    CHECK(job.commit(text) && s.state() == AgentState::AwaitingReview);
    CHECK(job.simple(kCommandAgentReject, text, kOperator));
    CHECK(host.edits == 0 && !s.open());
    // The flag is per job: one without a region edit commits at once in Auto.
    Job next{s};
    CHECK(next.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(next.apply("bus.add", {model::Operation(verb_bus(r.live.current().next_id))}, text));
    CHECK(next.commit(text) && host.edits == 1 && s.state() == AgentState::Done);
}

bool run_on(Job& job, const char* command, int32_t target, std::string& text) {
    AgentCommand c{job.session, command, command, "", "why", target};
    return job.s.command(job.client,
                         agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
}

void command_target_reaches_the_host() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(run_on(job, "track.toggle_mute", 0, text));
    CHECK(host.ran == std::vector<std::string>{"track.toggle_mute"});
    CHECK(host.targets == std::vector<int32_t>{0});
    // A Track id without its track never runs, nor a stray target.
    CHECK(!run_on(job, "track.arm", -1, text) && mentions(text, kAgentPolicy));
    CHECK(!run_on(job, "transport.play", 0, text) && mentions(text, kAgentPolicy));
    CHECK(run_on(job, "transport.play", -1, text));
    CHECK((host.targets == std::vector<int32_t>{0, -1}));
}

}  // namespace

int main() {
    region_edit_commit_is_held_in_every_mode();
    reject_leaves_the_take_and_the_next_job_commits();
    command_target_reaches_the_host();
    if (failures == 0) std::printf("agent_region_hold: ok\n");
    return failures == 0 ? 0 : 1;
}
