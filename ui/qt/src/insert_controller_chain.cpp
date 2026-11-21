// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the Tone Match window needs of the insert chains (ADR-0309): which
// slots are free, how an operation names the track, and the catalog's
// plugin by its exact id. The chain itself is a Compound the window builds
// and submits, so it is one undo step.
#include "insert_controller.h"

namespace sonora::ui {

std::vector<uint8_t> InsertController::free_slots(int t) const {
    std::vector<uint8_t> out;
    if (track(t) == nullptr) return out;
    for (int s = 0; s < static_cast<int>(model::kInsertSlots); ++s)
        if (insert_at(t, s) == nullptr) out.push_back(static_cast<uint8_t>(s));
    return out;
}

model::Id InsertController::track_op_id(int t) const {
    return track(t) == nullptr ? model::Id{0} : strip_id(t);
}

bool InsertController::find_plugin_by_id(const std::string& id, model::PluginRef& ref,
                                         std::vector<std::string>& keys) const {
    for (const auto& p : catalog_.plugins) {
        if (p.id != id) continue;
        ref.format = p.format == api::PluginFormat::Vst3 ? model::PluginFormat::Vst3 : model::PluginFormat::Lv2;
        ref.id = p.id;
        ref.name = p.name;
        ref.version = p.version;
        keys.clear();
        for (const auto& q : p.params) keys.push_back(q.key);
        return true;
    }
    return false;
}

}  // namespace sonora::ui
