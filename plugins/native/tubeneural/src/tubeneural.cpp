// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Neural Tube, tubeneural.h. The audio thread puts each channel under
// the input gain through its own owned amp (the network and its resamplers)
// and mixes against the input delayed by the latency: nothing there
// allocates, locks or waits. The capture is parsed once, when the processor
// is made, and handed to the amps in prepare(), never in render().
#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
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
    "org.sonora.tubeneural", "AS Neural Tube", "Distortion", 1, kParams, kParamCount, 1, 2, false};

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
    TubeNeuralImpl() : TubeNeural(kDesc) {
        for (auto& a : amp_) {
            a = make_amp();
            // The amp runs at unity, and without its loudness trim: the network
            // was fitted to the tube stage's own level (auto level on).
            a->set_param(amp::kNormalise, 0.0f);
        }
        auto model = std::make_shared<ampcab::NamModel>();
        std::string error;
        parsed_ = ampcab::parse_nam(capture_bytes(), model.get(), &error);
        model_ = std::move(model);
        text_ = parsed_ ? "the model loads when the plugin is started" : "model not loaded: " + error;
        publish_levels(kMeterIn, kMeterOut);
    }

    const UiHints* ui_hints() const noexcept override { return &kUi; }

    Status status() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        Status s;
        s.loaded = loaded_.load(std::memory_order_relaxed);
        // What a block costs here: every channel's network.
        for (std::uint32_t c = 0; c < nets_; ++c) {
            const amp::Status a = amp_[c]->status();
            s.p999_us += a.p999_us;
            s.max_us += a.max_us;
        }
        s.text = text_;
        return s;
    }

    void set_budget(Budget budget) override {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& a : amp_)
            a->set_budget(amp::Budget{budget.p999_us * amp::kBudgetScale, budget.max_us * amp::kBudgetScale});
    }

protected:
    bool on_prepare() override {
        std::lock_guard<std::mutex> lock(mutex_);
        // Handed over before each amp's prepare(), which builds and times it
        // at the session's rate and starts with it in place: no fade-in, and
        // a refusal at the last prepare() (a busy machine) is tried again.
        const std::uint32_t chs = channels();
        bool loaded = parsed_;
        std::string why;
        for (std::uint32_t c = 0; c < chs; ++c) {
            std::string refusal;
            if (parsed_ && !amp_[c]->status().loaded) amp_[c]->load_capture(source(), refusal);
            if (!amp_[c]->prepare(sample_rate(), max_frames(), 1)) return false;
            if (amp_[c]->status().loaded) continue;
            // One channel without its network is the plugin without it: a
            // stereo pair half driven is not a sound anyone asked for.
            loaded = false;
            if (why.empty()) why = amp_[c]->notice().empty() ? refusal : amp_[c]->notice();
        }
        nets_ = chs;
        loaded_.store(loaded, std::memory_order_relaxed);
        if (loaded) {
            text_ = kPlayingText;
        } else if (parsed_) {
            text_ = "model not loaded, the input passes: " + (why.empty() ? std::string("no reason given") : why);
        }
        // The same capture at the same rate on every channel: one latency.
        const std::uint32_t latency = amp_[0]->latency();
        gain_.assign(max_frames(), 1.0);
        for (std::uint32_t c = 0; c < chs; ++c) net_[c].assign(max_frames(), 0.0f);
        dry_len_ = latency + 1;
        dry_.assign(static_cast<std::size_t>(chs) * dry_len_, 0.0f);
        dry_pos_ = 0;
        set_latency(latency);
        return true;
    }

    void on_reset() noexcept override {
        for (std::uint32_t c = 0; c < nets_; ++c) amp_[c]->reset();
        std::fill(dry_.begin(), dry_.end(), 0.0f);
        dry_pos_ = 0;
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterModel, loaded_.load(std::memory_order_relaxed) ? 1.0f : 0.0f);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        // One gain ramp for every channel: the smoother advances once a sample.
        for (std::uint32_t i = 0; i < frames; ++i) gain_[i] = dsp::db_to_gain(smoother(kInput).next());
        for (std::uint32_t c = 0; c < chs; ++c) {
            float* x = net_[c].data();
            for (std::uint32_t i = 0; i < frames; ++i) x[i] = static_cast<float>(in[c][i] * gain_[i]);
            const float* net_in[1] = {x};
            float* net_out[1] = {x};
            amp_[c]->process(AudioBuffers{net_in, net_out, nullptr, 1, 0, frames}, nullptr, 0, Transport{});
        }

        // Not loaded here: each channel's own input passes.
        const bool net = loaded_.load(std::memory_order_relaxed);
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double og = dsp::db_to_gain(smoother(kOutput).next());
            const double mx = smoother(kMix).next() * 0.01;
            const std::uint32_t read = dry_pos_ + 1 == dry_len_ ? 0 : dry_pos_ + 1;
            for (std::uint32_t c = 0; c < chs; ++c) {
                float* line = dry_.data() + static_cast<std::size_t>(c) * dry_len_;
                line[dry_pos_] = in[c][i];
                const double dry = line[read];
                const double wet = net ? static_cast<double>(net_[c][i]) : dry;
                out[c][i] = static_cast<float>(og * ((1.0 - mx) * dry + mx * wet));
            }
            dry_pos_ = read;
        }
    }

private:
    // The capture as the amps take it: the network's idle output taken off
    // (amp.h, CaptureSource::remove_idle), so silence in is silence out.
    amp::CaptureSource source() const {
        amp::CaptureSource src;
        const std::shared_ptr<const ampcab::NamModel> model = model_;
        src.make = [model](std::string* error) { return amp::make_neural_model(*model, error); };
        src.rate = model->sample_rate;
        src.has_loudness = model->has_loudness;
        src.loudness_db = model->loudness_db;
        src.remove_idle = true;
        return src;
    }

    static constexpr std::uint32_t kMaxChannels = 2;
    // One network a channel (tubeneural.h); only the first channels() run.
    std::unique_ptr<Amp> amp_[kMaxChannels];

    mutable std::mutex mutex_;  // control threads only; never taken by render()
    std::shared_ptr<const ampcab::NamModel> model_;
    bool parsed_ = false;
    std::string text_;
    std::uint32_t nets_ = 0;  // the amps prepared; mutex_ for status(), the audio thread reads it in reset()

    std::atomic<bool> loaded_{false};  // prepare() -> on_publish()

    // Audio thread.
    std::vector<double> gain_;              // [max_frames], the input gain per sample
    std::vector<float> net_[kMaxChannels];  // [max_frames], a channel through its network
    std::vector<float> dry_;                // [channel][dry_len_], the input delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
};

}  // namespace

std::unique_ptr<TubeNeural> make_tubeneural() { return std::make_unique<TubeNeuralImpl>(); }

}  // namespace sonora::native
