// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's saved state (sonora/tonematch_drum/plugin_state.h) on
// the processor, and the editor's stage strip. Control threads only.
#include "tonematch_drum_impl.h"

namespace sonora::native::tonematch_drum {

tmd::PluginState TonematchDrumImpl::params_state() const {
    tmd::PluginState s = tmd::default_state(cls_);
    for (std::size_t i = 0; i < tmd::kParamCount; ++i) s.params[i] = param(static_cast<std::uint32_t>(i + 1));
    return s;
}

tmd::PluginState TonematchDrumImpl::capture_state() const {
    std::lock_guard<std::mutex> lock(load_mutex_);
    tmd::PluginState s = params_state();
    s.has_timbre = has_timbre_;
    s.timbre = timbre_;
    s.has_voice = has_voice_;
    s.voice = voice_;
    return s;
}

TonematchDrum::LoadResult TonematchDrumImpl::apply_state(const tmd::PluginState& state,
                                                         const std::string& session_dir, std::string& message) {
    // Parameters first: "timbre_variant" decides which network the load
    // below selects, and the owner's Shape plays whatever the asset does.
    for (std::size_t i = 0; i < tmd::kParamCount; ++i) set_param(static_cast<std::uint32_t>(i + 1), state.params[i]);
    {
        std::lock_guard<std::mutex> lock(load_mutex_);
        cls_ = state.cls;
        has_timbre_ = state.has_timbre;
        timbre_ = state.timbre;
        // Kept so the state round-trips; never played (kVoiceAvailable).
        has_voice_ = state.has_voice;
        voice_ = state.voice;
    }
    return load_timbre(state, session_dir, message);
}

std::vector<tmd::StageStatus> TonematchDrumImpl::stages() const {
    const tmd::PluginState s = capture_state();
    std::vector<tmd::StageStatus> out = tmd::stage_report(s);
    const Status st = status();
    tmd::StageStatus& timbre = out[1];
    if (st.playing != Variant::None) {
        // A network loaded outside a state (the analyzer's Verify, tests).
        timbre.active = true;
        timbre.reason.clear();
    } else if (s.has_timbre && s.at(tmd::Param::TimbreVariant) >= 1.0f) {
        // The state names a model that is not heard: missing, corrupt or
        // over class E; the held notice says which.
        timbre.active = false;
        timbre.reason = st.text;
    }
    return out;
}

}  // namespace sonora::native::tonematch_drum
