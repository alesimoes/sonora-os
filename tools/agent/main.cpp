// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-agent-tools: the ssp/1 tool server (ai.agent_protocol §3.3).
// Talks MCP on stdin/stdout, logs on stderr, opens no network socket (only
// the engine's local control socket) and exits on stdin EOF.
//
//   sonora-agent-tools --schemas DIR [--jsonl] [--mode auto|review]
//                      [--profile full|careful] [--endpoint PATH]
//                      [--analyzer PATH]
//   sonora-agent-tools --print-mcp-config claude|katana [--schemas DIR]
//                      [--mode review|auto] [--profile careful|full]
//
// --print-mcp-config prints a client configuration (token placeholder only)
// and exits without touching the engine or the disk.
//
// The per-launch token comes from SONORA_AGENT_TOKEN, never from the
// command line (visible to every local process) and never in a log.
// The server asks the engine for Full unless --profile careful is given. The
// engine grants Full only when its launch configuration says so; when it
// refuses (kAgentPolicy) the server begins again as Careful. Pass
// --profile careful to never ask.
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

#include "bridge/agent_session.h"
#include "bridge/engine_gate.h"
#include "bridge/socket_engine_link.h"
#include "config/mcp_config.h"
#include "mcp/server.h"
#include "policy/session_policy.h"
#include "ssp/about_provider.h"
#include "ssp/read_provider.h"
#include "ssp/refx_process.h"
#include "ssp/refx_provider.h"
#include "ssp/schema_catalog.h"
#include "ssp/session_provider.h"
#include "ssp/write_transport.h"
#include "ssp/write_edit.h"
#include "ssp/write_edit_staged.h"
#include "ssp/write_auto.h"
#include "ssp/write_session.h"
#include "ssp/write_track_provider.h"

namespace {

using namespace sonora::agent;

struct Options {
    mcp::Framing framing = mcp::Framing::Mcp;
    sonora::api::AgentMode mode = sonora::api::AgentMode::Auto;
    bool want_full = true;
    std::string schemas;
    std::string endpoint;
    std::string analyzer;   // empty: sonora-analyze beside this executable
};

bool parse_args(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const bool has_value = i + 1 < argc;
        if (a == "--jsonl") {
            o.framing = mcp::Framing::Jsonl;
        } else if (a == "--mode" && has_value) {
            const std::string m = argv[++i];
            if (m == "auto") o.mode = sonora::api::AgentMode::Auto;
            else if (m == "review") o.mode = sonora::api::AgentMode::Review;
            else return false;
        } else if (a == "--profile" && has_value) {
            const std::string p = argv[++i];
            if (p == "full") o.want_full = true;
            else if (p == "careful") o.want_full = false;
            else return false;
        } else if (a == "--schemas" && has_value) {
            o.schemas = argv[++i];
        } else if (a == "--endpoint" && has_value) {
            o.endpoint = argv[++i];
        } else if (a == "--analyzer" && has_value) {
            o.analyzer = argv[++i];
        } else {
            return false;
        }
    }
    return !o.schemas.empty();
}

std::string token_from_env() {
    const char* t = std::getenv(sonora::api::kAgentTokenEnv);
    return t ? std::string(t) : std::string();
}

// The paths are resolved here, at the edge, so render_mcp_config stays pure.
int print_config(int argc, char** argv) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string binary = fs::read_symlink("/proc/self/exe", ec).string();
    std::vector<std::string> args(argv + 1, argv + argc);
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == "--schemas") {
            args[i + 1] = fs::absolute(args[i + 1], ec).lexically_normal().string();
        }
    }
    return config::run_print_mcp_config(args, binary, std::string(), std::cout, std::cerr);
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--print-mcp-config") return print_config(argc, argv);
    }
    Options opts;
    if (!parse_args(argc, argv, opts)) {
        std::cerr << "usage: sonora-agent-tools --schemas DIR [--jsonl] [--mode auto|review]"
                     " [--profile full|careful] [--endpoint PATH] [--analyzer PATH]\n"
                     "       sonora-agent-tools --print-mcp-config claude|katana --schemas DIR"
                     " [--mode review|auto] [--profile careful|full]\n"
                     "--profile full (the default) asks the engine for Full; if the engine"
                     " refuses it the job runs as Careful.\n";
        return 2;
    }
    std::ios::sync_with_stdio(false);

    ssp::SchemaCatalog catalog;
    std::string why;
    if (!catalog.load(opts.schemas, why)) {
        std::cerr << "sonora-agent-tools: " << why << '\n';
        return 2;
    }

    const policy::SteadyClock clock;
    policy::SessionPolicy session_policy(clock);
    bridge::SocketEngineLink::Options link_opts;
    link_opts.endpoint = opts.endpoint;
    bridge::SocketEngineLink engine(link_opts);
    bridge::EngineGate gate(engine, session_policy);
    bridge::AgentSession session(engine, token_from_env(), opts.want_full, session_policy);

    ssp::AboutProvider about;
    ssp::SessionProvider session_tools(catalog, session, opts.mode);
    ssp::CommandProvider command_tools(catalog, session);
    ssp::AgentSessionSource read_source(session);
    ssp::ReadProvider read_tools(catalog, read_source);
    ssp::TransportProvider transport_tools(catalog, session);
    ssp::StagedIdSource staged_ids(session);
    ssp::EditWriteProvider edit_tools(catalog, session, staged_ids);
    ssp::WriteAutoProvider auto_tools(catalog, session);
    ssp::SessionWriteProvider write_session_tools(catalog, session);
    ssp::WriteTrackProvider track_tools(catalog, session);
    ssp::ProcessRefxAnalyzer refx_analyzer(
        opts.analyzer.empty() ? ssp::default_refx_program() : opts.analyzer,
        ssp::default_refx_work_dir());
    ssp::SessionSpaceProposer space_proposer(session);
    ssp::RefxProvider refx_tools(catalog, refx_analyzer, space_proposer);
    ssp::Registry registry({&about, &session_tools, &command_tools, &read_tools, &transport_tools,
                            &edit_tools, &auto_tools, &write_session_tools, &track_tools, &refx_tools},
                           gate);
    if (!registry.valid(why)) {
        std::cerr << "sonora-agent-tools: " << why << '\n';
        return 2;
    }
    mcp::Server server(registry, opts.framing);
    return server.run(std::cin, std::cout, std::cerr);
}
