// SPDX-License-Identifier: GPL-3.0-or-later
#include "render_provider.h"

#include <chrono>
#include <utility>

#include <sonora/api/agent_policy.h>
#include <sonora/api/subset_render.h>

namespace sonora::agent::ssp {

namespace {

constexpr const char* kTools[] = {"render.subset", "render.solo"};

bool is_render_tool(const std::string& tool) { return tool == kTools[0] || tool == kTools[1]; }

ToolResult refuse(const std::string& why) {
    ToolResult r;
    r.is_error = true;
    r.word = api::kAgentPolicy;
    r.message = std::string(api::kAgentPolicy) + ": " + why;
    return r;
}

bool range_arg(const json::Value& args, double& start, double& end) {
    const json::Value* r = args.find("range");
    if (r == nullptr || !r->is_object()) return false;
    const json::Value* s = r->find("start_s");
    const json::Value* e = r->find("end_s");
    return s != nullptr && e != nullptr && s->to_double(start) && e->to_double(end);
}

}  // namespace

bool render_command_argument(const std::string& tool, const json::Value& args,
                             const std::string& name, std::string& argument, std::string& why) {
    api::SubsetRenderArgs a;
    a.name = name;
    if (!range_arg(args, a.start_s, a.end_s)) {
        why = tool + ": range needs start_s and end_s";
        return false;
    }
    if (tool == "render.subset") {
        const json::Value* strips = args.find("strips");
        if (strips == nullptr || !strips->is_array()) {
            why = tool + ": strips must be a list of strip ids";
            return false;
        }
        for (const json::Value& s : strips->items()) {
            if (s.is_string()) a.strips.push_back(s.text());
        }
    } else if (tool == "render.solo") {
        const json::Value* strip = args.find("strip");
        if (strip != nullptr && strip->is_string()) a.strips.push_back(strip->text());
        const json::Value* room = args.find("include_room");
        // Absent: the strip's own contribution, the shared room left out.
        const bool include_room = room != nullptr && room->is_bool() && room->as_bool();
        a.sends = include_room ? api::SubsetRenderSends::Include : api::SubsetRenderSends::Private;
    } else {
        why = tool + " is not a render tool";
        return false;
    }
    argument = api::format_subset_render_argument(a);
    // The engine's own parser judges it; refusing here names the field first.
    api::SubsetRenderArgs check;
    if (!api::parse_subset_render_argument(argument, check, why)) {
        why = tool + ": " + why;
        return false;
    }
    return true;
}

std::vector<ToolSpec> RenderProvider::tools() const {
    std::vector<ToolSpec> out;
    for (const char* t : kTools) {
        const ToolSpec* s = catalog_.find(t);
        if (!s) continue;
        ToolSpec spec = *s;
        // The id the gate checks: the contract's, never the schema's.
        spec.command = api::kCommandRenderSubset;
        out.push_back(std::move(spec));
    }
    return out;
}

std::string RenderProvider::next_name() {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch())
                        .count();
    return "render-" + std::to_string(ms) + "-" + std::to_string(++count_);
}

ToolResult RenderProvider::call(const std::string& tool, const json::Value& args, const CallContext&) {
    if (!is_render_tool(tool)) return refuse(tool + " is not served here");
    const std::string name = next_name();
    std::string argument, why;
    if (!render_command_argument(tool, args, name, argument, why)) return refuse(why);
    ToolResult r = session_.command(tool, api::kCommandRenderSubset, argument, tool);
    if (!r.is_error && r.data.is_object()) {
        r.data.set("render", json::Value::string(name));
        r.data.set("file", json::Value::string("Bounced Files/" + name + ".wav"));
    }
    return r;
}

}  // namespace sonora::agent::ssp
