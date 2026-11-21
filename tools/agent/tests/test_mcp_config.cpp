// SPDX-License-Identifier: GPL-3.0-or-later
//
// --print-mcp-config: golden JSON for both clients, the token is only ever
// the placeholder, stderr carries the Claude hint only, a bad client is
// exit 2, nothing is written to disk.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <sstream>
#include <vector>

#include "config/mcp_config.h"
#include "sonora/json/json.h"

using namespace sonora::agent::config;
namespace fs = std::filesystem;

static int failures = 0;
#define CHECK(c)                                                                   \
    do {                                                                           \
        if (!(c)) {                                                                \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                            \
        }                                                                          \
    } while (0)

namespace {

const char* kGoldenCareful =
    "{\n"
    "  \"mcpServers\": {\n"
    "    \"sonora\": {\n"
    "      \"command\": \"/opt/sonora/sonora-agent-tools\",\n"
    "      \"args\": [\"--schemas\", \"/opt/sonora/ssp/v1\", \"--profile\", \"careful\"],\n"
    "      \"env\": {\n"
    "        \"SONORA_AGENT_TOKEN\": \"<your-launch-token-here>\"\n"
    "      }\n"
    "    }\n"
    "  }\n"
    "}\n";

struct Run {
    int code;
    std::string out, err;
};

Run run(const std::vector<std::string>& args) {
    std::ostringstream o, e;
    const int code = run_print_mcp_config(args, "/opt/sonora/sonora-agent-tools",
                                          "/opt/sonora/ssp/v1", o, e);
    return {code, o.str(), e.str()};
}

void test_golden() {
    for (const char* client : {"claude", "katana"}) {
        const Run r = run({"--print-mcp-config", client});
        CHECK(r.code == 0);
        CHECK(r.out == kGoldenCareful);
        sonora::json::Value v;
        sonora::json::Error err;
        CHECK(sonora::json::parse(r.out, v, err));
        const auto* s = v.find("mcpServers");
        CHECK(s && s->find("sonora"));
    }
}

void test_passthrough() {
    const Run r = run({"--print-mcp-config", "katana", "--mode", "review", "--profile", "full"});
    CHECK(r.code == 0);
    sonora::json::Value v;
    sonora::json::Error err;
    CHECK(sonora::json::parse(r.out, v, err));
    const auto& a = v.find("mcpServers")->find("sonora")->find("args")->items();
    const std::vector<std::string> want = {"--schemas", "/opt/sonora/ssp/v1", "--mode",
                                           "review",    "--profile",          "full"};
    CHECK(a.size() == want.size());
    for (std::size_t i = 0; i < a.size() && i < want.size(); ++i) CHECK(a[i].text() == want[i]);
    CHECK(run({"--print-mcp-config", "claude", "--mode", "bogus"}).code == 2);
    CHECK(run({"--print-mcp-config", "claude", "--profile", "root"}).code == 2);
}

void test_token_never_from_env() {
    setenv("SONORA_AGENT_TOKEN", "s3cret-token-0123456789abcdef0123456789", 1);
    const Run r = run({"--print-mcp-config", "claude"});
    CHECK(r.out.find("s3cret") == std::string::npos);
    CHECK(r.err.find("s3cret") == std::string::npos);
    CHECK(r.out.find(kTokenPlaceholder) != std::string::npos);
    unsetenv("SONORA_AGENT_TOKEN");
}

void test_stderr_hint() {
    const Run c = run({"--print-mcp-config", "claude"});
    CHECK(c.err.find("--allowedTools 'mcp__sonora__*'") != std::string::npos);
    CHECK(c.err.find("--strict-mcp-config") != std::string::npos);
    const Run k = run({"--print-mcp-config", "katana"});
    CHECK(k.err.empty());
}

void test_unknown_client() {
    const Run r = run({"--print-mcp-config", "gemini"});
    CHECK(r.code == 2);
    CHECK(r.out.empty());
    CHECK(r.err.find("unknown client") != std::string::npos);
    CHECK(run({"--print-mcp-config"}).code == 2);
}

void test_unresolved_and_no_files() {
    CHECK(!render_mcp_config("claude", {}, "", "/x").ok);
    CHECK(!render_mcp_config("claude", {}, "/bin/x", "").ok);
    const fs::path tmp = fs::temp_directory_path() / "sonora_cfg_test_dir";
    fs::remove_all(tmp);
    fs::create_directory(tmp);
    const fs::path before = fs::current_path();
    fs::current_path(tmp);
    run({"--print-mcp-config", "claude"});
    run({"--print-mcp-config", "nobody"});
    CHECK(fs::is_empty(tmp));
    fs::current_path(before);
    fs::remove_all(tmp);
}

}  // namespace

int main() {
    test_golden();
    test_passthrough();
    test_token_never_from_env();
    test_stderr_hint();
    test_unknown_client();
    test_unresolved_and_no_files();
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    return failures ? 1 : 0;
}
