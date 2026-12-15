// SPDX-License-Identifier: GPL-3.0-or-later
#include "gl_synth.h"

#include <algorithm>
#include <cmath>

#include "sonora/pluck/pluck_string.h"

namespace sonora::analyze::guitar_layer {

namespace {

constexpr double kFadeS = 0.005;
constexpr double kVoiceGain = 0.3;
constexpr double kPalmDarkening = 0.3;

void play_voice(const api::LayerNote& n, const api::LayerVoice& v, const api::LayerSettings& s, double rate,
                double gain, std::vector<float>& out) {
    pluck::StringSpec spec;
    spec.hz = v.hz;
    const bool palm = n.articulation == api::LayerArticulation::PalmMute;
    spec.t60_s = open_t60(v.hz, s.decay) / (palm ? kPalmDecayDivisor : 1.0);
    spec.brightness = palm ? s.pluck * kPalmDarkening : s.pluck;
    spec.gain = gain;
    pluck::PluckString string;
    if (!string.start(spec, rate, voice_seed(n.start, v.semitone))) return;
    const std::size_t start = std::size_t(n.start);
    const std::size_t held = std::size_t(n.end - n.start);
    const std::size_t tail = std::size_t(std::lround(kTailS * rate));
    const std::size_t fade = std::max<std::size_t>(1, std::size_t(std::lround(kFadeS * rate)));
    const std::size_t total = std::min(held + tail, out.size() - std::min(out.size(), start));
    for (std::size_t i = 0; i < total; ++i) {
        if (i == held) string.damp(kReleaseT60S);
        double y = string.tick();
        if (i + fade > held + tail) y *= double(held + tail - i) / double(fade);
        out[start + i] += static_cast<float>(y);
    }
}

}  // namespace

double open_t60(double hz, double decay) {
    // Low strings ring longer than high ones; the setting scales both.
    return (0.6 + 2.4 * std::clamp(decay, 0.0, 1.0)) * std::pow(110.0 / hz, 0.3);
}

std::uint64_t voice_seed(std::int64_t start, int semitone) {
    return std::uint64_t(start) * 0x9E3779B97F4A7C15ull ^ std::uint64_t(semitone + 64) * 0xC2B2AE3D27D4EB4Full;
}

std::vector<float> synthesize_layer(const api::LayerAnalysis& a) {
    std::vector<float> out(std::size_t(std::max<std::int64_t>(0, a.length)), 0.0f);
    for (const api::LayerNote& n : a.notes) {
        if (n.muted || n.voices.empty()) continue;
        // Voices share the level of one string, so a chord is not louder than a note.
        const double gain = kVoiceGain / std::sqrt(double(n.voices.size()));
        for (const api::LayerVoice& v : n.voices) play_voice(n, v, a.settings, a.sample_rate, gain, out);
    }
    return out;
}

}  // namespace sonora::analyze::guitar_layer
