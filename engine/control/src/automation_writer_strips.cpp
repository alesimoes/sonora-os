// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rides of an aux return and of the Master (ADR-0027 §10) as a pass's
// writes, filed under the strip key the audio thread stamped them with.
#include <algorithm>
#include <cmath>

#include "sonora/automation_writer.h"
#include "sonora/plan_strip_lanes.h"

namespace sonora {

const model::AutomationLane* strip_lane(const model::Snapshot& doc, model::Id id,
                                        model::AutomationParam param, bool& found) {
    model::AutomationLane which;
    which.param = param;
    found = false;
    if (id == model::kMasterOutput) {
        found = true;
        return model::find_lane(doc.edit->master_automation, which);
    }
    for (const model::Bus& b : doc.edit->buses) {
        if (b.id != id) continue;
        found = true;
        return model::find_lane(b.automation, which);
    }
    return nullptr;
}

bool strip_pass_write(const AutomationWrite& w, const model::Snapshot& doc, PassWrite& p) {
    if ((w.param & kWriteStripFlag) == 0) return false;
    const auto param = static_cast<uint32_t>(w.param & ~kWriteStripFlag & 0xFFu);
    if (param != kStripVolume || !std::isfinite(w.value)) return false;
    bool found = false;
    strip_lane(doc, w.track_id, model::AutomationParam::Volume, found);
    if (!found) return false;
    p = PassWrite{};
    p.track = w.track_id;
    p.param = model::AutomationParam::Volume;
    p.frame = static_cast<model::Frames>(w.frame);
    p.frames = w.frames;
    // The volume's offset in dB, as its lane holds it (ADR-0373).
    p.value = std::clamp(w.value, model::kMinOffsetDb, model::kMaxOffsetDb);
    return true;
}

}  // namespace sonora
