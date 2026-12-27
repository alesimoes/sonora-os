// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/transformer.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/math.h"
#include "sonora/dsp/transformer.h"
#include "sonora/native/processor_base.h"
#include "transformer_core.h"

namespace sonora::native {

namespace {

using namespace transformer;

const char* const kCoreNames[] = {"small", "line input", "large"};

const char* const kKnees[] = {"hard", "soft"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"drive", "Drive", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 6.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"core", "Core", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 1.0f, 0.0f, false, true, false, "%.0f", kCoreNames, 3},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"knee", "Saturation", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, true, false, "%.0f", kKnees, 2},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.transformer", "AS Transformer", "Distortion", 1, kParams, kParamCount, 1, 2, false};

// What the editor draws (ui_hints.h): the input and output levels (the live
// dot on the transfer curve), the static transfer curve and the harmonics
// bars; the host's control thread writes both from the ResponseModel
// (ADR-0272), never process().
const MeterDecl kMeters[] = {kInputMeter, kOutputMeter};
const CurveDecl kCurves[] = {
    {"transfer", "Transfer curve", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 6.0f},
    {"harmonics", "Harmonics 2 to 8", "harmonic", "dB", 7, false, 2.0f, 8.0f, -90.0f, 0.0f},
};
const ParamHint kHints[] = {
    {"drive", "Core", Widget::Knob, "transfer"},
    {"core", "Core", Widget::Choice, "transfer"},
    {"knee", "Core", Widget::Choice, "transfer"},
    {"mix", "Output", Widget::Knob, "transfer"},
    {"output", "Output", Widget::Knob, "transfer"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, kCurves, 2};

class Transformer final : public ProcessorBase {
public:
    Transformer() : ProcessorBase(kDesc) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return transformer_response(); }

protected:
    bool on_prepare() override {
        long c = std::lround(value(kCore));
        c = c < 0 ? 0 : (c > 2 ? 2 : c);
        const dsp::TransformerCircuit ckt = transformer_core::circuit();
        if (!stage_.prepare(sample_rate(), channels(), ckt, transformer_core::core_params(kCores[c], transformer_core::r_parallel(), value(kKnee) >= 0.5f), 1)) return false;
        for (auto* v : {&drive_, &inv_drive_, &post_, &mix_}) v->assign(max_frames(), 0.0);
        for (std::uint32_t ch = 0; ch < 2; ++ch) {
            x_[ch].assign(max_frames(), 0.0);
            y_[ch].assign(max_frames(), 0.0);
        }
        set_latency(0);
        return true;
    }

    void on_reset() noexcept override { stage_.reset(); }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        auto gains = [frames](ParamSmoother& sm, double* dst) noexcept {
            if (sm.moving()) {
                for (std::uint32_t k = 0; k < frames; ++k) dst[k] = dsp::db_to_gain(sm.next());
            } else {
                const double g = dsp::db_to_gain(sm.next());
                for (std::uint32_t k = 0; k < frames; ++k) dst[k] = g;
            }
        };
        gains(smoother(kDrive), drive_.data());
        gains(smoother(kOutput), post_.data());
        for (std::uint32_t k = 0; k < frames; ++k) inv_drive_[k] = post_[k] / drive_[k];

        // At 100 % and not moving the path is the circuit's alone, to the bit.
        const bool mixed = smoother(kMix).moving() || smoother(kMix).current() != 100.0;
        if (mixed)
            for (std::uint32_t k = 0; k < frames; ++k) mix_[k] = 0.01 * smoother(kMix).next();

        const std::uint32_t chs = channels();
        const double* ip[2] = {x_[0].data(), x_[1].data()};
        double* op[2] = {y_[0].data(), y_[1].data()};
        for (std::uint32_t c = 0; c < chs; ++c)
            for (std::uint32_t k = 0; k < frames; ++k) x_[c][k] = static_cast<double>(in[c][k]) * drive_[k];
        stage_.process_block(ip, op, frames, nullptr, 1);
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (mixed) {
                // The dry signal at the stage's own scale, so one gain ends both;
                // the stage has no latency.
                for (std::uint32_t k = 0; k < frames; ++k) y_[c][k] = x_[c][k] + mix_[k] * (y_[c][k] - x_[c][k]);
            }
            for (std::uint32_t k = 0; k < frames; ++k) out[c][k] = static_cast<float>(y_[c][k] * inv_drive_[k]);
        }
    }

private:
    dsp::OutputStage stage_;
    std::vector<double> x_[2], y_[2], drive_, inv_drive_, post_, mix_;
};

}  // namespace

std::unique_ptr<Processor> make_transformer() { return std::make_unique<Transformer>(); }

}  // namespace sonora::native
