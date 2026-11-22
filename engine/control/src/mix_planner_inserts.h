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

constexpr std::size_t kNoStep = static_cast<std::size_t>(-1);   // the strip already exists

// An AddInsert of `proc` in slot 0 of the strip `target` (an aux bus id, or
// kMasterOutput for the Master), needing the step `needs_step` that creates
// it (kNoStep for the Master, which the plan does not create). False, with a PlanNote and no step, when `catalog` cannot resolve the
// processor's URI. Takes ids from `next`. ADR-0252.
bool add_bus_insert(model::Plan& plan, std::size_t needs_step, model::Id target,
                    const ProcessorSetting& proc, model::Id& next, const PluginCatalog& catalog,
                    const std::string& subject);

// Builds one aux into `plan`: AddBus, an AddSend per member, then the
// processor. `next` is the planner's id counter, carried across calls.
struct AuxBuilder {
    const model::Snapshot& at;
    model::Plan& plan;
    model::Id& next;
    std::vector<ParallelSuggestion>& suggestions;
    const PluginCatalog* catalog;   // null: NativeSuiteCatalog

    void add(const std::string& bus_name, const std::vector<const model::TrackEdit*>& members,
             float send_db, const std::string& why, ProcessorSetting proc);
    // The same, with one send level per member (`levels_db` parallel to
    // `members`): per-piece sends of the ambience and parallel planners.
    void add_levels(const std::string& bus_name, const std::vector<const model::TrackEdit*>& members,
                    const std::vector<float>& levels_db, const std::string& why,
                    ProcessorSetting proc);
};

}  // namespace sonora::planner_detail
