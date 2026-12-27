// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/model/input_stage.h"

#include <algorithm>
#include <cmath>

namespace sonora::model {

InputStage clamp_input_stage(InputStage s) {
    if (!std::isfinite(s.trim_db)) s.trim_db = 0.0f;
    const double steps = std::round(static_cast<double>(s.trim_db) / kTrimStepDb);
    const double db = std::round(steps * kTrimStepDb * 100.0) / 100.0;
    s.trim_db = std::min(kTrimMaxDb, std::max(kTrimMinDb, static_cast<float>(db)));
    // -0 would be written as a trim that is not there.
    if (s.trim_db == 0.0f) s.trim_db = 0.0f;
    return s;
}

std::string input_stage_problem(const InputStage& s) {
    if (!(s.trim_db >= kTrimMinDb && s.trim_db <= kTrimMaxDb)) {
        return "must be from " + std::to_string(static_cast<int>(kTrimMinDb)) + " to " +
               std::to_string(static_cast<int>(kTrimMaxDb)) + " dB";
    }
    return {};
}

}  // namespace sonora::model
