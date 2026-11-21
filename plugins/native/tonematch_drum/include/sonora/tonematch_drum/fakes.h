// SPDX-License-Identifier: GPL-3.0-or-later
//
// Fakes for the Tone Match Drum contract (ADR-0325 §7): a valid state, voice
// and card block that slices D1-D4 build against before a fit exists. The
// hashes are made up and point at no file; no weights, no audio. The voice
// is a plausible kick (one body mode, a sub, a click band), not any record.
#pragma once

#include "sonora/tonematch/fakes.h"
#include "sonora/tonematch_drum/card_drum.h"
#include "sonora/tonematch_drum/plugin_state.h"
#include "sonora/tonematch_drum/voice_asset.h"

namespace sonora::tonematch_drum::fakes {

using tonematch::fakes::fake_sha;

inline VoiceAsset fake_voice_asset() {
    VoiceAsset a;
    a.sha256 = fake_sha('d');
    a.relative_path = voice_json_relative_path(a.sha256);
    a.wav_sha256 = fake_sha('e');
    a.wav_relative_path = voice_wav_relative_path(a.wav_sha256);
    return a;
}

inline VoiceParams fake_voice(DrumClass cls = DrumClass::Kick) {
    VoiceParams v;
    v.cls = cls;
    v.length_s = cls == DrumClass::Kick ? 0.6f : 0.4f;
    if (cls == DrumClass::Kick)
        v.modes = {{52.0f, 1.0f, 180.0f}, {88.0f, 0.4f, 90.0f}};
    else
        v.modes = {{196.0f, 1.0f, 120.0f}, {330.0f, 0.5f, 160.0f}, {512.0f, 0.3f, 140.0f}};
    v.noise = cls == DrumClass::Kick ? VoiceNoise{2000.0f, 6000.0f, -24.0f, 12.0f}
                                     : VoiceNoise{2000.0f, 10000.0f, -9.0f, 150.0f};
    v.transient = {-6.0f, 3.0f};
    v.wav_sha256 = fake_sha('e');
    return v;
}

// A fitted state: Shape moved, a Timbre model, no Voice (the D0 default).
inline PluginState fake_state(DrumClass cls = DrumClass::Kick) {
    PluginState s = default_state(cls);
    s.has_timbre = true;
    s.timbre = tonematch::fakes::fake_asset();
    s.params[static_cast<std::size_t>(Param::TransientAttackDb)] = 4.5f;
    s.params[static_cast<std::size_t>(Param::CompRatio)] = 4.0f;
    s.params[static_cast<std::size_t>(Param::Eq1GainDb)] = 3.0f;
    return s;
}

inline DrumBlock fake_drum_block(tonematch::Mode mode = tonematch::Mode::Isolated) {
    DrumBlock d;
    d.hits_used = kDefaultCleanHits;
    if (mode == tonematch::Mode::Mix) d.separators = {{"hpss", "own"}};
    return d;
}

}  // namespace sonora::tonematch_drum::fakes
