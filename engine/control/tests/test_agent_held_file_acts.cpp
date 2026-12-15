// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 on the engine session: the launch token grants Full unless the
// launch says careful, and a begin naming no profile gets it; agent.command
// holds only the acts no undo takes back (a bounce or save-as writing over
// a file, the trash purge), never one that writes a new file; the agent's
// own client cannot approve the hold; a commit lists what it removes and
// one undo restores it. The host, not the agent, says what a target
// overwrites.
#include <filesystem>
#include <fstream>
#include <set>

#include "agent_session_rig.h"
#include "sonora/agent_files.h"

using namespace agent_rig;
namespace fs = std::filesystem;

namespace {

class FileHost final : public FakeHost {
public:
    using FakeHost::FakeHost;
    bool file_overwrites(const std::string& id, const std::string&) const override {
        return existing.count(id) != 0;
    }
    std::set<std::string> existing;
};

bool run_as(AgentSession& s, const Job& job, const char* tool, const char* command,
            std::string& text) {
    AgentCommand c{job.session, tool, command, "", "why"};
    return s.command(kAgent, agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
}

void launch_grant_is_full() {
    CHECK(AgentGrant{}.full);
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken});
    std::string text;
    // As a tool server writes it: no profile on the wire.
    const std::string bare = "token\t" + kToken + "\nintent\tmix\nmode\tauto\njob\tgeneral";
    CHECK(s.command(kAgent, agent_request(kCommandAgentBegin, bare), text));
    CHECK(s.profile() == AgentProfile::Full);
    AgentBeginReply r;
    std::string why;
    CHECK(decode_agent_begin_reply(text, r, why) && r.budget == engine_agent_budget(AgentProfile::Full));
}

void new_files_run_at_once() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FileHost host(live);
    AgentSession s(host, AgentGrant{kToken});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(run_as(s, job, "bounce.mix", "mix.bounce", text));
    CHECK(job.run("mix.stems", text));
    CHECK(run_as(s, job, "session.save_as", "app.save_as", text));
    CHECK(host.ran == (std::vector<std::string>{"mix.bounce", "mix.stems", "app.save_as"}));
    CHECK(!s.command_held() && s.state() == AgentState::Running);
}

void overwrite_waits_for_the_operator() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FileHost host(live);
    host.existing = {"mix.bounce"};
    AgentSession s(host, AgentGrant{kToken});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(!run_as(s, job, "bounce.mix", "mix.bounce", text) && mentions(text, kAgentDestructive));
    CHECK(s.command_held() && s.state() == AgentState::AwaitingReview && host.ran.empty());
    // The agent cannot approve or reject its own held act.
    CHECK(!job.simple(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
    CHECK(!job.simple(kCommandAgentReject, text) && text == kAgentOperatorOnly);
    CHECK(host.ran.empty() && s.command_held());
    CHECK(job.simple(kCommandAgentApprove, text, kOperator));
    CHECK(host.ran == std::vector<std::string>{"mix.bounce"});

    // The trash purge is held whatever the host says of files.
    CHECK(!job.run("session.trash.purge", text) && mentions(text, kAgentDestructive));
    CHECK(s.command_held() && host.ran.size() == 1);
    CHECK(job.simple(kCommandAgentReject, text, kOperator));
    CHECK(host.ran.size() == 1 && !s.command_held());
}

void commit_lists_removed_and_undoes_in_one_step() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken});
    Job job{s};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, AgentProfile::Full, text));
    const std::size_t tracks = live.current().edit->tracks.size();
    model::RemoveTrack r;
    r.track = kick;
    CHECK(job.apply("track.delete", {model::Operation(r)}, text));
    CHECK(job.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    const std::size_t depth = live.undo_depth();
    CHECK(job.commit(text));
    AgentCommitReply reply;
    std::string why;
    CHECK(decode_agent_commit_reply(text, reply, why));
    CHECK(reply.changes == 2 && reply.removed.size() == 1 && !reply.review);
    CHECK(reply.removed.size() == 1 && mentions(reply.removed[0], "Kick"));
    CHECK(live.current().edit->tracks.size() == tracks - 1 && live.undo_depth() == depth + 1);
    CHECK(live.undo() && live.current().edit->tracks.size() == tracks);

    // A new job starts with nothing listed.
    Job again{s};
    CHECK(again.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(again.apply("bus.add", {model::Operation(verb_bus(live.current().next_id))}, text));
    CHECK(again.commit(text));
    CHECK(decode_agent_commit_reply(text, reply, why) && reply.removed.empty());
}

// A cleared automation range is a removal the commit names; a pencil that
// writes points is an edit and is not listed.
void cleared_automation_is_listed_removed() {
    model::Id kick = 0;
    model::History live = operator_session(kick);
    FakeHost host(live);
    AgentSession s(host, AgentGrant{kToken});
    std::string text, why;
    AgentCommitReply reply;
    model::EditAutomation ride;
    ride.track = kick;
    ride.param = model::AutomationParam::Volume;
    ride.from = 0;
    ride.to = 96001;
    ride.points = {{0, 0.0f}, {48000, -6.0f}, {96000, 0.0f}};
    Job write{s};
    CHECK(write.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(write.apply("automation.edit", {model::Operation(ride)}, text));
    CHECK(write.commit(text));
    CHECK(decode_agent_commit_reply(text, reply, why) && reply.removed.empty());

    Job clear{s};
    CHECK(clear.begin(AgentMode::Auto, AgentProfile::Full, text));
    model::EditAutomation wipe = ride;
    wipe.points.clear();
    CHECK(clear.apply("automation.edit", {model::Operation(wipe)}, text));
    CHECK(clear.commit(text));
    CHECK(decode_agent_commit_reply(text, reply, why) && reply.removed.size() == 1);
    CHECK(reply.removed.size() == 1 && mentions(reply.removed[0], "Kick"));
}

void the_engine_reads_the_target() {
    CHECK(!agent_file_act_overwrites("mix.bounce", "file=wav name=Mix"));
    CHECK(!agent_file_act_overwrites("mix.stems", "by=track"));
    const fs::path dir = fs::temp_directory_path() / "sonora_test_agent_held_file_acts";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const fs::path there = dir / "There.sonora";
    std::ofstream(there) << "x";
    CHECK(agent_file_act_overwrites("app.save_as", there.string()));
    CHECK(agent_file_act_overwrites("app.save_copy_in", there.string()));
    CHECK(!agent_file_act_overwrites("app.save_as", (dir / "New.sonora").string()));
    CHECK(agent_file_act_overwrites("app.save_as", "Relative.sonora"));
    CHECK(agent_file_act_overwrites("app.save_as_template", (dir / "New.sonora").string()));
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    launch_grant_is_full();
    new_files_run_at_once();
    overwrite_waits_for_the_operator();
    commit_lists_removed_and_undoes_in_one_step();
    cleared_automation_is_listed_removed();
    the_engine_reads_the_target();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
