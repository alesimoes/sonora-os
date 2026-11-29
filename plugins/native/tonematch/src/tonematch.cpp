// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match's audio thread (tonematch.h): mono sum, gate, input gain, the
// owned amp (the network and its hand-over), the owned cabinet when the
// switch is on, the trim EQ, then output and mix against the input delayed
// by the latency. Nothing here allocates, locks or waits.
#include <algorithm>
#include <cmath>

#include "sonora/dsp/math.h"
#include "tonematch_impl.h"

namespace sonora::native {

namespace {

using namespace tonematch;

const char* const kOffOn[] = {"off", "on"};
const char* const kVariants[] = {"auto", "model", "eco"};

// Ids, ranges and defaults are the contract's (sonora/tonematch/plugin_state.h,
// ADR-0323 §3); test_native_tonematch_rt holds them equal.
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input_db", "Input", Unit::Decibel, Taper::Linear, -24.0f, 24.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"gate_threshold_db", "Gate", Unit::Decibel, Taper::Linear, -96.0f, 0.0f, -96.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    // Which network: read when a model loads or the plugin is prepared, a
    // control-thread choice (a reload), so it is not automatable.
    {"model_variant", "Model", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, false, false, "%.0f", kVariants, 3},
    // A step of the cabinet in or out: declicked by the base, not smoothed.
    {"cab_ir", "Cab IR", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f", kOffOn, 2},
    {"eq_low_db", "Low", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"eq_low_mid_db", "Low mid", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"eq_high_mid_db", "High mid", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"eq_high_db", "High", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"output_db", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::None, Taper::Linear, 0.0f, 1.0f, 1.0f, 20.0f, true, false, false, "%.2f", nullptr, 0},
};

// State version 1: the first. The model is the file slot's state.
const Descriptor kDesc = {"org.sonora.tonematch", "Sonora Tone Match", "Amp", 1, kParams, kParamCount, 1, 2, false};

}  // namespace

namespace tonematch {

TonematchImpl::TonematchImpl() : Tonematch(kDesc), amp_(make_amp()), cab_(make_cab()) {
    // The amp runs at unity: Tone Match's own controls are the ones heard.
    // Normalisation off: the fit already sits at the reference's level.
    amp_->set_param(amp::kNormalise, 0.0f);
}

namespace {
constexpr std::uint32_t kBands[TrimEq::kBands] = {kEqLow, kEqLowMid, kEqHighMid, kEqHigh};
}  // namespace

void TonematchImpl::jump_eq() noexcept {
    for (int b = 0; b < TrimEq::kBands; ++b) eq_.jump(b, value(kBands[b]));
}

// A value set while nothing ramps (a host's value before the first block, a
// restored state) jumps its smoother (ProcessorBase::apply_value). The EQ's
// own coefficient ramp jumps with it: left to the next block's target() it
// swept from flat to the setting over that block, so an instance started
// with a setting did not sound like one reset at it
// (native_format_options_lv2_tonematch).
void TonematchImpl::on_param(std::uint32_t index, bool jump) noexcept {
    if (!jump) return;
    for (int b = 0; b < TrimEq::kBands; ++b) {
        if (kBands[b] == index) eq_.jump(b, value(index));
    }
}

void TonematchImpl::on_reset() noexcept {
    amp_->reset();
    cab_->reset();
    gate_.reset();
    eq_.reset();
    jump_eq();
    std::fill(dry_.begin(), dry_.end(), 0.0f);
    dry_pos_ = 0;
}

void TonematchImpl::render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                           std::uint32_t frames) noexcept {
    const std::uint32_t chs = channels();
    const float inv_chs = 1.0f / static_cast<float>(chs);
    for (std::uint32_t i = 0; i < frames; ++i) {
        float s = 0.0f;
        for (std::uint32_t c = 0; c < chs; ++c) s += in[c][i];
        const float g = gate_.tick(s * inv_chs, smoother(kGate).next());
        mono_[i] = static_cast<float>(g * dsp::db_to_gain(smoother(kInput).next()));
    }

    float* m = mono_.data();
    const float* mono_in[1] = {m};
    float* mono_out[1] = {m};
    amp_->process(AudioBuffers{mono_in, mono_out, nullptr, 1, 0, frames}, nullptr, 0, Transport{});

    // The cabinet runs whenever a response is loaded, so its convolution
    // state is current when the switch brings it in (the base declicks the
    // step).
    const float* wet = m;
    if (has_ir_.load(std::memory_order_acquire)) {
        float* cabbed[1] = {cabbed_.data()};
        cab_->process(AudioBuffers{mono_in, cabbed, nullptr, 1, 0, frames}, nullptr, 0, Transport{});
        if (value(kCabIr) >= 0.5f) wet = cabbed_.data();
    }

    for (int b = 0; b < TrimEq::kBands; ++b) eq_.target(b, smoother(kBands[b]).advance(frames), frames);

    for (std::uint32_t i = 0; i < frames; ++i) {
        const double y = eq_.tick(wet[i]);
        const double og = dsp::db_to_gain(smoother(kOutput).next());
        const double mx = smoother(kMix).next();
        const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
        for (std::uint32_t c = 0; c < chs; ++c) {
            float* line = dry_.data() + static_cast<std::size_t>(c) * dry_len_;
            line[dry_pos_] = in[c][i];
            out[c][i] = static_cast<float>(og * ((1.0 - mx) * line[read] + mx * y));
        }
        dry_pos_ = read;
    }
}

}  // namespace tonematch

std::unique_ptr<Tonematch> make_tonematch() { return std::make_unique<tonematch::TonematchImpl>(); }

}  // namespace sonora::native
