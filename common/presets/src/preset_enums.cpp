// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstddef>

#include "sonora/presets/preset.h"

namespace sonora::presets {
namespace {

template <typename E, std::size_t N>
bool lookup(const char* const (&names)[N], const std::string& s, E& out) {
    for (std::size_t i = 0; i < N; ++i) {
        if (s == names[i]) {
            out = static_cast<E>(i);
            return true;
        }
    }
    return false;
}

// Indexed by the enum's value; the order is the wire contract.
const char* const kFamilies[] = {"guitar", "drums", "vocal_seat", "vocal_harmony", "mix",
                                 "master"};
const char* const kGainClasses[] = {"clean", "edge", "crunch", "high_gain"};
const char* const kRoles[] = {"amp", "cabinet", "amp_cabinet"};
const char* const kSources[] = {"factory", "user", "agent"};

}  // namespace

const char* to_string(Family f) { return kFamilies[static_cast<int>(f)]; }
const char* to_string(GainClass g) { return kGainClasses[static_cast<int>(g)]; }
const char* to_string(NeuralRole r) { return kRoles[static_cast<int>(r)]; }
const char* to_string(Source s) { return kSources[static_cast<int>(s)]; }

bool family_from(const std::string& s, Family& out) { return lookup(kFamilies, s, out); }
bool gain_class_from(const std::string& s, GainClass& out) {
    return lookup(kGainClasses, s, out);
}
bool neural_role_from(const std::string& s, NeuralRole& out) { return lookup(kRoles, s, out); }
bool source_from(const std::string& s, Source& out) { return lookup(kSources, s, out); }

const std::vector<Family>& all_families() {
    static const std::vector<Family> all = {Family::Guitar, Family::Drums,
                                            Family::VocalSeat, Family::VocalHarmony,
                                            Family::Mix, Family::Master};
    return all;
}

}  // namespace sonora::presets
