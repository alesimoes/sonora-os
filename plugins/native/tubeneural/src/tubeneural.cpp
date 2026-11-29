// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Tube Drive (neural), tubeneural.h. The audio thread sums the input
// to mono under the input gain, runs the owned amp (the network and its
// resamplers) and mixes against the input delayed by the latency: nothing
// there allocates, locks or waits. The capture is parsed once, when the
// processor is made, and handed to the amp in prepare(), never in render().
#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

#include "sonora/ampcab/nam_file.h"
#include "sonora/dsp/math.h"
#include "sonora/native/amp.h"
#include "sonora/native/tubeneural.h"

namespace sonora::native {

namespace {

using namespace tubeneural;

// Input stops at +12 dB: with a full-scale source that is already 12 dB past
// the level the network was trained to (ADR-0322, signals up to 0 dBFS).
const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input", "Input", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 50.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
};

// State version 1: the first. The capture is part of the plugin, not state.
const Descriptor kDesc = {
    "org.sonora.tubeneural", "Sonora Tube Drive (neural)", "Distortion", 1, kParams, kParamCount, 1, 2, false};

const MeterDecl kMeters[kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    // 1: the network is heard. 0: it did not load here and the input passes.
    {"model", "Model loaded", "", MeterKind::Other, 0.0f, 1.0f},
};
const ParamHint kHints[] = {
    {"input", "Drive", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, kMeterCount, nullptr, 0};

const char* const kPlayingText = "model";

class TubeNeuralImpl final : public TubeNeural {
public:
    TubeNeuralImpl() : TubeNeural(kDesc), amp_(make_amp()) {
        // The amp runs at unity, and without its loudness trim: the network
        // was fitted to the tube stage's own level (auto level on).
        amp_->set_param(amp::kNormalise, 0.0f);
        std::string error;
        parsed_ = ampcab::parse_nam(capture_bytes(), &model_, &error);
        text_ = parsed_ ? "the model loads when the plugin is started" : "model not loaded: " + error;
        publish_levels(kMeterIn, kMeterOut);
    }

    const UiHints* ui_hints() const noexcept override { return &kUi; }

    Status status() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        Status s;
        s.loaded = loaded_.load(std::memory_order_relaxed);
        const amp::Status a = amp_->status();
        s.p999_us = a.p999_us;
        s.max_us = a.max_us;
        s.text = text_;
        return s;
    }

    void set_budget(Budget budget) override {
        std::lock_guard<std::mutex> lock(mutex_);
        amp_->set_budget(amp::Budget{budget.p999_us * amp::kBudgetScale, budget.max_us * amp::kBudgetScale});
    }

protected:
    bool on_prepare() override {
        std::lock_guard<std::mutex> lock(mutex_);
        // Handed over before the amp's prepare(), which builds and times it
        // at the session's rate and starts with it in place: no fade-in, and
        // a refusal at the last prepare() (a busy machine) is tried again.
        std::string refusal;
        if (parsed_ && !amp_->status().loaded) amp_->load_nam(model_, refusal);
        if (!amp_->prepare(sample_rate(), max_frames(), 1)) return false;
        const bool loaded = amp_->status().loaded;
        loaded_.store(loaded, std::memory_order_relaxed);
        if (loaded) {
            text_ = kPlayingText;
        } else if (parsed_) {
            const std::string why = amp_->notice().empty() ? refusal : amp_->notice();
            text_ = "model not loaded, the input passes: " + (why.empty() ? std::string("no reason given") : why);
        }
        const std::uint32_t latency = amp_->latency();
        mono_.assign(max_frames(), 0.0f);
        dry_len_ = latency + 1;
        dry_.assign(static_cast<std::size_t>(channels()) * dry_len_, 0.0f);
        dry_pos_ = 0;
        set_latency(latency);
        return true;
    }

    void on_reset() noexcept override {
        amp_->reset();
        std::fill(dry_.begin(), dry_.end(), 0.0f);
        dry_pos_ = 0;
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterModel, loaded_.load(std::memory_order_relaxed) ? 1.0f : 0.0f);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const float inv_chs = 1.0f / static_cast<float>(chs);
        for (std::uint32_t i = 0; i < frames; ++i) {
            float s = 0.0f;
            for (std::uint32_t c = 0; c < chs; ++c) s += in[c][i];
            mono_[i] = static_cast<float>(s * inv_chs * dsp::db_to_gain(smoother(kInput).next()));
        }

        float* m = mono_.data();
        const float* mono_in[1] = {m};
        float* mono_out[1] = {m};
        amp_->process(AudioBuffers{mono_in, mono_out, nullptr, 1, 0, frames}, nullptr, 0, Transport{});

        // Not loaded here: each channel's own input passes, not the mono sum.
        const bool net = loaded_.load(std::memory_order_relaxed);
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double og = dsp::db_to_gain(smoother(kOutput).next());
            const double mx = smoother(kMix).next() * 0.01;
            const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
            for (std::uint32_t c = 0; c < chs; ++c) {
                float* line = dry_.data() + static_cast<std::size_t>(c) * dry_len_;
                line[dry_pos_] = in[c][i];
                const double dry = line[read];
                const double wet = net ? static_cast<double>(m[i]) : dry;
                out[c][i] = static_cast<float>(og * ((1.0 - mx) * dry + mx * wet));
            }
            dry_pos_ = read;
        }
    }

private:
    std::unique_ptr<Amp> amp_;

    mutable std::mutex mutex_;  // control threads only; never taken by render()
    ampcab::NamModel model_;
    bool parsed_ = false;
    std::string text_;

    std::atomic<bool> loaded_{false};  // prepare() -> on_publish()

    // Audio thread.
    std::vector<float> mono_;  // [max_frames]
    std::vector<float> dry_;   // [channel][dry_len_], the input delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
};

}  // namespace

std::unique_ptr<TubeNeural> make_tubeneural() { return std::make_unique<TubeNeuralImpl>(); }

}  // namespace sonora::native
