// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-agent-tools: the ssp/1 tool server (ai.agent_protocol §3.3).
// Talks MCP on stdin/stdout, logs on stderr, opens no network socket and
// exits on stdin EOF.
//
//   sonora-agent-tools [--jsonl] [--mode auto|review] [--intent NAME]
#include <iostream>
#include <string>

#include "bridge/engine_gate.h"
#include "mcp/server.h"
#include "policy/session_policy.h"
#include "ssp/about_provider.h"

namespace {

using namespace sonora::agent;

// Until the control-socket client of contract C1 is bound, the server has
// no engine: the hello gate refuses every tool with "engine too old".
class NoEngine final : public bridge::EngineLink {
public:
    bool connected() const override { return false; }
    bool has_capability(std::string_view) const override { return false; }
    std::string engine_version() const override { return {}; }
};

struct Options {
    mcp::Framing framing = mcp::Framing::Mcp;
    policy::ApplyMode mode = policy::ApplyMode::AutoApply;
    std::string intent = "mix";
};

bool parse_args(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--jsonl") {
            o.framing = mcp::Framing::Jsonl;
        } else if (a == "--mode" && i + 1 < argc) {
            const std::string m = argv[++i];
            if (m == "auto") o.mode = policy::ApplyMode::AutoApply;
            else if (m == "review") o.mode = policy::ApplyMode::ReviewDiff;
            else return false;
        } else if (a == "--intent" && i + 1 < argc) {
            o.intent = argv[++i];
        } else {
            return false;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    Options opts;
    if (!parse_args(argc, argv, opts)) {
        std::cerr << "usage: sonora-agent-tools [--jsonl] [--mode auto|review]"
                     " [--intent NAME]\n";
        return 2;
    }
    std::ios::sync_with_stdio(false);

    const policy::Limits limits;
    const policy::SteadyClock clock;
    policy::SessionPolicy session_policy(limits, clock, opts.mode, opts.intent);
    const NoEngine engine;
    bridge::EngineGate gate(engine, session_policy);
    ssp::AboutProvider about;
    ssp::Registry registry({&about}, gate);

    std::string why;
    if (!registry.valid(why)) {
        std::cerr << "sonora-agent-tools: " << why << '\n';
        return 2;
    }
    mcp::Server server(registry, opts.framing);
    return server.run(std::cin, std::cout, std::cerr);
}
