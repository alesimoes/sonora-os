// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/bass_mono.h"

#include <cmath>

#include "side_crossover.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace bass_mono;

const char* const kSlopes[kSlopeCount] = {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"freq", "Mono below", Unit::Hertz, Taper::Log, 20.0f, 500.0f, 90.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"slope", "Slope", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 1.0f, 0.0f, true, false, false, "%.0f", kSlopes, kSlopeCount},
    {"width_low", "Width low", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"width_high", "Width high", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.bass_mono", "AS Bass Mono", "Stereo", 1, kParams, kParamCount, 1, 2, false};

// Filter coefficients follow the smoothed frequency every this many samples.
constexpr std::uint32_t kControl = 32;
// A slope switch crossfades the old and the new crossover over this long.
constexpr double kSlopeFadeSeconds = 0.010;
// Below this difference between the two widths the crossover's all-pass
// phase is blended in (0 at equal widths, full at the limit), so leaving
// the equal-width path is continuous rather than a phase step.
constexpr double kBlendSpan = 0.05;

class BassMono final : public ProcessorBase {
public:
    BassMono() : ProcessorBase(kDesc) {}

protected:
    bool on_prepare() override {
        if (channels() > 2) return false;
        fade_len_ = static_cast<std::uint32_t>(std::lround(kSlopeFadeSeconds * sample_rate()));
        if (fade_len_ == 0) fade_len_ = 1;
        fade_left_ = 0;
        settle();
        return true;
    }
    void on_reset() noexcept override {
        cur_.reset();
        old_.reset();
        fade_left_ = 0;
    }
    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (jump && (index == kFreq || index == kSlope)) settle();
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        if (channels() == 1) {
            for (std::uint32_t k = 0; k < frames; ++k) out[0][k] = in[0][k];
            return;
        }
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            begin_chunk(m);
            for (std::uint32_t i = 0; i < m; ++i) sample(in, out, pos + i);
        }
    }

private:
    std::uint32_t wanted_slope() const noexcept {
        const float v = value(kSlope);
        return v <= 0.0f ? 0u : (v >= 3.0f ? 3u : static_cast<std::uint32_t>(v + 0.5f));
    }

    // Outside playback: the active crossover takes the parameters at once.
    void settle() noexcept {
        cur_.set_slope(wanted_slope());
        cur_.reset();
        old_.reset();
        fade_left_ = 0;
        cur_.set_freq(smoother(kFreq).current(), sample_rate());
    }

    void begin_chunk(std::uint32_t m) noexcept {
        const std::uint32_t want = wanted_slope();
        if (want != cur_.slope()) {
            old_ = cur_;
            cur_.set_slope(want);
            cur_.reset();
            cur_.set_freq(smoother(kFreq).current(), sample_rate());
            fade_left_ = fade_len_;
        }
        if (smoother(kFreq).moving()) {
            const double f = smoother(kFreq).advance(m);
            cur_.set_freq(f, sample_rate());
            if (fade_left_ != 0) old_.set_freq(f, sample_rate());
        } else {
            smoother(kFreq).advance(m);
        }
    }

    // Side signal after the width law, for one crossover.
    static double shaped(SideCrossover& x, double s, double wl, double wh, double mix) noexcept {
        double lo = 0.0, hi = 0.0;
        x.tick(s, lo, hi);
        return (1.0 - mix) * wh * s + mix * (wl * lo + wh * hi);
    }

    void sample(const float* const* in, float* const* out, std::uint32_t k) noexcept {
        const double wl = smoother(kWidthLow).next() * 0.01;
        const double wh = smoother(kWidthHigh).next() * 0.01;
        const double l = in[0][k], r = in[1][k];
        const double mid = 0.5 * (l + r);
        const double side = 0.5 * (l - r);
        const double d = std::fabs(wl - wh);
        const double mix = d >= kBlendSpan ? 1.0 : d / kBlendSpan;
        // The crossover always runs, so its state is warm when the widths part.
        double s = shaped(cur_, side, wl, wh, mix);
        if (fade_left_ != 0) {
            const double a = static_cast<double>(fade_len_ - fade_left_ + 1) / static_cast<double>(fade_len_);
            s = a * s + (1.0 - a) * shaped(old_, side, wl, wh, mix);
            --fade_left_;
        }
        if (wl == 1.0 && wh == 1.0) {
            out[0][k] = in[0][k];  // bit-exact: no M/S round trip
            out[1][k] = in[1][k];
            return;
        }
        out[0][k] = static_cast<float>(mid + s);
        out[1][k] = static_cast<float>(mid - s);
    }

    SideCrossover cur_, old_;
    std::uint32_t fade_len_ = 480;
    std::uint32_t fade_left_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_bass_mono() { return std::make_unique<BassMono>(); }

}  // namespace sonora::native
