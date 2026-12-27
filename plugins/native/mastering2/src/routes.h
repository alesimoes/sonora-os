// SPDX-License-Identifier: GPL-3.0-or-later
//
// Which console parameter is which parameter of which stage's processor
// (ADR-0389 section 3). A route takes its unit, range, taper and choices from
// the processor's own table, so the console cannot disagree with the stage;
// only the id, the name and the default are written here.
//
// Append-only, like the table it makes: a new route goes at the end.
#pragma once

#include <cstdint>
#include <memory>

#include "sonora/native/mastering2.h"

namespace sonora::native::mastering2 {

struct Route {
    const char* id;
    const char* name;
    std::uint32_t stage;
    std::uint32_t sub;  // the parameter's index in the stage's processor
    float def;          // NaN: the processor's own default
    // What the stage is sent while only a macro keeps it running, so the macro
    // alone is heard and not the settings of a stage that is off. NaN: as set.
    float neutral;
    std::uint32_t macro = 0;  // kMacro... or 0 for none
    float macro_range = 0.0f;  // added at +100 %
};

extern const Route kRoutes[];
extern const std::uint32_t kRouteCount;

// The processor of a stage, null for the two that have no audio of their own
// (analysis, output). Its fixed settings are made by configure_stage().
std::unique_ptr<Processor> make_stage_processor(std::uint32_t stage);
// The settings the console fixes, the reconfiguring ones by quality. Before
// prepare().
void configure_stage(std::uint32_t stage, Processor& p, bool high);

// Operator-facing stage names, "1 Input" to "14 Output".
extern const char* const kStageNames[kStages];

// The table, built once from the routes and the processors' tables.
const Descriptor& console_descriptor();
const UiHints& console_hints();

}  // namespace sonora::native::mastering2
