// SPDX-License-Identifier: GPL-3.0-or-later
//
// The space library (plan ai.mix_space section 1) and the mapping of a style
// onto Sonora Reverb's parameters (plugins/native/reverb/src/reverb.cpp).
//
// Values follow the dense rock/metal anatomy of the plan's research notes:
// plates around 1.2-2.0 s with a pre-delay that keeps the attack dry, halls
// longer and darker, short rooms gated, every return high-passed so the low
// end stays on the dry tracks.
#include "sonora/mix_space_plan.h"

#include <algorithm>

namespace sonora {

namespace {

std::vector<SpaceStyle> table() {
    using K = SpaceKind;
    //       id               name             decay pre   size  low    high    width wet    gated  kind
    return {{"tight_room", "Tight Room", 0.6, 5.0, 0.25, 250.0, 9000.0, 0.8, -16.0, true, K::Other},
            {"slap_and_echo", "Slap and Echo", 0.8, 90.0, 0.3, 300.0, 6000.0, 0.7, -20.0, false,
             K::Other},
            {"warm_plate", "Warm Plate", 1.6, 25.0, 0.5, 200.0, 7000.0, 1.0, -18.0, false, K::Plate},
            {"wide_hall", "Wide Hall", 2.4, 40.0, 0.9, 200.0, 8000.0, 1.0, -20.0, false,
             K::BigSpace},
            {"dark_chamber", "Dark Chamber", 1.4, 20.0, 0.6, 180.0, 5000.0, 0.9, -18.0, false,
             K::BigSpace}};
}

model::ParamValue pv(const char* key, double value) {
    return model::ParamValue{key, static_cast<float>(value)};
}

}  // namespace

std::vector<SpaceStyle> LibrarySpaceStyles::styles() const { return table(); }

bool LibrarySpaceStyles::find(const std::string& id, SpaceStyle& out) const {
    for (const SpaceStyle& s : table())
        if (s.id == id) {
            out = s;
            return true;
        }
    return false;
}

bool space_style_known(const std::string& style_id, const SpaceStyleSource& styles) {
    SpaceStyle ignored;
    return style_id.empty() || styles.find(style_id, ignored);
}

ProcessorSetting space_reverb_setting(const SpaceStyle& style, const SpaceReturn& r) {
    // Ranges are Sonora Reverb's own; the return already passed the limits,
    // this only keeps a parameter inside what the processor accepts.
    return {"urn:sonora:native:reverb",
            "Sonora Reverb",
            {pv("predelay", std::clamp(r.predelay_ms, 0.0, 250.0)),
             pv("decay", std::clamp(r.decay_s, 0.2, 20.0)),
             pv("size", std::clamp(style.size * 100.0, 0.0, 100.0)), pv("diffusion", 70.0),
             pv("high_ratio", 0.5), pv("low_cut", std::clamp(r.low_cut_hz, 20.0, 1000.0)),
             pv("high_cut", std::clamp(style.high_cut_hz, 1000.0, 20000.0)),
             pv("width", std::clamp(r.width * 100.0, 0.0, 100.0)), pv("mix", 100.0)}};
}

}  // namespace sonora
