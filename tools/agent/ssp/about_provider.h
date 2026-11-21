// SPDX-License-Identifier: GPL-3.0-or-later
//
// ssp://about: which protocol this server speaks, so a client can check the
// major before it calls anything (ADR-0337 versioning).
#pragma once

#include "tool_provider.h"

namespace sonora::agent::ssp {

inline constexpr const char* kProtocol = "ssp/1";
inline constexpr const char* kServerName = "sonora-agent-tools";

class AboutProvider final : public ToolProvider {
public:
    std::vector<ToolSpec> tools() const override { return {}; }
    std::vector<ResourceSpec> resources() const override {
        return {ResourceSpec{"ssp://about", "about",
                             "Protocol name and version this server speaks",
                             "application/json"}};
    }
    ToolResult call(const std::string&, const json::Value&,
                    const CallContext&) override {
        return ToolResult{true, "unknown-tool", "about has no tools", {}};
    }
    bool read(const std::string& uri, json::Value& out, std::string& error) override {
        if (uri != "ssp://about") {
            error = "unknown resource";
            return false;
        }
        out = json::Value::object();
        out.set("protocol", json::Value::string(kProtocol));
        out.set("server", json::Value::string(kServerName));
        return true;
    }
};

}  // namespace sonora::agent::ssp
