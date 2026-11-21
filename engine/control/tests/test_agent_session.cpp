// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's agent session (ADR-0337, ADR-0338, ADR-0341) on a History,
// with the server faked: approve and reject sent with the agent's own
// client (the token holder) are refused kAgentOperatorOnly; Full is refused
// without the launch grant; a job is one undo step; recording holds the
// commit and refuses every command but transport.stop; Review refuses a
// destructive command before it runs; no event carries the token; the kill
// switch and a session open discard the job.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/agent_session.h"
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

namespace {

const std::string kToken = "0123456789abcdef0123456789abcdef";
constexpr uint64_t kAgent = 7;
constexpr uint64_t kOperator = 2;

bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

std::string bytes(const model::Operation& op) {
    std::string out, error;
    if (!model::encode_operation(op, out, error)) std::fprintf(stderr, "encode: %s\n", error.c_str());
    return out;
}

class FakeHost : public AgentHost {
public:
    explicit FakeHost(model::History& h) : h_(h) {}
    const model::Snapshot& document() const override { return h_.current(); }
    bool apply_edit(const model::Operation& op, std::string& why) override {
        ++edits;
        return h_.apply(op, why);
    }
    bool recording() const override { return recording_now; }
    bool run_command(const std::string& id, const std::string&, std::string& message) override {
        ran.push_back(id);
        message = "ran " + id;
        return true;
    }
    bool measure(const model::Snapshot&, AgentMeasure& out, std::string&) override {
        out = {-14.0, -1.0, 9.0};
        return true;
    }
    void post(const EngineEvent& e) override { events.push_back(e); }

    bool recording_now = false;
    int edits = 0;
    std::vector<std::string> ran;
    std::vector<EngineEvent> events;

private:
    model::History& h_;
};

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

model::AddBus verb_bus(model::Id id) {
    model::AddBus bus;
    bus.bus = id;
    bus.name = "Drum Verb";
    bus.mix.gain_db = -6.0f;
    return bus;
}

struct Job {
    AgentSession& s;
    uint64_t client = kAgent;
    std::string session;
    uint64_t base = 0;

    bool begin(AgentMode mode, AgentProfile profile, std::string& text,
               const std::string& token = kToken) {
        AgentBegin b{token, "mix this session", mode, AgentJob::General, profile};
        if (!s.command(client, agent_request(kCommandAgentBegin, encode_agent_begin(b)), text)) {
            return false;
        }
        AgentBeginReply r;
        std::string why;
        decode_agent_begin_reply(text, r, why);
        session = r.session;
        base = r.base_revision;
        return true;
    }
    bool apply(const char* tool, std::vector<model::Operation> ops, std::string& text,
               uint64_t from = kAgent) {
        AgentApply a{session, tool, "because", {}};
        for (const auto& op : ops) a.members.push_back(bytes(op));
        return s.command(from, agent_request(kCommandAgentApply, encode_agent_apply(a)), text);
    }
    bool simple(const char* command, std::string& text, uint64_t from = kAgent) {
        return s.command(from, agent_request(command, encode_agent_session(session)), text);
    }
    bool commit(std::string& text) {
        AgentCommit c{session, base, "done"};
        return s.command(client, agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
    }
    bool run(const char* command, std::string& text) {
        AgentCommand c{session, command, command, "", "why"};
        return s.command(client, agent_request(kCommandAgentCommand, encode_agent_command(c)), text);
    }
};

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
    CHECK(!other.begin(AgentMode::Auto, AgentProfile::Careful, text) && text == kAgentBusy);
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
    CHECK(!review.run("track.delete", text) && mentions(text, kAgentDestructive));
    CHECK(!review.run("app.quit", text) && mentions(text, kAgentPolicy));
    CHECK(host.ran.empty());
    CHECK(review.run("transport.play", text));
    AgentCommandReply r;
    std::string why;
    CHECK(decode_agent_command_reply(text, r, why) && r.message == "ran transport.play");
    CHECK(review.simple(kCommandAgentRollback, text));

    Job automatic{s};
    CHECK(automatic.begin(AgentMode::Auto, AgentProfile::Full, text));
    CHECK(automatic.run("track.delete", text));
    CHECK(host.ran.back() == "track.delete");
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
