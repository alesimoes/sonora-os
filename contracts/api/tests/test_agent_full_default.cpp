// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0380 (protocol 125): the launch-token agent has the full tool set from
// its first call. A begin naming no profile requests Full; without the token
// nothing is granted; the acts no undo takes back (kAgentHeldFileActs) wait
// for the operator's agent.approve, which the agent cannot send itself; a
// commit names every removing member; MIDI stays out in every profile.
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_policy.h"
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

FakeAgentSession::Config config() {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.commands = {{"mix.bounce", "bounced"}, {"session.trash.purge", "purged"}};
    return c;
}

// A begin as a tool server that names no profile writes it.
std::string bare_begin(const std::string& token) {
    return "token\t" + token + "\nintent\tmix it\nmode\tauto\njob\tgeneral";
}

struct Job {
    FakeAgentSession& fake;
    std::string session;
    uint64_t base = 0;

    bool begin(std::string& text) {
        if (!fake.command(agent_request(kCommandAgentBegin, bare_begin(kToken)), text)) {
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
    bool say(const char* command, std::string& text) {
        return fake.command(agent_request(command, encode_agent_session(session)), text);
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
    t.mix.input = {0};
    return t;
}

void begin_without_profile_is_full() {
    AgentBegin b;
    std::string why;
    CHECK(decode_agent_begin(bare_begin(kToken), b, why) && b.profile == AgentProfile::Full);
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(text) && fake.profile() == AgentProfile::Full);
    AgentBeginReply r;
    CHECK(decode_agent_begin_reply(text, r, why) && r.budget == agent_budget(AgentProfile::Full));
    // The first call already edits structure, which Careful refuses.
    CHECK(job.apply("track.new", model::Operation(new_track(live)), text));
}

void no_token_no_rights() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    std::string text;
    CHECK(!fake.command(agent_request(kCommandAgentBegin,
                                      bare_begin("another-token-another-token-0000")),
                        text) &&
          text == kAgentToken);
    CHECK(!fake.command(agent_request(kCommandAgentBegin, bare_begin("")), text) &&
          text == kAgentToken);
    CHECK(fake.state() == AgentState::Idle);
}

void held_file_acts_wait_for_the_operator() {
    CHECK(agent_file_act_held("session.trash.purge", false));
    CHECK(agent_file_act_held("mix.bounce", true));
    CHECK(!agent_file_act_held("mix.bounce", false));   // a new file runs at once
    CHECK(agent_file_act_held("app.save_as", true) && !agent_file_act_held("app.save_as", false));
    CHECK(!agent_file_act_held("track.delete", true));   // undoable: staged, not held

    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(text));
    CHECK(!job.run("session.trash.purge", text) && mentions(text, kAgentDestructive));
    CHECK(fake.state() == AgentState::AwaitingReview && fake.ran().empty());
    // The agent's client cannot approve its own held act.
    CHECK(!job.say(kCommandAgentApprove, text) && text == kAgentOperatorOnly);
    CHECK(!job.say(kCommandAgentReject, text) && text == kAgentOperatorOnly);
    CHECK(fake.ran().empty());
    CHECK(job.operator_says(kCommandAgentApprove, text));
    CHECK(fake.ran().size() == 1 && fake.ran()[0].command == "session.trash.purge");
}

void commit_lists_what_it_removes() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession fake(live, config());
    std::string text;
    Job add{fake};
    const model::AddTrack t = new_track(live);
    CHECK(add.begin(text) && add.apply("track.new", model::Operation(t), text) && add.commit(text));
    const std::size_t with_track = live.current().edit->tracks.size();
    Job remove{fake};
    model::RemoveTrack r;
    r.track = t.track;
    CHECK(remove.begin(text) && remove.apply("track.delete", model::Operation(r), text));
    CHECK(remove.commit(text));
    AgentCommitReply reply;
    std::string why;
    CHECK(decode_agent_commit_reply(text, reply, why) && reply.removed.size() == 1 &&
          reply.changes == 1 && !reply.review);
    // One undo step takes the deletion back.
    CHECK(live.current().edit->tracks.size() == with_track - 1);
    CHECK(live.undo() && live.current().edit->tracks.size() == with_track);

    AgentCommitReply w{5, 2, "Mix agent applied 2 changes", false, false, {"Delete Bass"}};
    AgentCommitReply back;
    CHECK(decode_agent_commit_reply(encode_agent_commit_reply(w), back, why) && back == w);
    w.removed = {"a", "b", "c"};
    CHECK(!decode_agent_commit_reply(encode_agent_commit_reply(w), back, why) &&
          mentions(why, "removed"));
}

void midi_stays_out() {
    std::string why;
    for (const char* op : {"AddMidiSource", "PlaceMidiRegion", "EditMidi", "SetMidiRouting"}) {
        CHECK(!check_agent_op(AgentProfile::Full, op, "track.new", why) &&
              mentions(why, kAgentPolicy));
    }
    CHECK(!check_agent_op(AgentProfile::Full, "AddSource", "track.new", why));
}

}  // namespace

int main() {
    begin_without_profile_is_full();
    no_token_no_rights();
    held_file_acts_wait_for_the_operator();
    commit_lists_what_it_removes();
    midi_stays_out();
    if (failures != 0) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
