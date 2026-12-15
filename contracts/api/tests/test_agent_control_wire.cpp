// SPDX-License-Identifier: GPL-3.0-or-later
// ADR-0337 (protocol 110): the agent session's text round trips, refuses
// what this version does not write, its events cross the wire; ADR-0338's
// policy tables refuse forbidden operations and out-of-range values with
// the range named, never clamped, and spend the budget.
#include <cmath>
#include <cstdio>
#include <string>

#include "sonora/api/agent_control.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/wire.h"
#include "sonora/command.h"

static int failures = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

using namespace sonora::api;

namespace {

constexpr AgentProfile kCareful = AgentProfile::Careful;

bool mentions(const std::string& text, const std::string& what) {
    return text.find(what) != std::string::npos;
}

void commands_and_version() {
    CHECK(kProtocolVersion == 126);
    CHECK(std::string(kCapabilityAgentControl) == "agent.control");
    for (const char* c : {kCommandAgentBegin, kCommandAgentRead, kCommandAgentApply,
                          kCommandAgentDiff, kCommandAgentMeasure, kCommandAgentNote,
                          kCommandAgentCommit, kCommandAgentRollback}) {
        const sonora::CommandSpec* spec = sonora::find_command(c);
        CHECK(spec != nullptr && spec->takes_argument && sonora::is_engine_command(c));
    }
    CHECK(agent_commit_label(1) == "Mix agent applied 1 change");
    CHECK(agent_commit_label(47) == "Mix agent applied 47 changes");
}

void texts_round_trip() {
    std::string why;
    AgentBegin b{"0123456789abcdef0123456789abcdef", "guitar\tand \"heavy\"\ndrums", AgentMode::Review,
                 AgentJob::Master};
    AgentBegin b2;
    CHECK(decode_agent_begin(encode_agent_begin(b), b2, why) && b2 == b);
    CHECK(!decode_agent_begin("token\tx\nintent\ty\nmode\tauto", b2, why) && mentions(why, "job"));
    CHECK(!decode_agent_begin(encode_agent_begin(b) + "\nmode\tauto", b2, why) &&
          mentions(why, "repeated"));
    CHECK(!decode_agent_begin("token\tx\nintent\ty\nmode\tlive\njob\tmix", b2, why));

    AgentBeginReply r{"agent:3", 41, {}};
    AgentBeginReply r2;
    CHECK(decode_agent_begin_reply(encode_agent_begin_reply(r), r2, why) && r2 == r);
    CHECK(r2.budget.ops == 256 && r2.budget.calls == 200 && r2.budget.renders == 30 &&
          r2.budget.seconds == 1200 && r2.budget.calls_per_second == 20);

    AgentApply a{"agent:3", "send.add", "snare to room", {"{\"op\":\"AddSend\"}", "a\\b\tc"}};
    AgentApply a2;
    CHECK(decode_agent_apply(encode_agent_apply(a), a2, why) && a2 == a);
    a.members.clear();
    CHECK(!decode_agent_apply(encode_agent_apply(a), a2, why) && mentions(why, "member"));
    a.members.assign(kMaxAgentMembersPerCall + 1, "x");
    CHECK(!decode_agent_apply(encode_agent_apply(a), a2, why));
    CHECK(!decode_agent_apply("session\tagent:1\ntool\tx\nreason\t\\q\nmember\tx", a2, why) &&
          mentions(why, "escape"));
    CHECK(!decode_agent_apply("session\tagent:1\ntool\tx\nreason\ty\nmember\tx\nwho\tme", a2, why) &&
          mentions(why, "unknown key"));

    AgentApplyReply ar{7, 3, {"Kick fader -3.0 -> -5.5 dB"}};
    AgentApplyReply ar2;
    CHECK(decode_agent_apply_reply(encode_agent_apply_reply(ar), ar2, why) && ar2 == ar);

    AgentNote n{"agent:3", "reusing the operator's reverb"}, n2;
    CHECK(decode_agent_note(encode_agent_note(n), n2, why) && n2 == n);
    n.text = "two\nlines";
    CHECK(!decode_agent_note(encode_agent_note(n), n2, why));

    AgentMeasure m{-13.25, -1.0, 9.5}, m2;
    CHECK(decode_agent_measure(encode_agent_measure(m), m2, why) && m2 == m);
    CHECK(!decode_agent_measure("lufs\tnan\npeak\t0\ncrest\t0", m2, why));

    AgentCommit c{"agent:3", 41, "two returns, -13 LUFS"}, c2;
    CHECK(decode_agent_commit(encode_agent_commit(c), c2, why) && c2 == c);
    AgentCommitReply cr{42, 47, agent_commit_label(47), false}, cr2;
    CHECK(decode_agent_commit_reply(encode_agent_commit_reply(cr), cr2, why) && cr2 == cr);
    AgentCommitReply review{0, 3, agent_commit_label(3), false, true};
    CHECK(decode_agent_commit_reply(encode_agent_commit_reply(review), cr2, why) && cr2 == review);
    CHECK(!decode_agent_commit_reply("revision\t0\nchanges\t3\nlabel\tx\nheld\t1\nreview\t1", cr2,
                                     why) &&
          mentions(why, "not both"));
    CHECK(!decode_agent_commit_reply("revision\t0\nchanges\t3\nlabel\tx\nheld\t0", cr2, why));
    std::string s;
    CHECK(decode_agent_session(encode_agent_session("agent:3"), s, why) && s == "agent:3");
    CHECK(!decode_agent_session("session\t", s, why));
}

// Protocol 111 (ADR-0341): the profile and agent.command.
void full_coverage_round_trips() {
    std::string why;
    CHECK(sonora::find_command(kCommandAgentCommand) != nullptr &&
          sonora::find_command(kCommandAgentCommand)->takes_argument &&
          sonora::is_engine_command(kCommandAgentCommand));

    // 125 (ADR-0380): a begin that names no profile requests Full; Careful
    // is written, so a caller that asks Careful keeps it on the wire.
    AgentBegin careful{"0123456789abcdef0123456789abcdef", "mix", AgentMode::Auto, AgentJob::Mix};
    CHECK(careful.profile == AgentProfile::Careful);
    const std::string text110 = "token\t0123456789abcdef0123456789abcdef\nintent\tmix\nmode\tauto"
                                "\njob\tmix";
    CHECK(encode_agent_begin(careful) == text110 + "\nprofile\tcareful");
    AgentBegin back;
    CHECK(decode_agent_begin(text110 + "\nprofile\tcareful", back, why) && back == careful);
    AgentBegin full = careful;
    full.profile = AgentProfile::Full;
    CHECK(encode_agent_begin(full) == text110);
    CHECK(decode_agent_begin(text110, back, why) && back == full);
    CHECK(decode_agent_begin(text110 + "\nprofile\tfull", back, why) && back == full);
    CHECK(!decode_agent_begin(text110 + "\nprofile\troot", back, why) &&
          mentions(why, "careful or full"));
    CHECK(!decode_agent_begin(text110 + "\nprofile\tfull\nprofile\tfull", back, why) &&
          mentions(why, "repeated"));
    CHECK(std::string(agent_profile_name(AgentProfile::Full)) == "full");

    AgentCommand c{"agent:3", "transport.locate", "transport.locate", "48000\tbar 2",
                   "back to the chorus"};
    AgentCommand c2;
    CHECK(decode_agent_command(encode_agent_command(c), c2, why) && c2 == c);
    c.argument.clear();
    CHECK(decode_agent_command(encode_agent_command(c), c2, why) && c2 == c);
    c.command.clear();
    CHECK(!decode_agent_command(encode_agent_command(c), c2, why) && mentions(why, "id"));
    c.command = "transport.play";
    c.reason = "two\nlines";
    CHECK(!decode_agent_command(encode_agent_command(c), c2, why) && mentions(why, "one line"));
    CHECK(!decode_agent_command("session\tagent:3\ntool\tx\ncommand\tx\nreason\ty", c2, why) &&
          mentions(why, "missing argument"));
    CHECK(!decode_agent_command(
              "session\tagent:3\ntool\tx\ncommand\tx\nargument\t\nreason\ty\nhow\tz", c2, why) &&
          mentions(why, "unknown key"));

    AgentCommandReply r{12, "Saved \"Song v2\""}, r2;
    CHECK(decode_agent_command_reply(encode_agent_command_reply(r), r2, why) && r2 == r);
    CHECK(!decode_agent_command_reply("seq\tx\nmessage\t", r2, why));

    AgentAudit ran{3, 12, AgentVerdict::Ran, "session.save", "checkpoint", "app.save"};
    std::string bytes;
    wire::encode(to_event(ran), bytes);
    EngineEvent e;
    AgentAudit ran2;
    CHECK(wire::decode(bytes, e, why) && agent_audit_from_event(e, ran2, why) && ran2 == ran);
    CHECK(static_cast<uint32_t>(AgentVerdict::Ran) == 5 && kLastAgentVerdict == 5);
    CHECK(std::string(kAgentDestructive) == "agent: destructive, held for the operator's approval");
}

void events_cross_the_wire() {
    AgentAudit a{3, 9, AgentVerdict::Refused, "strip.set", "kick\tlouder",
                 "agent: refused by policy: track_fader 9 dB is outside -60..6 dB"};
    EngineEvent e = to_event(a);
    std::string bytes, why;
    wire::encode(e, bytes);
    EngineEvent back;
    CHECK(wire::decode(bytes, back, why));
    AgentAudit a2;
    CHECK(agent_audit_from_event(back, a2, why) && a2 == a);
    e.flags = kLastAgentVerdict + 1;
    wire::encode(e, bytes);
    CHECK(!wire::decode(bytes, back, why) && mentions(why, "verdict"));

    EngineEvent st = agent_state_event(3, AgentState::HeldRecording, 12, kAgentRecording);
    wire::encode(st, bytes);
    CHECK(wire::decode(bytes, back, why) && back.kind == EventKind::AgentState &&
          back.flags == static_cast<uint32_t>(AgentState::HeldRecording) && back.frame == 12);
    st = agent_state_event(3, AgentState::AwaitingReview, 12, "two returns");
    wire::encode(st, bytes);
    CHECK(wire::decode(bytes, back, why) &&
          back.flags == static_cast<uint32_t>(AgentState::AwaitingReview));
    CHECK(static_cast<uint32_t>(AgentState::AwaitingReview) == 6);
    st.flags = kLastAgentState + 1;
    wire::encode(st, bytes);
    CHECK(!wire::decode(bytes, back, why));
    CHECK(static_cast<uint32_t>(EventKind::AgentAudit) == 17 &&
          static_cast<uint32_t>(EventKind::AgentState) == 18);
}

void policy_allows_buses_not_tracks() {
    std::string why;
    // The owner creates no bus: the agent may add buses, auxes and sends.
    CHECK(check_agent_op(kCareful, "AddBus", "bus.add", why));
    CHECK(check_agent_op(kCareful, "AddBus", "aux.add", why));
    CHECK(check_agent_op(kCareful, "AddSend", "send.add", why));
    CHECK(check_agent_op(kCareful, "AddInsert", "preset.apply", why));
    for (const char* op : {"AddTrack", "RemoveTrack", "RemoveRegion", "SetSettings",
                           "RecordTake", "RouteToHardware", "SetMonitorBus", "EditAutomation",
                           "AddSource", "Compound"}) {
        CHECK(!check_agent_op(kCareful, op, "strip.set", why) && mentions(why, kAgentPolicy) &&
              mentions(why, op));
    }
    CHECK(!check_agent_op(kCareful, "Teleport", "strip.set", why) && mentions(why, "allow-list"));
    CHECK(!check_agent_op(kCareful, "SetMix", "send.add", why) && mentions(why, "strip.set"));
    CHECK(find_agent_op("RemoveInsert")->reach == AgentReach::AgentCreated);
    CHECK(find_agent_op("RemoveSend")->reach == AgentReach::AgentCreated);
    CHECK(find_agent_op("RemoveBus")->reach == AgentReach::AgentCreated);
    for (const AgentOpRule& r : kAgentAllowedOps) {
        for (const char* f : kAgentForbiddenOps) CHECK(std::string(r.op) != f);
    }
}

void policy_refuses_out_of_range() {
    std::string why;
    CHECK(check_agent_value(kCareful, AgentLimit::TrackFader, -60.0, why));
    CHECK(check_agent_value(kCareful, AgentLimit::TrackFader, 6.0, why));
    CHECK(!check_agent_value(kCareful, AgentLimit::TrackFader, 6.5, why) &&
          mentions(why, "track_fader 6.5 dB is outside -60..6 dB"));
    CHECK(!check_agent_value(kCareful, AgentLimit::TrackFader, NAN, why) && mentions(why, "non-finite"));
    CHECK(!check_agent_value(kCareful, AgentLimit::MasterFader, 0.5, why) && mentions(why, "-6..0"));
    CHECK(!check_agent_value(kCareful, AgentLimit::SendLevel, 1.0, why) && mentions(why, "-60..0"));
    CHECK(!check_agent_value(kCareful, AgentLimit::FaderChange, 12.5, why));
    CHECK(check_agent_value(kCareful, AgentLimit::EqGain, -12.0, why));
    CHECK(!check_agent_value(kCareful, AgentLimit::MasterEqGain, 6.5, why) && mentions(why, "-6..6"));
    CHECK(!check_agent_value(kCareful, AgentLimit::MakeupGain, 12.1, why) && mentions(why, "0..12"));
    CHECK(check_agent_value(kCareful, AgentLimit::LimiterCeiling, -0.5, why));
    CHECK(!check_agent_value(kCareful, AgentLimit::LimiterCeiling, -0.4, why) && mentions(why, "dBTP"));
    CHECK(!check_agent_value(kCareful, AgentLimit::ReturnHighPass, 40.0, why) && mentions(why, "60.."));
    CHECK(!check_agent_value(kCareful, AgentLimit::InsertWet, 31.0, why));
    CHECK(check_agent_value(kCareful, AgentLimit::ReturnWet, 100.0, why));
    for (const AgentRange& r : kAgentRanges) CHECK(&agent_range(r.limit) == &r && r.min < r.max);
}

void policy_spends_the_budget() {
    const AgentBudget b;
    AgentUsage u;
    std::string why;
    CHECK(check_agent_budget(b, u, 256, false, why));
    CHECK(!check_agent_budget(b, u, 257, false, why) && mentions(why, kAgentBudget) &&
          mentions(why, "256 staged operations"));
    u.calls = 200;
    CHECK(!check_agent_budget(b, u, 1, false, why) && mentions(why, "200 tool calls"));
    u = {};
    u.renders = 30;
    CHECK(check_agent_budget(b, u, 0, false, why));
    CHECK(!check_agent_budget(b, u, 0, true, why) && mentions(why, "30 measure renders"));
    u = {};
    u.seconds = 1200;
    CHECK(!check_agent_budget(b, u, 0, false, why) && mentions(why, "1200 seconds"));

    CHECK(check_agent_commit(AgentJob::General, false, why));
    CHECK(!check_agent_commit(AgentJob::Mix, false, why) && mentions(why, kAgentUnmeasured));
    CHECK(!check_agent_commit(AgentJob::Master, false, why));
    CHECK(check_agent_commit(AgentJob::Master, true, why));
}

}  // namespace

int main() {
    commands_and_version();
    texts_round_trip();
    full_coverage_round_trips();
    events_cross_the_wire();
    policy_allows_buses_not_tracks();
    policy_refuses_out_of_range();
    policy_spends_the_budget();
    if (failures != 0) return 1;
    std::puts("api_agent_control_wire: ok");
    return 0;
}
