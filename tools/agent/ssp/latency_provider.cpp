// SPDX-License-Identifier: GPL-3.0-or-later
#include "latency_provider.h"

#include <utility>

#include "refusal.h"

namespace sonora::agent::ssp {

namespace {

constexpr const char* kTool = "latency.report";

}  // namespace

bool latency_report_data(const std::string& message, json::Value& data, ToolResult& refusal) {
    json::Error error;
    if (!json::parse(message, data, error) || !data.is_object()) {
        refusal.is_error = true;
        refusal.word = kWordEngineLost;
        refusal.message = "the engine's latency report does not parse";
        return false;
    }
    return true;
}

std::vector<ToolSpec> LatencyProvider::tools() const {
    std::vector<ToolSpec> out;
    if (const ToolSpec* s = catalog_.find(kTool)) {
        ToolSpec spec = *s;
        // The id the gate checks: the engine's command, never the schema's.
        spec.command = kTool;
        out.push_back(std::move(spec));
    }
    return out;
}

ToolResult LatencyProvider::call(const std::string& tool, const json::Value&, const CallContext&) {
    if (tool != kTool) {
        ToolResult r;
        r.is_error = true;
        r.word = kWordInvalidArguments;
        r.message = tool + " is not served here";
        return r;
    }
    ToolResult r = session_.command(tool, kTool, "", "read the delay compensation");
    if (r.is_error) return r;
    const json::Value* message = r.data.find("message");
    json::Value report;
    ToolResult refusal;
    if (message == nullptr || !message->is_string() ||
        !latency_report_data(message->text(), report, refusal)) {
        if (refusal.word.empty()) {
            refusal.is_error = true;
            refusal.word = kWordEngineLost;
            refusal.message = "the engine sent no latency report";
        }
        return refusal;
    }
    ToolResult out;
    out.data = std::move(report);
    return out;
}

}  // namespace sonora::agent::ssp
