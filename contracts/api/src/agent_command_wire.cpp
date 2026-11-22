// SPDX-License-Identifier: GPL-3.0-or-later
//
// agent.command's argument and reply text (ADR-0341, protocol 111; the
// optional `target` line, ADR-0347, protocol 114).
#include <cstdint>
#include <utility>
#include <vector>

#include "agent_text.h"
#include "sonora/api/agent_control.h"

namespace sonora::api {

using namespace agent_text;

std::string encode_agent_command(const AgentCommand& v) {
    Fields f{{"session", v.session},
             {"tool", v.tool},
             {"command", v.command},
             {"argument", v.argument},
             {"reason", v.reason}};
    // Only a targeted call writes the line, so an untargeted one is the
    // protocol 111 text unchanged.
    if (v.target >= 0) f.emplace_back("target", std::to_string(v.target));
    return join(f);
}

bool decode_agent_command(const std::string& text, AgentCommand& out, std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentCommand v;
    // The argument may be a range, a path or a plan: the session file's cap,
    // not the one-line cap of a reason.
    if (!k.only({"session", "tool", "command", "argument", "reason", "target"}) ||
        !k.one("session", v.session) || !k.one("tool", v.tool) ||
        !k.one("command", v.command) || !k.one("argument", v.argument, std::size_t{1} << 20) ||
        !k.one("reason", v.reason)) {
        return false;
    }
    if (v.session.empty()) return k.fail("empty session");
    if (v.tool.empty() || v.command.empty()) return k.fail("a command names its tool and id");
    if (v.reason.find('\n') != std::string::npos) return k.fail("a reason is one line");
    const std::vector<std::string> target = k.all("target");
    if (target.size() > 1) return k.fail("repeated target");
    if (!target.empty()) {
        uint32_t t = 0;
        // A written target is a track index: -1 is "none" and is not written.
        if (!k.u32("target", t, static_cast<uint32_t>(INT32_MAX))) return false;
        v.target = static_cast<int32_t>(t);
    }
    out = std::move(v);
    return true;
}

std::string encode_agent_command_reply(const AgentCommandReply& v) {
    return join({{"seq", std::to_string(v.seq)}, {"message", v.message}});
}

bool decode_agent_command_reply(const std::string& text, AgentCommandReply& out,
                                std::string& why) {
    Fields f;
    if (!split(text, f, why)) return false;
    Keys k(f, why);
    AgentCommandReply v;
    if (!k.only({"seq", "message"}) || !k.u64("seq", v.seq) ||
        !k.one("message", v.message, std::size_t{1} << 20)) {
        return false;
    }
    out = std::move(v);
    return true;
}

}  // namespace sonora::api
