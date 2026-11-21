// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdint>

#include "level_match.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/tonaltrim.h"
#include "sonora/tonaltrim/core.h"

namespace sonora::native {

namespace {

using namespace tonaltrim_params;

const char* const kStereoChoices[] = {"Linked", "Mid/Side"};

// Smoothing is 50 ms on the continuous controls: the core decides at hop
// boundaries (2.67 ms) and smooths each band's gain itself, so a ramp here
// only keeps a sweep from being a step at the decider's input.
#define TT_PARAM(id, name, unit, taper, lo, hi, def, fmt) \
    {id, name, unit, taper, lo, hi, def, 50.0f, true, false, false, fmt, nullptr, 0}

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    TT_PARAM("depth", "Depth", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, "%.0f %%"),
    TT_PARAM("range", "Range", Unit::Decibel, Taper::Linear, 0.5f, 3.0f, 3.0f, "%.1f dB"),
    TT_PARAM("speed", "Speed", Unit::Ratio, Taper::Log, 0.5f, 4.0f, 1.0f, "%.2fx"),
    TT_PARAM("tonal", "Tonal / Peaks", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 50.0f, "%.0f %%"),
    TT_PARAM("low", "Low limit", Unit::Hertz, Taper::Log, 30.0f, 16000.0f, 30.0f, "%.0f Hz"),
    TT_PARAM("high", "High limit", Unit::Hertz, Taper::Log, 30.0f, 16000.0f, 16000.0f, "%.0f Hz"),
    // Switching rebuilds the core's deciders: the base fades out and back in
    // rather than let the curve jump.
    {"stereo", "Stereo", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, true, "%.0f",
     kStereoChoices, 2},
    {"match", "Level match", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 50.0f, true, false, false, "%.0f",
     nullptr, 0},
};
static_assert(sizeof(kParams) / sizeof(kParams[0]) == kParamCount, "table and enum agree");

const Descriptor kDesc = {"org.sonora.tonaltrim", "Sonora Tonal Trim", "EQ", 1, kParams, kParamCount, 1, 2, false};

class TonalTrim final : public ProcessorBase {
public:
    TonalTrim() : ProcessorBase(kDesc) {}

protected:
    bool on_prepare() override {
        if (!core_.prepare(sample_rate(), channels(), tonaltrim::Quality::Live)) return false;
        match_.prepare(sample_rate());
        match_mix_ = smoother(kMatch).current();
        core_.set_params(current_params());
        set_latency(core_.latency());
        return true;
    }

    void on_reset() noexcept override {
        core_.reset();
        match_.reset();
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        // The smoothers advance by the chunk, so the core sees the value at
        // the chunk's end and takes it at its next hop boundary.
        advance(frames);
        core_.set_params(current_params());
        core_.process(in, out, frames);
        apply_match(in, out, frames);
    }

private:
    void advance(std::uint32_t frames) noexcept {
        for (std::uint32_t i : {kDepth, kRange, kSpeed, kTonal, kLow, kHigh}) smoother(i).advance(frames);
    }

    tonaltrim::Params current_params() noexcept {
        tonaltrim::Params p;
        p.depth = smoother(kDepth).current() * 0.01;
        p.range_db = smoother(kRange).current();
        p.speed = smoother(kSpeed).current();
        p.tonal_weight = smoother(kTonal).current() * 0.01;
        p.low_hz = smoother(kLow).current();
        p.high_hz = smoother(kHigh).current();
        p.mid_side = value(kStereo) > 0.5f;
        return p;
    }

    void apply_match(const float* const* in, float* const* out, std::uint32_t frames) noexcept {
        const std::uint32_t chs = channels();
        const double m0 = match_mix_;
        const double m1 = smoother(kMatch).advance(frames);
        match_mix_ = m1;
        if (m0 <= 0.0 && m1 <= 0.0) {
            // Off: the means still run, so switching on finds a settled gain.
            for (std::uint32_t i = 0; i < frames; ++i) match_.next(mean_square(in, i, chs), mean_square(out, i, chs));
            return;
        }
        const double step = (m1 - m0) / static_cast<double>(frames);
        double m = m0;
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double g = match_.next(mean_square(in, i, chs), mean_square(out, i, chs));
            m += step;
            const float k = static_cast<float>(1.0 + m * (g - 1.0));
            for (std::uint32_t c = 0; c < chs; ++c) out[c][i] *= k;
        }
    }

    static double mean_square(const float* const* x, std::uint32_t i, std::uint32_t chs) noexcept {
        double s = 0.0;
        for (std::uint32_t c = 0; c < chs; ++c) s += static_cast<double>(x[c][i]) * x[c][i];
        return s / static_cast<double>(chs);
    }

    tonaltrim::TonalTrimCore core_;
    LevelMatch match_;
    double match_mix_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_tonaltrim() { return std::make_unique<TonalTrim>(); }

}  // namespace sonora::native
