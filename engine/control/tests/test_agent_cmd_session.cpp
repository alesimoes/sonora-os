// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 E2 on the agent session: track.delete is staged in the job, not
// held for the operator; the commit is one Compound whose reply lists the
// deleted track under Removed, and one undo brings it back. A relayed view
// command runs at once and stages nothing.
#include "agent_cmd.h"
#include "agent_session_rig.h"

using namespace agent_rig;

namespace {

// The engine's staging: the server's agent_staged_ops() for a document id.
class StagingHost final : public FakeHost {
public:
    using FakeHost::FakeHost;
    bool staged_command_ops(const AgentCommand& c, const model::Snapshot& staged,
                            AgentStagedOps& out, std::string& why) override {
        return agent_cmd_ops(c, staged, out, why);
    }
};

bool send(Job& job, const char* tool, const char* command, const std::string& argument,
          int32_t target, std::string& text) {
    AgentCommand c{job.session, tool, command, argument, "why", target};
    return job.s.command(job.client, agent_request(kCommandAgentCommand, encode_agent_command(c)),
                         text);
}

void delete_is_staged_and_undone_in_one_step() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    StagingHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(send(job, "track.new", "track.new", "name=Bass", -1, text));
    CHECK(send(job, "track.delete", "track.delete", "", 0, text));
    CHECK(!s.command_held() && s.state() == AgentState::Running);
    AgentCommandReply staged;
    std::string why;
    CHECK(decode_agent_command_reply(text, staged, why) && mentions(staged.message, "RemoveTrack"));
    CHECK(host.ran.empty() && host.edits == 0);
    CHECK(live.current().edit->tracks.size() == 1);

    CHECK(job.commit(text));
    AgentCommitReply done;
    CHECK(decode_agent_commit_reply(text, done, why) && !done.review && done.changes == 2);
    CHECK(done.removed.size() == 1 && mentions(done.removed[0], "Kick"));
    CHECK(host.edits == 1 && live.current().edit->tracks.size() == 1);
    CHECK(live.current().edit->tracks[0]->name == "Bass");

    CHECK(live.undo());
    CHECK(live.current().edit->tracks.size() == 1 && live.current().edit->tracks[0]->id == kick);
}

void a_bad_target_stages_nothing() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    StagingHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!send(job, "edit.clear", "edit.clear", "from=0 to=10", -1, text) &&
          mentions(text, kAgentPolicy));
    CHECK(s.staged_count() == 0 && !s.command_held());
    CHECK(!send(job, "track.delete", "track.delete", "", 5, text));
    CHECK(s.staged_count() == 0);
}

void view_commands_are_relayed_not_staged() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    StagingHost host(live);
    AgentSession s(host, AgentGrant{kToken, true});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(send(job, "ui.command", "zoom.fit_session", "", -1, text));
    CHECK(host.ran == std::vector<std::string>{"zoom.fit_session"} && s.staged_count() == 0);
    // The relay tool carries no document command.
    CHECK(!send(job, "ui.command", "track.delete", "", 0, text) && mentions(text, kAgentPolicy));
    CHECK(host.ran.size() == 1 && s.staged_count() == 0);
}

}  // namespace

int main() {
    delete_is_staged_and_undone_in_one_step();
    a_bad_target_stages_nothing();
    view_commands_are_relayed_not_staged();
    if (failures != 0) return 1;
    std::puts("agent_cmd_session: ok");
    return 0;
}
