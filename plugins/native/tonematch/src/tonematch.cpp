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
const Descriptor kDesc = {"org.sonora.tonematch", "AS Tone Match", "Amp", 1, kParams, kParamCount, 1, 2, false};

// The one thing the panel must say: nothing here is a model until one is
// loaded, and a unit that silently passes its input reads as a working one.
const MeterDecl kMeters[] = {{"no_model", "No model loaded", "", MeterKind::Other, 0.0f, 1.0f}};
const UiHints kUi = {nullptr, 0, kMeters, 1, nullptr, 0};

}  // namespace

namespace tonematch {

TonematchImpl::TonematchImpl() : Tonematch(kDesc), amp_(make_amp()), cab_(make_cab()) {
    // The amp runs at unity: Tone Match's own controls are the ones heard.
    // Normalisation off: the fit already sits at the reference's level.
    amp_->set_param(amp::kNormalise, 0.0f);
    publish_levels(kNoSlot, kNoSlot);
}

const UiHints* TonematchImpl::ui_hints() const noexcept { return &kUi; }

void TonematchImpl::on_publish(Telemetry& telemetry) noexcept {
    telemetry.meter(0, heard_.load(std::memory_order_relaxed) ? 0.0f : 1.0f);
}

namespace {
constexpr std::uint32_t kBands[TrimEq::kBands] = {kEqLow, kEqLowMid, kEqHighMid, kEqHigh};
}  // namespace

void TonematchImpl::jump_eq() noexcept {
    for (int b = 0; b < TrimEq::kBands; ++b) {
        eq_.jump(b, value(kBands[b]));
        for (auto& e : pass_eq_) e.jump(b, value(kBands[b]));
    }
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
        if (kBands[b] != index) continue;
        eq_.jump(b, value(index));
        for (auto& e : pass_eq_) e.jump(b, value(index));
    }
}

void TonematchImpl::on_reset() noexcept {
    amp_->reset();
    cab_->reset();
    gate_.reset();
    eq_.reset();
    for (auto& g : pass_gate_) g.reset();
    for (auto& e : pass_eq_) e.reset();
    jump_eq();
    std::fill(dry_.begin(), dry_.end(), 0.0f);
    std::fill(pass_line_.begin(), pass_line_.end(), 0.0f);
    dry_pos_ = 0;
    pass_ = heard_.load(std::memory_order_relaxed) ? 0.0 : 1.0;
}

void TonematchImpl::render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                           std::uint32_t frames) noexcept {
    const std::uint32_t chs = channels();
    const float inv_chs = 1.0f / static_cast<float>(chs);
    const std::size_t stride = max_frames();
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double threshold = smoother(kGate).next();
        const double gain = dsp::db_to_gain(smoother(kInput).next());
        float s = 0.0f;
        for (std::uint32_t c = 0; c < chs; ++c) {
            s += in[c][i];
            // The same gate and gain on the channel alone, for when no model
            // is heard (pass_).
            pass_in_[c * stride + i] = static_cast<float>(pass_gate_[c].tick(in[c][i], threshold) * gain);
        }
        mono_[i] = static_cast<float>(gate_.tick(s * inv_chs, threshold) * gain);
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

    for (int b = 0; b < TrimEq::kBands; ++b) {
        const double db = smoother(kBands[b]).advance(frames);
        eq_.target(b, db, frames);
        for (std::uint32_t c = 0; c < chs; ++c) pass_eq_[c].target(b, db, frames);
    }

    // No model: nothing is summed. A stereo track came out mono here (the
    // audit of 2026-12-27: the output was exactly the mono sum of the input).
    const double pass_target = heard_.load(std::memory_order_relaxed) ? 0.0 : 1.0;
    for (std::uint32_t i = 0; i < frames; ++i) {
        const double y = eq_.tick(wet[i]);
        const double og = dsp::db_to_gain(smoother(kOutput).next());
        const double mx = smoother(kMix).next();
        if (pass_ < pass_target) pass_ = std::min(pass_target, pass_ + pass_step_);
        else if (pass_ > pass_target) pass_ = std::max(pass_target, pass_ - pass_step_);
        const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
        for (std::uint32_t c = 0; c < chs; ++c) {
            float* line = dry_.data() + static_cast<std::size_t>(c) * dry_len_;
            line[dry_pos_] = in[c][i];
            float* pass_line = pass_line_.data() + static_cast<std::size_t>(c) * dry_len_;
            pass_line[dry_pos_] = pass_in_[c * stride + i];
            // Run every sample, heard or not, so its state is current when a
            // model leaves.
            const double own = pass_eq_[c].tick(pass_line[read]);
            // The ends are exact: with a model the samples are the model's to
            // the bit, with none they are the channel's own.
            const double processed = pass_ <= 0.0 ? y : (pass_ >= 1.0 ? own : y + pass_ * (own - y));
            out[c][i] = static_cast<float>(og * ((1.0 - mx) * line[read] + mx * processed));
        }
        dry_pos_ = read;
    }
}

}  // namespace tonematch

std::unique_ptr<Tonematch> make_tonematch() { return std::make_unique<tonematch::TonematchImpl>(); }

}  // namespace sonora::native
