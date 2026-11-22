// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0347, the amendment to ADR-0341 for the mix agent's MCP slices:
// agent.command's `target` (T3a, per-track arm), the region edits that can
// cover their neighbours held for the operator in every mode (T3b), and
// session.import as a mapped, destructive command (T3f). The wire, the
// pure checks and the fake session that the engine's follows.
#include <cstdint>
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/command.h"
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

void target_on_the_wire() {
    std::string why;
    AgentCommand c{"agent:2", "track.arm", "track.arm", "", "arm the vocal"};
    const std::string untargeted = encode_agent_command(c);
    // Untargeted: the protocol 111 text, no `target` line.
    CHECK(!mentions(untargeted, "target"));
    AgentCommand back;
    CHECK(decode_agent_command(untargeted, back, why) && back == c && back.target == -1);
    c.target = 3;
    const std::string text = encode_agent_command(c);
    CHECK(mentions(text, "\ntarget\t3"));
    CHECK(decode_agent_command(text, back, why) && back == c && back.target == 3);
    CHECK(!(back == AgentCommand{"agent:2", "track.arm", "track.arm", "", "arm the vocal"}));
    CHECK(!decode_agent_command(untargeted + "\ntarget\t-1", back, why) && mentions(why, "target"));
    CHECK(!decode_agent_command(untargeted + "\ntarget\tx", back, why) && mentions(why, "target"));
    CHECK(!decode_agent_command(untargeted + "\ntarget\t2147483648", back, why) &&
          mentions(why, "target"));
    CHECK(!decode_agent_command(untargeted + "\ntarget\t1\ntarget\t2", back, why) &&
          mentions(why, "repeated target"));
    CHECK(decode_agent_command(untargeted + "\ntarget\t2147483647", back, why) &&
          back.target == INT32_MAX);
}

void target_follows_the_catalogue() {
    std::string why;
    CHECK(sonora::find_command("track.arm")->target == CommandTarget::Track);
    CHECK(check_agent_command_target("track.arm", 0, why));
    CHECK(!check_agent_command_target("track.arm", -1, why) && mentions(why, kAgentPolicy) &&
          mentions(why, "needs a target"));
    CHECK(check_agent_command_target("transport.play", -1, why));
    CHECK(!check_agent_command_target("transport.play", 0, why) && mentions(why, kAgentPolicy) &&
          mentions(why, "takes no target"));
    CHECK(!check_agent_command_target("no.such.command", -1, why) && mentions(why, "unknown"));
}

void the_lists() {
    for (const char* op : {"PlaceRegion", "MoveRegion", "TrimRegion"}) {
        CHECK(agent_op_destructive(op));
        // Careful never stages them; only Full reaches the hold.
        std::string why;
        CHECK(!check_agent_op(AgentProfile::Careful, op, "region.move", why));
        CHECK(check_agent_op(AgentProfile::Full, op, "region.move", why));
    }
    for (const char* op : {"SplitRegion", "ShiftRegions", "AddBus", "SetTrackMix"}) {
        CHECK(!agent_op_destructive(op));
    }
    CHECK(agent_command_destructive("session.import_audio"));
    CHECK(agent_command_mapped("session.import", "session.import_audio"));
    std::string why;
    CHECK(!check_agent_command(AgentProfile::Full, AgentMode::Auto, "session.import",
                               "session.import_audio", false, why) &&
          mentions(why, kAgentDestructive));
}

std::string bytes(const model::Operation& op) {
    std::string out, error;
    if (!model::encode_operation(op, out, error)) std::fprintf(stderr, "encode: %s\n", error.c_str());
    return out;
}

struct Doc {
    model::History live{model::new_session(model::SessionSettings{})};
    model::Id playlist = 0, source = 0, region = 0;

    Doc() {
        model::Id next = live.current().next_id;
        model::AddTrack add;
        add.track = next++;
        add.playlist = playlist = next++;
        add.name = "Kick";
        add.playlist_name = "Kick.01";
        add.mix.input = {0};
        model::AddSource src;
        src.source.id = source = next++;
        src.source.path = "audio/kick.wav";
        src.source.length = 960000;
        model::PlaceRegion p;
        p.playlist = playlist;
        p.region.id = region = next++;
        p.region.name = "r";
        p.region.length = 96000;
        p.region.channels = {model::SourceRef{source, 0}};
        p.split_right_id = next + 100;
        std::string error;
        if (!live.apply(model::Operation(add), error) || !live.apply(model::Operation(src), error) ||
            !live.apply(model::Operation(p), error)) {
            std::fprintf(stderr, "setup: %s\n", error.c_str());
        }
    }
};

struct Job {
    FakeAgentSession& fake;
    std::string session;
    uint64_t base = 0;

    bool begin(AgentMode mode, std::string& text) {
        AgentBegin b{kToken, "edit", mode, AgentJob::General};
        b.profile = AgentProfile::Full;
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
    bool commit(std::string& text) {
        AgentCommit c{session, base, "done"};
        return fake.command(agent_request(kCommandAgentCommit, encode_agent_commit(c)), text);
    }
    bool operator_says(const char* command, std::string& text) {
        return fake.operator_command(agent_request(command, encode_agent_session(session)), text);
    }
};

FakeAgentSession::Config config() {
    FakeAgentSession::Config c;
    c.token = kToken;
    c.full_allowed = true;
    c.commands = {{"track.arm", "armed"}, {"session.import_audio", "imported"}};
    return c;
}

// T3b: a move in Auto is staged at once but its commit waits for the
// operator; the live document changes only on approve.
void region_edit_commit_is_held_in_auto() {
    Doc d;
    FakeAgentSession fake(d.live, config());
    Job job{fake};
    std::string text, why;
    CHECK(job.begin(AgentMode::Auto, text));
    CHECK(job.apply("region.move", model::Operation(model::MoveRegion{d.playlist, d.region, 48000, 0}),
                    text));
    const std::size_t depth = d.live.undo_depth();
    CHECK(job.commit(text));
    AgentCommitReply r;
    CHECK(decode_agent_commit_reply(text, r, why) && r.review && r.changes == 1);
    CHECK(fake.state() == AgentState::AwaitingReview && d.live.undo_depth() == depth);
    CHECK(job.operator_says(kCommandAgentApprove, text));
    CHECK(fake.state() == AgentState::Done && d.live.undo_depth() == depth + 1);

    // The next job without a region edit commits at once again in Auto.
    Job next{fake};
    CHECK(next.begin(AgentMode::Auto, text));
    model::AddBus bus;
    bus.bus = d.live.current().next_id;
    bus.name = "Verb";
    CHECK(next.apply("bus.add", model::Operation(bus), text));
    CHECK(next.commit(text) && fake.state() == AgentState::Done &&
          d.live.undo_depth() == depth + 2);
}

// Rejected: nothing reaches the live document.
void region_edit_rejected_changes_nothing() {
    Doc d;
    FakeAgentSession fake(d.live, config());
    Job job{fake};
    std::string text;
    CHECK(job.begin(AgentMode::Auto, text));
    model::TrimRegion trim;
    trim.playlist = d.playlist;
    trim.region = d.region;
    trim.edge = model::Edge::End;
    trim.to = 48000;
    CHECK(job.apply("region.trim", model::Operation(trim), text));
    const uint64_t revision = d.live.current().revision;
    CHECK(job.commit(text) && fake.state() == AgentState::AwaitingReview);
    CHECK(job.operator_says(kCommandAgentReject, text));
    CHECK(d.live.current().revision == revision);
}

// T3a and T3f through the fake: the target is checked against the
// catalogue before anything runs, and an import waits for approve.
void fake_checks_target_and_holds_import() {
    Doc d;
    FakeAgentSession fake(d.live, config());
    Job job{fake};
    std::string text, why;
    CHECK(job.begin(AgentMode::Auto, text));
    AgentCommand arm{job.session, "track.arm", "track.arm", "", "arm"};
    CHECK(!fake.command(agent_request(kCommandAgentCommand, encode_agent_command(arm)), text) &&
          mentions(text, "needs a target"));
    arm.target = 0;
    CHECK(fake.command(agent_request(kCommandAgentCommand, encode_agent_command(arm)), text));
    CHECK(fake.ran().size() == 1 && fake.ran()[0].target == 0);
    AgentCommand imp{job.session, "session.import", "session.import_audio", "/a/loop.wav", "add"};
    CHECK(!fake.command(agent_request(kCommandAgentCommand, encode_agent_command(imp)), text) &&
          mentions(text, kAgentDestructive));
    CHECK(fake.state() == AgentState::AwaitingReview && fake.ran().size() == 1);
    CHECK(job.operator_says(kCommandAgentApprove, text));
    CHECK(fake.ran().size() == 2 && fake.ran()[1].command == "session.import_audio");
}

}  // namespace

int main() {
    target_on_the_wire();
    target_follows_the_catalogue();
    the_lists();
    region_edit_commit_is_held_in_auto();
    region_edit_rejected_changes_nothing();
    fake_checks_target_and_holds_import();
    if (failures != 0) return 1;
    std::puts("api_agent_destructive_edits: ok");
    return 0;
}
