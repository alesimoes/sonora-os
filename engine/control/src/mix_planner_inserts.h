// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the parallel and the reverb/delay planners share: an aux bus, the
// sends to it, and the processor that goes on it. Private to the module.
#pragma once

#include <string>
#include <vector>

#include "sonora/mix_planner.h"

namespace sonora::planner_detail {

std::string num(double v, const char* fmt = "%.1f");
std::string describe(const ProcessorSetting& p);
const model::Bus* find_bus_named(const model::EditState& e, const std::string& name);

enum class InsertMode {
    Note,   // the processor is a PlanNote and a suggestion only
    Step,   // the processor is an AddInsert step after the bus
};

// Builds one aux into `plan`: AddBus, an AddSend per member, then the
// processor. `next` is the planner's id counter, carried across calls.
struct AuxBuilder {
    const model::Snapshot& at;
    model::Plan& plan;
    model::Id& next;
    std::vector<ParallelSuggestion>& suggestions;

    void add(const std::string& bus_name, const std::vector<const model::TrackEdit*>& members,
             float send_db, const std::string& why, ProcessorSetting proc, InsertMode mode);
};

}  // namespace sonora::planner_detail
