// SPDX-License-Identifier: GPL-3.0-or-later
// api/agent_operator.h: agent.choice's texts round trip and refuse what is
// not one; the held command's agent.diff line stays one line; the fake agent
// session answers the choice as the engine does; a save with staged members
// is refused by the shared policy.
#include <cstdio>
#include <string>

#include "sonora/api/agent_operator.h"
#include "sonora/api/agent_policy.h"
#include "sonora/api/fake_agent_session.h"
#include "sonora/model/history.h"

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

void the_choice_round_trips() {
    std::string why;
    for (const AgentChoice& c :
         {AgentChoice{AgentMode::Review, std::nullopt}, AgentChoice{std::nullopt, AgentProfile::Full},
          AgentChoice{AgentMode::Auto, AgentProfile::Careful}}) {
        AgentChoice out;
        CHECK(decode_agent_choice(encode_agent_choice(c), out, why) && out == c);
    }
    AgentChoice out;
    for (const char* bad : {"", "mode\tsometimes", "profile\troot", "mode\tauto\nmode\treview",
                            "mode\tauto\ntoken\tx", "mode"}) {
        CHECK(!decode_agent_choice(bad, out, why) && !why.empty());
    }
}

void the_state_round_trips() {
    AgentChoiceState s;
    std::string why;
    AgentChoiceState out;
    CHECK(decode_agent_choice_state(encode_agent_choice_state(s), out, why) && out == s && !out.mode);
    s.mode = AgentMode::Review;
    s.profile = AgentProfile::Full;
    s.full_granted = true;
    s.session = "agent:4";
    s.job_mode = AgentMode::Review;
    s.job_profile = AgentProfile::Full;
    CHECK(decode_agent_choice_state(encode_agent_choice_state(s), out, why) && out == s);
    CHECK(!decode_agent_choice_state("mode\tauto", out, why));
}

void the_held_line_is_one_line() {
    AgentCommand c;
    c.tool = "session.save_as";
    c.command = "app.save_as";
    c.argument = "/x/mix.sonora";
    c.reason = "keep\nthis\tmix";
    CHECK(agent_held_line(c) == "held\tsession.save_as: keep this mix (/x/mix.sonora)");
}

void a_save_with_staged_members_is_refused() {
    std::string why;
    CHECK(check_agent_save("app.save", 0, why) && check_agent_save("transport.play", 3, why));
    CHECK(!check_agent_save("app.save", 1, why) && why.find("1 staged change,") != std::string::npos);
    CHECK(!check_agent_save("app.save_as", 2, why) &&
          why.find("2 staged changes") != std::string::npos && why.find(kAgentPolicy) == 0);
}

void a_held_save_names_what_it_leaves_out() {
    AgentCommand c;
    c.tool = c.command = "app.save_as";
    c.reason = "keep a copy";
    note_held_save(c, 0);
    CHECK(c.reason == "keep a copy");
    note_held_save(c, 2);
    CHECK(agent_held_line(c) ==
          "held\tapp.save_as: keep a copy; leaves out this job's 2 staged changes");
    AgentCommand other;
    other.tool = other.command = "track.commit";
    note_held_save(other, 2);
    CHECK(other.reason.empty());
}

void the_fake_answers_the_choice() {
    model::History live(model::new_session(model::SessionSettings{}));
    FakeAgentSession::Config cfg;
    cfg.token = kToken;
    cfg.full_allowed = true;
    FakeAgentSession fake(live, cfg);
    std::string text, why;
    const CommandRequest review =
        agent_request(kCommandAgentChoice, encode_agent_choice({AgentMode::Review, std::nullopt}));
    CHECK(!fake.command(review, text) && text == kAgentOperatorOnly);
    CHECK(fake.command(agent_request(kCommandAgentChoice, ""), text));
    CHECK(fake.operator_command(review, text));
    const AgentBegin begin{kToken, "mix", AgentMode::Auto, AgentJob::General, AgentProfile::Full};
    CHECK(fake.command(agent_request(kCommandAgentBegin, encode_agent_begin(begin)), text));
    CHECK(!fake.operator_command(review, text) && text.find(kAgentPolicy) == 0);
    AgentChoiceState s;
    CHECK(fake.operator_command(agent_request(kCommandAgentChoice, ""), text) &&
          decode_agent_choice_state(text, s, why));
    CHECK(s.session == fake.session() && s.job_mode == AgentMode::Review &&
          s.job_profile == AgentProfile::Full);
}

}  // namespace

int main() {
    the_choice_round_trips();
    the_state_round_trips();
    the_held_line_is_one_line();
    a_save_with_staged_members_is_refused();
    a_held_save_names_what_it_leaves_out();
    the_fake_answers_the_choice();
    if (failures == 0) std::printf("agent_operator: ok\n");
    return failures == 0 ? 0 : 1;
}
