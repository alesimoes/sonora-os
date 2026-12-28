// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Rotary (ADR-0414): the processor around the two rotors.
#include "sonora/native/rotary.h"

#include <cmath>

#include "rotor.h"
#include "sonora/dsp/crossover.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace rotary;

const char* const kSpeeds[] = {"slow", "fast", "brake"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    // No smoothing and no declick: the motors are the smoothing.
    {"speed", "Speed", Unit::Choice, Taper::Stepped, 0.0f, 2.0f, 0.0f, 0.0f, true, false, false, "%.0f", kSpeeds, 3},
    // Read once a block: it only sets how fast the motors answer.
    {"ramp", "Ramp time", Unit::Percent, Taper::Log, 25.0f, 400.0f, 100.0f, 0.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"balance", "Horn / drum", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"distance", "Mic distance", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 30.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"width", "Mic width", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 80.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"mix", "Mix", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -24.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.rotary", "AS Rotary", "Modulation", 1, kParams, kParamCount, 1, 2, false};

const MeterDecl kMeters[] = {
    {"horn_rpm", "Horn speed", "rpm", MeterKind::Other, 0.0f, 420.0f},
    {"drum_rpm", "Drum speed", "rpm", MeterKind::Other, 0.0f, 420.0f},
};
const ParamHint kHints[] = {
    {"speed", "Rotors", Widget::Choice, nullptr},
    {"ramp", "Rotors", Widget::Knob, nullptr},
    {"balance", "Cabinet", Widget::Knob, nullptr},
    {"distance", "Microphones", Widget::Knob, nullptr},
    {"width", "Microphones", Widget::Knob, nullptr},
    {"mix", "Output", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, nullptr, 0};

class Rotary final : public ProcessorBase {
public:
    Rotary() : ProcessorBase(kDesc) { publish_levels(kNoSlot, kNoSlot); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    bool on_prepare() override {
        const double split = kCrossoverHz;
        xover_.prepare(sample_rate(), 2, &split);
        horn_.prepare(sample_rate(), rotary_model::kHorn);
        drum_.prepare(sample_rate(), rotary_model::kDrum);
        horn_.invalidate_ramp();
        drum_.invalidate_ramp();
        return true;
    }
    void on_reset() noexcept override {
        xover_.reset();
        const int speed = static_cast<int>(value(kSpeed));
        horn_.reset(speed);
        drum_.reset(speed);
        set_balance(value(kBalance));
        set_output(value(kOutput));
    }
    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kSpeed && jump) {
            horn_.snap(static_cast<int>(value(kSpeed)));
            drum_.snap(static_cast<int>(value(kSpeed)));
        }
    }
    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterHornRpm, static_cast<float>(horn_.rpm()));
        t.meter(kMeterDrumRpm, static_cast<float>(drum_.rpm()));
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const int speed = static_cast<int>(value(kSpeed));
        const double ramp = value(kRamp) * 0.01;
        horn_.set_ramp(ramp);
        drum_.set_ramp(ramp);
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double x = chs == 2 ? 0.5 * (static_cast<double>(in[0][i]) + in[1][i]) : in[0][i];
            double band[dsp::kMaxCrossoverBands];
            xover_.process(0, x, band);
            const double balance = smoother(kBalance).next();
            if (balance != balance_db_) set_balance(balance);
            const double output = smoother(kOutput).next();
            if (output != output_db_) set_output(output);
            const double depth = 1.0 - 0.5 * smoother(kDistance).next() * 0.01;
            const double width = smoother(kWidth).next() * 0.01;
            const double mix = smoother(kMix).next() * 0.01;
            const auto h = horn_.process(band[1], speed, depth);
            const auto d = drum_.process(band[0], speed, depth);
            const double mid = horn_gain_ * h.centre + drum_gain_ * d.centre;
            const double side = width * (horn_gain_ * h.side + drum_gain_ * d.side);
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double wet = chs == 2 ? (c == 0 ? mid + side : mid - side) : mid;
                const double dry = in[c][i];
                out[c][i] = static_cast<float>((dry + mix * (wet - dry)) * out_gain_);
            }
        }
        xover_.flush();
    }

private:
    // Balance splits its travel between the two: +12 dB is horn +6, drum -6.
    void set_balance(double db) noexcept SONORA_RT {
        balance_db_ = db;
        horn_gain_ = std::pow(10.0, db / 40.0);
        drum_gain_ = 1.0 / horn_gain_;
    }
    void set_output(double db) noexcept SONORA_RT {
        output_db_ = db;
        out_gain_ = std::pow(10.0, db / 20.0);
    }

    dsp::LrBank xover_;
    rotary_model::Rotor horn_, drum_;
    double balance_db_ = 0.0, output_db_ = 0.0;
    double horn_gain_ = 1.0, drum_gain_ = 1.0, out_gain_ = 1.0;
};

}  // namespace

std::unique_ptr<Processor> make_rotary() { return std::make_unique<Rotary>(); }

}  // namespace sonora::native
