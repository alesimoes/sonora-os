// SPDX-License-Identifier: GPL-3.0-or-later
//
// agent.choice's texts and the held command's agent.diff line
// (api/agent_operator.h).
#include "sonora/api/agent_operator.h"

#include <utility>

#include "agent_text.h"
#include "sonora/api/agent_policy.h"

namespace sonora::api {

using namespace agent_text;

std::string encode_agent_choice(const AgentChoice& v) {
    Fields f;
    if (v.mode) f.emplace_back("mode", agent_mode_name(*v.mode));
    if (v.profile) f.emplace_back("profile", agent_profile_name(*v.profile));
    return join(f);
}

bool decode_agent_choice(const std::string& text, AgentChoice& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    if (!k.only({"mode", "profile"})) return false;
    const std::vector<std::string> mode = k.all("mode");
    const std::vector<std::string> profile = k.all("profile");
    if (mode.size() > 1) return k.fail("repeated mode");
    if (profile.size() > 1) return k.fail("repeated profile");
    AgentChoice v;
    uint32_t n = 0;
    if (!mode.empty()) {
        if (!word(mode[0], "auto", "review", nullptr, n)) return k.fail("mode is auto or review");
        v.mode = static_cast<AgentMode>(n);
    }
    if (!profile.empty()) {
        if (!word(profile[0], "careful", "full", nullptr, n)) {
            return k.fail("profile is careful or full");
        }
        v.profile = static_cast<AgentProfile>(n);
    }
    if (!v.mode && !v.profile) return k.fail("a choice names a mode or a profile");
    out = v;
    return true;
}

std::string encode_agent_choice_state(const AgentChoiceState& v) {
    return join({{"mode", v.mode ? agent_mode_name(*v.mode) : "asked"},
                 {"profile", agent_profile_name(v.profile)},
                 {"full_granted", v.full_granted ? "1" : "0"},
                 {"session", v.session},
                 {"job_mode", agent_mode_name(v.job_mode)},
                 {"job_profile", agent_profile_name(v.job_profile)}});
}

bool decode_agent_choice_state(const std::string& text, AgentChoiceState& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentChoiceState v;
    std::string mode, profile, job_mode, job_profile;
    uint32_t granted = 0, m = 0, p = 0, jm = 0, jp = 0;
    if (!k.only({"mode", "profile", "full_granted", "session", "job_mode", "job_profile"}) ||
        !k.one("mode", mode) || !k.one("profile", profile) ||
        !k.u32("full_granted", granted, 1) || !k.one("session", v.session) ||
        !k.one("job_mode", job_mode) || !k.one("job_profile", job_profile)) {
        return false;
    }
    if (!word(mode, "auto", "review", "asked", m)) return k.fail("mode is auto, review or asked");
    if (!word(job_mode, "auto", "review", nullptr, jm)) return k.fail("job_mode is auto or review");
    if (!word(profile, "careful", "full", nullptr, p) ||
        !word(job_profile, "careful", "full", nullptr, jp)) {
        return k.fail("a profile is careful or full");
    }
    if (mode != "asked") v.mode = static_cast<AgentMode>(m);
    v.profile = static_cast<AgentProfile>(p);
    v.full_granted = granted == 1;
    v.job_mode = static_cast<AgentMode>(jm);
    v.job_profile = static_cast<AgentProfile>(jp);
    out = std::move(v);
    return true;
}

std::string agent_held_line(const AgentCommand& c) {
    std::string line = c.tool;
    if (!c.reason.empty()) line += ": " + c.reason;
    if (!c.argument.empty()) line += " (" + c.argument + ")";
    // One line of a line-based reply: the agent's words must not add another.
    for (char& ch : line) {
        if (ch == '\n' || ch == '\r' || ch == '\t') ch = ' ';
    }
    return kAgentHeldLine + line;
}

void note_held_save(AgentCommand& c, std::size_t staged) {
    std::string ignored;
    if (check_agent_save(c.command, staged, ignored)) return;
    if (!c.reason.empty()) c.reason += "; ";
    c.reason += "leaves out this job's " + std::to_string(staged) +
                (staged == 1 ? " staged change" : " staged changes");
}

}  // namespace sonora::api
