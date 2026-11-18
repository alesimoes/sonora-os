// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Sonora Tuner as a VST3 class, for the session key (ADR-0294). The model
// loads no plugin, so these are constants; the test native_tuner_vst3_key_table
// (plugins/host/tests/check_tuner_vst3.cmake) probes the built bundles and
// fails when one of them moves.
//
// Measured 2026-11-18 with `sonora-plugin-host --probe` on the bundles built
// from main at 673e7ae6c (Linux x86_64, DPF as vendored):
//   stereo vst3:2046504473616C6375744E5361726E53, mono ...4D5361726E53
//   ParamID 1 Bypass (DPF's own), 2 Key (steps 12), 3 Scale (steps 6)
// The ParamID is the parameter table index plus one: DPF puts its bypass
// first. The controller names normalised value k / (steps - 1) with label k
// (Key 9/11 is "A", Scale 2/5 is "minor"), so normalised = plain / max.
#pragma once

#include <cstdint>

namespace sonora::model::tuner_vst3 {

struct TunerClass {
    const char* class_id;   // 32 upper-case hex digits, as PluginRef::id holds it
};

inline constexpr TunerClass kClasses[] = {
    {"2046504473616C6375744E5361726E53"},   // stereo, plugin word "SNtu"
    {"2046504473616C6375744D5361726E53"},   // mono, plugin word "SMtu"
};

inline constexpr std::uint32_t kKeyParamId = 2;
inline constexpr std::uint32_t kScaleParamId = 3;
// The plain maxima (tuner.cpp kParams): tonic 0..11, scale 0..5.
inline constexpr float kKeyMax = 11.0f;
inline constexpr float kScaleMax = 5.0f;

}  // namespace sonora::model::tuner_vst3
