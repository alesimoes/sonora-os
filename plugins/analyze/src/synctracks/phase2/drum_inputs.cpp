// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/drum_inputs.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace sonora::analyze::synctracks::phase2 {

std::vector<UnitSpec> per_track_specs(const std::vector<UnitSpec>& units, const TrackNameOf& name_of) {
    std::vector<UnitSpec> out;
    for (const UnitSpec& u : units)
        for (std::size_t i = 0; i < u.track_ids.size(); ++i) {
            UnitSpec s;
            s.name = u.track_ids.size() == 1 ? u.name : u.name + " #" + std::to_string(i + 1);
            s.track_ids = {u.track_ids[i]};
            if (name_of) {
                const std::string own = name_of(u.track_ids[i]);
                if (!own.empty()) s.name = own;
            }
            out.push_back(std::move(s));
        }
    return out;
}

void kit_as_one_unit(std::vector<UnitSpec>& units, const std::vector<std::uint64_t>& kit_ids) {
    UnitSpec kit;
    kit.name = "Kit";
    for (auto id : kit_ids)
        for (const UnitSpec& u : units)
            if (std::find(u.track_ids.begin(), u.track_ids.end(), id) != u.track_ids.end() &&
                std::find(kit.track_ids.begin(), kit.track_ids.end(), id) == kit.track_ids.end())
                kit.track_ids.push_back(id);
    if (kit.track_ids.empty()) return;
    std::vector<UnitSpec> out;
    std::size_t first = SIZE_MAX;
    for (UnitSpec& u : units) {
        const bool had = std::any_of(u.track_ids.begin(), u.track_ids.end(), [&](std::uint64_t id) {
            return std::find(kit.track_ids.begin(), kit.track_ids.end(), id) != kit.track_ids.end();
        });
        if (had && first == SIZE_MAX) first = out.size();
        u.track_ids.erase(std::remove_if(u.track_ids.begin(), u.track_ids.end(),
                                         [&](std::uint64_t id) {
                                             return std::find(kit.track_ids.begin(), kit.track_ids.end(), id) !=
                                                    kit.track_ids.end();
                                         }),
                          u.track_ids.end());
        if (!u.track_ids.empty()) out.push_back(std::move(u));
    }
    out.insert(out.begin() + std::ptrdiff_t(std::min(first, out.size())), std::move(kit));
    units.swap(out);
}

bool render_drum_inputs(UnitRenderer& renderer, const std::vector<UnitSpec>& units, const std::atomic<bool>* cancel,
                        std::vector<DrumTrackInput>& out, std::string& error, const TrackNameOf& name_of) {
    out.clear();
    for (const UnitSpec& s : per_track_specs(units, name_of)) {
        if (cancel && cancel->load()) return error = "cancelled", false;
        std::vector<std::vector<float>> members;
        if (!renderer.render(s, members, error)) {
            if (error.empty()) error = "phase 2: track " + s.name + " could not be rendered";
            return false;
        }
        DrumTrackInput in;
        in.id = s.track_ids.front();
        in.name = s.name;
        std::size_t n = 0;
        for (const auto& m : members) n = std::max(n, m.size());
        in.audio.assign(n, 0.0f);
        for (const auto& m : members)
            for (std::size_t i = 0; i < m.size(); ++i) in.audio[i] += m[i];
        out.push_back(std::move(in));
    }
    return true;
}

}  // namespace sonora::analyze::synctracks::phase2
