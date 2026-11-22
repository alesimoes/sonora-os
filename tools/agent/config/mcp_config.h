// SPDX-License-Identifier: GPL-3.0-or-later
//
// The MCP client configuration for sonora-agent-tools, printed so a person
// pastes it instead of guessing (ai.agent_protocol, docs/protocol/ssp/clients.md).
//
// Pure: no environment, no filesystem, no process state. The binary path and
// schema directory come in as arguments, so tests need no /proc and the UI
// panel can reuse render_mcp_config and swap in the real token in memory.
// The token is always the placeholder here, so it cannot leak into output
// that gets pasted into a chat or a repository.
#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace sonora::agent::config {

inline constexpr const char* kTokenPlaceholder = "<your-launch-token-here>";

struct McpConfigOptions {
    std::string profile = "careful";  // careful|full
    std::string mode;                 // empty (server default), review or auto
};

struct McpConfigResult {
    bool ok = false;
    std::string json;   // for stdout
    std::string hint;   // for stderr; empty when the client needs none
    std::string error;  // for stderr when !ok
};

// client: "claude" or "katana". Both get the same mcpServers object; Claude
// also gets the permission flag its headless runs need.
McpConfigResult render_mcp_config(const std::string& client, const McpConfigOptions& options,
                                  const std::string& binary_path, const std::string& schema_dir);

// The command line behind --print-mcp-config. `args` excludes argv[0].
// Returns the process exit code: 0, or 2 for a bad client or argument.
// `default_schema_dir` is used when --schemas is absent; empty means none.
int run_print_mcp_config(const std::vector<std::string>& args, const std::string& binary_path,
                         const std::string& default_schema_dir, std::ostream& out,
                         std::ostream& err);

}  // namespace sonora::agent::config
