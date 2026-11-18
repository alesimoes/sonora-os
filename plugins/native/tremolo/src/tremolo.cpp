// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/tremolo.h"

#include <cmath>

#include "sonora/dsp/lfo.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"
#include "tremolo_lfo.h"

namespace sonora::native {

namespace {

using namespace tremolo;

const char* const kModes[] = {"tremolo", "auto-pan"};
const char* const kShapes[] = {"sine", "triangle", "soft square"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kModes, 2},
    {"rate", "Rate", Unit::Hertz, Taper::Log, 0.1f, 20.0f, 4.0f, 20.0f, true, false, false, "%.2f Hz", nullptr, 0},
    {"depth", "Depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"shape", "LFO shape", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, false, false, true, "%.0f", kShapes, 3},
    {"spread", "Stereo spread", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.tremolo", "Sonora Tremolo", "Modulation", 1, kParams, kParamCount, 1, 2, false};

constexpr double kSqrt2 = 1.41421356237309504880;
using tremolo_lfo::lfo_at;

// What the editor draws (ui_hints.h): the LFO's phase, for the live dot on
// the shape the host's control thread writes from the ResponseModel
// (ADR-0272, never process()).
const MeterDecl kMeters[] = {{"phase", "LFO phase", "cycle", MeterKind::Other, 0.0f, 1.0f}};
const CurveDecl kCurves[] = {
    {"shape", "LFO shape", "cycle", "mod", 128, false, 0.0f, 1.0f, -1.0f, 1.0f},
    {"shape_r", "LFO shape, right", "cycle", "mod", 128, false, 0.0f, 1.0f, -1.0f, 1.0f},
};
const ParamHint kHints[] = {
    {"mode", "Modulation", Widget::Choice, nullptr},
    {"rate", "Modulation", Widget::Knob, nullptr},
    {"depth", "Modulation", Widget::Knob, "shape"},
    {"shape", "Modulation", Widget::Choice, "shape"},
    {"spread", "Modulation", Widget::Knob, "shape"},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 1, kCurves, 2};

class Tremolo final : public ProcessorBase {
public:
    Tremolo() : ProcessorBase(kDesc) { publish_levels(kNoSlot, kNoSlot); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return tremolo_response(); }

protected:
    void on_publish(Telemetry& t) noexcept override { t.meter(0, static_cast<float>(lfo_.phase())); }

    bool on_prepare() override { return true; }
    void on_reset() noexcept override { lfo_.reset(0.0); }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool pan = value(kMode) >= 0.5f;
        const int shape = static_cast<int>(value(kShape));
        for (std::uint32_t i = 0; i < frames; ++i) {
            lfo_.set_rate(smoother(kRate).next(), sample_rate());
            const double depth = smoother(kDepth).next() * 0.01;
            const double spread = smoother(kSpread).next() * 0.005;  // 100 % = half a cycle
            const double ph = lfo_.phase();
            if (pan && chs == 2) {
                const double p = depth * lfo_at(shape, ph);
                const double a = (p + 1.0) * dsp::kPi * 0.25;
                out[0][i] = static_cast<float>(in[0][i] * (kSqrt2 * std::cos(a)));
                out[1][i] = static_cast<float>(in[1][i] * (kSqrt2 * std::sin(a)));
            } else {
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const double u = lfo_at(shape, ph + (c == 1 ? spread : 0.0));
                    const double g = 1.0 - depth * 0.5 * (1.0 - u);
                    out[c][i] = static_cast<float>(in[c][i] * g);
                }
            }
            lfo_.advance();
        }
    }

private:
    dsp::Lfo lfo_;
};

}  // namespace

std::unique_ptr<Processor> make_tremolo() { return std::make_unique<Tremolo>(); }

}  // namespace sonora::native
