// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/balance_sources.h"

#include <algorithm>
#include <cstddef>

namespace sonora {

BalanceFeeders master_feeders(const model::Snapshot& doc, uint32_t engine_tracks,
                              uint32_t engine_buses) {
    BalanceFeeders out;
    if (!doc.edit) return out;
    const std::size_t buses = std::min<std::size_t>(doc.edit->buses.size(), engine_buses);
    for (std::size_t i = 0; i < buses; ++i) {
        const model::Bus& b = doc.edit->buses[i];
        if (b.output != model::kMasterOutput || b.hardware != model::kNoHardwareOut) continue;
        out.list.push_back({{TapSource::Bus, static_cast<uint32_t>(i)}, b.id});
    }
    const std::size_t tracks = std::min<std::size_t>(doc.edit->tracks.size(), engine_tracks);
    for (std::size_t i = 0; i < tracks; ++i) {
        const auto& t = doc.edit->tracks[i];
        if (!t || t->kind == model::TrackKind::Midi || t->output != model::kMasterOutput) continue;
        out.list.push_back({{TapSource::Track, static_cast<uint32_t>(i)}, t->id});
    }
    if (out.list.size() >= BalanceTap::kSlots) {
        out.list.clear();
        out.too_many = true;
    }
    return out;
}

}  // namespace sonora
