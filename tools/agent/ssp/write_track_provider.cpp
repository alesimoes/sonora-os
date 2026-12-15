// SPDX-License-Identifier: GPL-3.0-or-later
#include "write_track_provider.h"

#include <algorithm>
#include <cstdlib>

#include "refusal.h"
#include "write_mix_ops.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

namespace sonora::agent::ssp {
namespace {

using Planner = TrackPlan (*)(const PlanInput&);

struct Entry {
    const char* tool;
    Planner plan;
};

const Entry kTools[] = {
    {"track.add", plan_track_add},         {"track.reorder", plan_track_reorder},
    {"strip.rename", plan_strip_rename},   {"strip.colour", plan_strip_colour},
    {"group.set", plan_group_set},         {"vca.set", plan_vca_set},
    {"folder.set", plan_folder_set},
    {"folder.move", plan_folder_move},
    // The mixer, insert, send, bus and routing tools (write_mix_ops.h).
    {"strip.set", plan_strip_set},         {"bus.add", plan_bus_add},
    {"aux.add", plan_bus_add},             {"bus.set", plan_bus_set},
    {"bus.remove", plan_bus_remove},       {"send.add", plan_send_add},
    {"send.set", plan_send_set},           {"send.remove", plan_send_remove},
    {"route.set_output", plan_route_set_output},
    {"route.set_hardware", plan_route_set_hardware},
    {"monitor.set", plan_monitor_set},     {"insert.move", plan_insert_move},
    {"insert.bypass", plan_insert_bypass}, {"insert.active", plan_insert_active},
    {"insert.remove", plan_insert_remove}, {"insert.key", plan_insert_key},
    {"insert.set_params", plan_insert_set_params},
    {"insert.add", plan_insert_add},       {"insert.replace", plan_insert_replace},
    {"insert.state", plan_insert_state},
};

const Planner* planner_of(const std::string& tool) {
    for (const Entry& e : kTools)
        if (tool == e.tool) return &e.plan;
    return nullptr;
}

ToolResult refused(const char* word, std::string message) {
    ToolResult r;
    r.is_error = true;
    r.word = word;
    r.message = std::move(message);
    return r;
}

// "id 9 is already taken (new ids start at 31)": the staged file does not
// carry the live id counter, so the engine says where new ids start.
model::Id taken_until(const std::string& message) {
    const std::string key = "new ids start at ";
    const std::size_t at = message.find(key);
    if (at == std::string::npos) return 0;
    return static_cast<model::Id>(std::strtoull(message.c_str() + at + key.size(), nullptr, 10));
}

}  // namespace

std::vector<ToolSpec> WriteTrackProvider::tools() const {
    std::vector<ToolSpec> out;
    for (const Entry& e : kTools)
        if (const ToolSpec* s = catalog_.find(e.tool)) out.push_back(*s);
    return out;
}

ToolResult WriteTrackProvider::stage(const std::string& tool, const json::Value& args,
                                     model::Id floor, bool may_retry) {
    std::string bytes;
    ToolResult refusal;
    if (!session_.read(bytes, refusal)) return refusal;
    model::Loaded loaded;
    model::LoadError error;
    if (!model::deserialize(bytes, loaded, error))
        return refused(kWordEngineLost, "the staged session does not read: " + error.text());

    const json::Value* reason = args.find("reason");
    const PlanInput in{loaded.snapshot, args, std::max(loaded.snapshot.next_id, floor)};
    const TrackPlan plan = (*planner_of(tool))(in);
    if (!plan.ok()) return refused(kWordInvalidArguments, plan.refusal);

    std::vector<std::string> members;
    for (const model::Operation& op : plan.ops) {
        std::string member, why;
        if (!model::encode_operation(op, member, why))
            return refused(kWordInvalidArguments, "cannot encode the change: " + why);
        members.push_back(std::move(member));
    }
    ToolResult result = session_.apply(tool, reason ? reason->text() : std::string(), members);
    if (result.is_error && may_retry) {
        const model::Id start = taken_until(result.message);
        if (start > in.next_id) return stage(tool, args, start, false);
    }
    return result;
}

ToolResult WriteTrackProvider::call(const std::string& tool, const json::Value& args,
                                    const CallContext&) {
    if (!planner_of(tool))
        return refused(api::kAgentPolicy,
                       std::string(api::kAgentPolicy) + ": " + tool + " is not served here");
    return stage(tool, args, 0, true);
}

}  // namespace sonora::agent::ssp
