// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the server tests: a provider with one read and one write tool,
// a stepped clock, an engine link for the hello gate. No engine, no
// network, no model.
#pragma once

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "../bridge/engine_link.h"
#include "../policy/clock.h"
#include "../ssp/tool_provider.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace sonora::agent::testing {

inline json::Value parse_or_null(const std::string& text) {
    json::Value v;
    json::Error e;
    if (!json::parse(text, v, e)) return json::Value::null();
    return v;
}

inline ssp::ToolSpec spec(std::string name, std::string description, json::Value schema) {
    ssp::ToolSpec s;
    s.name = std::move(name);
    s.description = std::move(description);
    s.input_schema = std::move(schema);
    return s;
}

class FakeProvider final : public ssp::ToolProvider {
public:
    std::vector<std::string> calls;  // tool names that reached the provider
    std::string track_name = "Kick";

    std::vector<ssp::ToolSpec> tools() const override {
        const char* write_schema =
            R"({"type":"object","required":["strip","gain_db"],)"
            R"("additionalProperties":false,"properties":{)"
            R"("strip":{"type":"string","minLength":1},)"
            R"("gain_db":{"type":"number","minimum":-60,"maximum":6}}})";
        return {
            testing::spec("session.read", "Read the staged session",
                          parse_or_null(R"({"type":"object","additionalProperties":false})")),
            testing::spec("strip.set", "Set a strip's gain",
                          parse_or_null(write_schema)),
        };
    }
    std::vector<ssp::ResourceSpec> resources() const override {
        return {ssp::ResourceSpec{"ssp://session", "session", "The session",
                                  "application/json"}};
    }
    ssp::ToolResult call(const std::string& tool, const json::Value&,
                         const ssp::CallContext&) override {
        calls.push_back(tool);
        ssp::ToolResult r;
        r.data = json::Value::object();
        if (tool == "session.read")
            r.data.set("track_name", json::Value::string(track_name));
        else
            r.data.set("staged", json::Value::boolean(true));
        return r;
    }
    bool read(const std::string& uri, json::Value& out, std::string& error) override {
        if (uri != "ssp://session") {
            error = "unknown resource";
            return false;
        }
        out = json::Value::object();
        out.set("revision", json::Value::integer(7));
        return true;
    }
};

class NeverCancelledCtx final : public ssp::CallContext {
public:
    bool cancelled() const override { return false; }
};

class StepClock final : public policy::Clock {
public:
    std::int64_t now = 1000;
    std::int64_t now_ms() const override { return now; }
};

// The hello gate's view only; a request is answered "ok".
class FakeEngine final : public bridge::EngineLink {
public:
    bool up = true;
    bool agent = true;
    int requests = 0;
    bool ensure_connected() override { return up; }
    bool has_capability(std::string_view n) const override {
        return agent && n == bridge::kAgentCapability;
    }
    Reply request(const char*, const std::string&, std::string& text) override {
        ++requests;
        text = "ok";
        return Reply::Ok;
    }
};

}  // namespace sonora::agent::testing
