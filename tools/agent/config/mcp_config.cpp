// SPDX-License-Identifier: GPL-3.0-or-later
#include "config/mcp_config.h"

#include <ostream>

#include "sonora/json/json.h"

namespace sonora::agent::config {

using sonora::json::Value;

McpConfigResult render_mcp_config(const std::string& client, const McpConfigOptions& options,
                                  const std::string& binary_path, const std::string& schema_dir) {
    McpConfigResult r;
    if (client != "claude" && client != "katana") {
        r.error = "unknown client '" + client + "' (use claude or katana)";
        return r;
    }
    if (options.profile != "careful" && options.profile != "full") {
        r.error = "--profile must be careful or full";
        return r;
    }
    if (!options.mode.empty() && options.mode != "review" && options.mode != "auto") {
        r.error = "--mode must be review or auto";
        return r;
    }
    if (binary_path.empty() || schema_dir.empty()) {
        r.error = "cannot resolve the binary path or the schema directory (pass --schemas DIR)";
        return r;
    }

    Value args = Value::array();
    args.push(Value::string("--schemas"));
    args.push(Value::string(schema_dir));
    if (!options.mode.empty()) {
        args.push(Value::string("--mode"));
        args.push(Value::string(options.mode));
    }
    args.push(Value::string("--profile"));
    args.push(Value::string(options.profile));

    Value env = Value::object();
    env.set("SONORA_AGENT_TOKEN", Value::string(kTokenPlaceholder));

    Value server = Value::object();
    server.set("command", Value::string(binary_path));
    server.set("args", std::move(args));
    server.set("env", std::move(env));

    Value servers = Value::object();
    servers.set("sonora", std::move(server));
    Value root = Value::object();
    root.set("mcpServers", std::move(servers));

    std::string why;
    if (!sonora::json::write(root, r.json, why)) {
        r.error = why;
        return r;
    }
    if (client == "claude") {
        // Headless `claude -p` has nobody to answer a permission prompt, and
        // without --strict-mcp-config other MCP sources are loaded too.
        r.hint = "--allowedTools 'mcp__sonora__*'\n"
                 "(also pass --strict-mcp-config --mcp-config FILE so only this server is used)\n";
    }
    r.ok = true;
    return r;
}

int run_print_mcp_config(const std::vector<std::string>& args, const std::string& binary_path,
                         const std::string& default_schema_dir, std::ostream& out,
                         std::ostream& err) {
    std::string client;
    std::string schemas = default_schema_dir;
    McpConfigOptions options;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const bool has_value = i + 1 < args.size();
        if (a == "--print-mcp-config" && has_value) client = args[++i];
        else if (a == "--mode" && has_value) options.mode = args[++i];
        else if (a == "--profile" && has_value) options.profile = args[++i];
        else if (a == "--schemas" && has_value) schemas = args[++i];
        else {
            err << "sonora-agent-tools: bad argument '" << a << "' for --print-mcp-config\n";
            return 2;
        }
    }
    const McpConfigResult r = render_mcp_config(client, options, binary_path, schemas);
    if (!r.ok) {
        err << "sonora-agent-tools: " << r.error << '\n';
        return 2;
    }
    out << r.json;
    err << r.hint;
    return 0;
}

}  // namespace sonora::agent::config
