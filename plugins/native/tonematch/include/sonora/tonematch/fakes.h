// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the Tone Match contract (ADR-0323): a valid asset, state and
// card block that slices N1-N3 build against before a real fit exists. The
// hashes are made up and point at no file; no weights, no audio.
#pragma once

#include <string>

#include "sonora/tonematch/card_tonematch.h"
#include "sonora/tonematch/model_asset.h"
#include "sonora/tonematch/plugin_state.h"

namespace sonora::tonematch::fakes {

inline std::string fake_sha(char c) { return std::string(64, c); }

inline ToneModelAsset fake_asset(bool with_eco = true) {
    ToneModelAsset a;
    a.sha256 = fake_sha('a');
    a.relative_path = model_relative_path(a.sha256);
    if (with_eco) {
        a.eco_sha256 = fake_sha('b');
        a.eco_relative_path = model_relative_path(a.eco_sha256);
    }
    return a;
}

inline PluginState fake_state() {
    PluginState s = default_state();
    s.has_model = true;
    s.model = fake_asset();
    s.params[static_cast<std::size_t>(Param::InputDb)] = 3.5f;
    s.params[static_cast<std::size_t>(Param::EqHighDb)] = -1.25f;
    return s;
}

// A valid block per mode, at the mode's ceiling tier.
inline TonematchBlock fake_block(Mode mode = Mode::Isolated) {
    TonematchBlock b;
    b.mode = mode;
    b.reference_sha256 = fake_sha('c');
    b.di_take_id = "take-7";
    b.region_start_s = 12.0f;
    b.region_end_s = 32.0f;
    b.base_model_id = "base-crunch-feather-v1";
    if (mode == Mode::Mix) {
        b.separator_id = "hpss";
        b.separator_licence = "own";
    }
    b.baseline_score = 0.41f;
    b.scores = {{"esr", 0.015f}, {"spectrum_db", 0.4f}, {"crest_db", 0.3f}};
    b.tier = ceiling(mode);
    b.eco_variant_sha256 = fake_sha('b');
    return b;
}

}  // namespace sonora::tonematch::fakes
