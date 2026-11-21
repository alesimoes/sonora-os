// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's audio thread (tonematch_drum.h): mono sum, input gain,
// the Aligned look-ahead, Shape, the owned amp (Timbre and its hand-over),
// the trim EQ, then output and mix against the input delayed by the
// latency. Nothing here allocates, locks or waits.
#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "tonematch_drum_impl.h"

namespace sonora::native {

namespace {

using namespace tonematch_drum;
using P = ::sonora::tonematch_drum::Param;

const char* const kOffOn[] = {"off", "on"};
const char* const kPolarity[] = {"normal", "inverted"};
const char* const kVariants[] = {"off", "auto", "feather", "eco"};

// Ids, ranges and defaults are the contract's (sonora/tonematch_drum/
// plugin_state.h, ADR-0325 §3); test_native_tonematch_drum_rt holds them
// equal. Shape's controls ramp inside the natives they drive (shape.h);
// the Voice controls are inert until slice D4 (ADR-0327 §3), so they are
// state, not automation.
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input_db", "Input", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"shape_amount", "Shape", Unit::None, Taper::Linear, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.2f", nullptr, 0},
    {"gate_threshold_db", "Gate", Unit::Decibel, Taper::Linear, -96.0f, 0.0f, -96.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"gate_range_db", "Gate range", Unit::Decibel, Taper::Linear, -80.0f, 0.0f, -80.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"gate_release_ms", "Gate release", Unit::Milliseconds, Taper::Log, 1.0f, 2000.0f, 100.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"transient_attack_db", "Attack", Unit::Decibel, Taper::Linear, -15.0f, 15.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"transient_sustain_db", "Sustain", Unit::Decibel, Taper::Linear, -15.0f, 15.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"comp_threshold_db", "Threshold", Unit::Decibel, Taper::Linear, -60.0f, 0.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"comp_ratio", "Ratio", Unit::Ratio, Taper::Log, 1.0f, 20.0f, 1.0f, 20.0f, true, false, false, "%.1f:1", nullptr, 0},
    {"comp_attack_ms", "Comp attack", Unit::Milliseconds, Taper::Log, 0.05f, 300.0f, 10.0f, 20.0f, true, false, false, "%.2f ms", nullptr, 0},
    {"comp_release_ms", "Comp release", Unit::Milliseconds, Taper::Log, 5.0f, 3000.0f, 150.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"eq1_freq_hz", "Bell 1", Unit::Hertz, Taper::Log, 20.0f, 20000.0f, 60.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"eq1_gain_db", "Bell 1 gain", Unit::Decibel, Taper::Linear, -18.0f, 18.0f, 0.0f, 50.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"eq2_freq_hz", "Bell 2", Unit::Hertz, Taper::Log, 20.0f, 20000.0f, 400.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"eq2_gain_db", "Bell 2 gain", Unit::Decibel, Taper::Linear, -18.0f, 18.0f, 0.0f, 50.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"eq3_freq_hz", "Bell 3", Unit::Hertz, Taper::Log, 20.0f, 20000.0f, 2500.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"eq3_gain_db", "Bell 3 gain", Unit::Decibel, Taper::Linear, -18.0f, 18.0f, 0.0f, 50.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"eq4_freq_hz", "Bell 4", Unit::Hertz, Taper::Log, 20.0f, 20000.0f, 8000.0f, 50.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"eq4_gain_db", "Bell 4 gain", Unit::Decibel, Taper::Linear, -18.0f, 18.0f, 0.0f, 50.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"sat_drive_db", "Drive", Unit::Decibel, Taper::Linear, 0.0f, 36.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    // Which network: read when a model loads or the plugin is prepared, a
    // control-thread choice (a reload), so it is not automatable.
    {"timbre_variant", "Timbre", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 1.0f, 0.0f, false, false, false, "%.0f", kVariants, 4},
    {"voice_blend", "Voice", Unit::None, Taper::Linear, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.2f", nullptr, 0},
    {"voice_sensitivity", "Voice sensitivity", Unit::None, Taper::Linear, 0.0f, 1.0f, 0.5f, 0.0f, false, false, false, "%.2f", nullptr, 0},
    {"voice_delay_ms", "Voice delay", Unit::Milliseconds, Taper::Linear, -5.0f, 5.0f, 0.0f, 0.0f, false, false, false, "%.2f ms", nullptr, 0},
    {"voice_polarity", "Voice polarity", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kPolarity, 2},
    // The look-ahead changes the latency, so the host re-prepares.
    {"aligned", "Aligned", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kOffOn, 2},
    {"trim_low_db", "Low", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"trim_low_mid_db", "Low mid", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"trim_high_mid_db", "High mid", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"trim_high_db", "High", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"output_db", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::None, Taper::Linear, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.2f", nullptr, 0},
};

// State version 1: the first. The Timbre model is the file slot's state.
const Descriptor kDesc = {"org.sonora.tonematch_drum", "Sonora Tone Match Drum", "Dynamics", 1, kParams, kParamCount,
                          1, 2, false};

constexpr std::uint32_t kTrim[TrimEq::kBands] = {index_of(P::TrimLowDb), index_of(P::TrimLowMidDb),
                                                 index_of(P::TrimHighMidDb), index_of(P::TrimHighDb)};
constexpr P kBellHz[4] = {P::Eq1FreqHz, P::Eq2FreqHz, P::Eq3FreqHz, P::Eq4FreqHz};
constexpr P kBellDb[4] = {P::Eq1GainDb, P::Eq2GainDb, P::Eq3GainDb, P::Eq4GainDb};

}  // namespace

namespace tonematch_drum {

TonematchDrumImpl::TonematchDrumImpl() : TonematchDrum(kDesc), amp_(make_amp()) {
    // The amp runs at unity: Tone Match Drum's controls are the ones heard.
    // Normalisation off: the fit already sits at the reference's level.
    amp_->set_param(amp::kNormalise, 0.0f);
}

ShapeControls TonematchDrumImpl::shape_controls() const noexcept {
    auto v = [this](P p) { return value(index_of(p)); };
    ShapeControls c;
    c.gate_threshold_db = v(P::GateThresholdDb);
    c.gate_range_db = v(P::GateRangeDb);
    c.gate_release_ms = v(P::GateReleaseMs);
    c.transient_attack_db = v(P::TransientAttackDb);
    c.transient_sustain_db = v(P::TransientSustainDb);
    c.comp_threshold_db = v(P::CompThresholdDb);
    c.comp_ratio = v(P::CompRatio);
    c.comp_attack_ms = v(P::CompAttackMs);
    c.comp_release_ms = v(P::CompReleaseMs);
    c.sat_drive_db = v(P::SatDriveDb);
    return c;
}

void TonematchDrumImpl::jump_stages() noexcept {
    ShapeControls c = shape_controls();
    for (int b = 0; b < 4; ++b) {
        c.bell_hz[b] = value(index_of(kBellHz[b]));
        c.bell_db[b] = value(index_of(kBellDb[b]));
    }
    shape_.jump(c);
    for (int b = 0; b < TrimEq::kBands; ++b) eq_.jump(b, value(kTrim[b]));
}

void TonematchDrumImpl::on_reset() noexcept {
    amp_->reset();
    shape_.reset();
    eq_.reset();
    jump_stages();
    std::fill(ahead_.begin(), ahead_.end(), 0.0f);
    std::fill(dry_.begin(), dry_.end(), 0.0f);
    ahead_pos_ = dry_pos_ = 0;
}

void TonematchDrumImpl::render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                               std::uint32_t frames) noexcept {
    const std::uint32_t chs = channels();
    const float inv_chs = 1.0f / static_cast<float>(chs);
    ParamSmoother& input = smoother(index_of(P::InputDb));
    for (std::uint32_t i = 0; i < frames; ++i) {
        float s = 0.0f;
        for (std::uint32_t c = 0; c < chs; ++c) s += in[c][i];
        const float x = static_cast<float>(s * inv_chs * dsp::db_to_gain(input.next()));
        // The Aligned look-ahead delays the whole wet path (Voice, when it
        // lands, reads the undelayed input); the dry line below matches.
        ahead_[ahead_pos_] = x;
        const std::uint32_t read = ahead_pos_ + 1 == ahead_len_ ? 0 : ahead_pos_ + 1;
        mono_[i] = ahead_[read];
        ahead_pos_ = read;
    }

    ShapeControls c = shape_controls();
    for (int b = 0; b < 4; ++b) {
        c.bell_hz[b] = static_cast<float>(smoother(index_of(kBellHz[b])).advance(frames));
        c.bell_db[b] = static_cast<float>(smoother(index_of(kBellDb[b])).advance(frames));
    }
    ParamSmoother& amount = smoother(index_of(P::ShapeAmount));
    const double a0 = amount.current();
    const double a1 = amount.advance(frames);
    float* m = mono_.data();
    shape_.process(m, frames, c, a0, a1);

    const float* mono_in[1] = {m};
    float* mono_out[1] = {m};
    amp_->process(AudioBuffers{mono_in, mono_out, nullptr, 1, 0, frames}, nullptr, 0, Transport{});

    for (int b = 0; b < TrimEq::kBands; ++b) eq_.target(b, smoother(kTrim[b]).advance(frames), frames);

    ParamSmoother& output = smoother(index_of(P::OutputDb));
    ParamSmoother& mix = smoother(index_of(P::Mix));
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double y = eq_.tick(m[i]);
        const double og = dsp::db_to_gain(output.next());
        const double mx = mix.next();
        const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
        for (std::uint32_t ch = 0; ch < chs; ++ch) {
            float* line = dry_.data() + static_cast<std::size_t>(ch) * dry_len_;
            line[dry_pos_] = in[ch][i];
            out[ch][i] = static_cast<float>(og * ((1.0 - mx) * line[read] + mx * y));
        }
        dry_pos_ = read;
    }
}

}  // namespace tonematch_drum

std::unique_ptr<TonematchDrum> make_tonematch_drum() {
    return std::make_unique<tonematch_drum::TonematchDrumImpl>();
}

}  // namespace sonora::native
