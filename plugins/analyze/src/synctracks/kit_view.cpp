// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/kit_view.h"

#include <algorithm>

namespace sonora::analyze::synctracks {

KitView make_kit_view(const std::vector<UnitSpec>& units, std::size_t kit,
                      const std::vector<std::pair<std::uint64_t, std::string>>& track_names) {
    KitView v;
    const bool split = kit < units.size() && units[kit].track_ids.size() > 1;
    v.kit = split ? kit : units.size();
    for (std::size_t i = 0; i < units.size(); ++i) {
        v.first.push_back(v.unit_of.size());
        if (i != v.kit) {
            v.unit_of.push_back(i);
            v.names.push_back(units[i].name);
            continue;
        }
        const std::vector<std::uint64_t>& ids = units[i].track_ids;
        for (std::size_t k = 0; k < ids.size(); ++k) {
            std::string name = units[i].name + " #" + std::to_string(k + 1);
            for (const auto& tn : track_names)
                if (tn.first == ids[k] && !tn.second.empty()) name = tn.second;
            v.unit_of.push_back(i);
            v.names.push_back(std::move(name));
        }
    }
    return v;
}

bool mic_features(Members& members, const UnitFeaturesOf& features, std::vector<UnitFeatures>& out) {
    out.assign(members.size(), UnitFeatures{});
    // Swapped in and out, not copied: a five-minute mic is 58 MB.
    Members one(1);
    for (std::size_t k = 0; k < members.size(); ++k) {
        one[0].swap(members[k]);
        const bool ok = features(one, out[k]);
        members[k].swap(one[0]);
        if (!ok) return false;
    }
    return true;
}

std::vector<UnitFeatures> view_features(const KitView& v, const std::vector<UnitFeatures>& f,
                                        std::vector<UnitFeatures>&& mics) {
    std::vector<UnitFeatures> out;
    out.reserve(v.unit_of.size());
    for (std::size_t i = 0; i < f.size(); ++i) {
        if (i != v.kit) {
            out.push_back(f[i]);
            continue;
        }
        for (UnitFeatures& m : mics) out.push_back(std::move(m));
    }
    return out;
}

std::size_t view_entry(const KitView& v, const std::vector<UnitSpec>& units, std::size_t unit, const std::string& track) {
    if (unit >= v.first.size()) return v.unit_of.size();
    if (unit != v.kit) return v.first[unit];
    const std::vector<std::uint64_t>& ids = units[unit].track_ids;
    for (std::size_t k = 0; k < ids.size(); ++k)
        if (std::to_string(ids[k]) == track) return v.first[unit] + k;
    return v.first[unit];
}

std::vector<std::size_t> view_units(const KitView& v, const std::vector<std::size_t>& entries) {
    std::vector<std::size_t> out;
    for (std::size_t e : entries)
        if (e < v.unit_of.size()) out.push_back(v.unit_of[e]);
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

std::string kit_search_hint() { return "; with Align drums, choose a kit track as the reference"; }

}  // namespace sonora::analyze::synctracks
