// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/bass_mono.h"

#include <cmath>

#include "sonora/native/side_crossover.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace bass_mono;

const char* const kSlopes[kSlopeCount] = {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "Clean"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"freq", "Mono below", Unit::Hertz, Taper::Log, 20.0f, 500.0f, 90.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"slope", "Slope", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 1.0f, 0.0f, true, false, false, "%.0f", kSlopes, kSlopeCount},
    {"width_low", "Width low", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"width_high", "Width high", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
};

const Descriptor kDesc = {"org.sonora.bass_mono", "AS Bass Mono", "Stereo", 1, kParams, kParamCount, 1, 2, false};

// Filter coefficients follow the smoothed frequency every this many samples.
constexpr std::uint32_t kControl = 32;
// A slope switch crossfades the old and the new crossover over this long.
constexpr double kSlopeFadeSeconds = 0.010;

class BassMono final : public ProcessorBase {
public:
    BassMono() : ProcessorBase(kDesc) {}

protected:
    bool on_prepare() override {
        if (channels() > 2) return false;
        fade_len_ = static_cast<std::uint32_t>(std::lround(kSlopeFadeSeconds * sample_rate()));
        if (fade_len_ == 0) fade_len_ = 1;
        fade_left_ = 0;
        warm_left_ = 0;
        settle();
        return true;
    }
    void on_reset() noexcept override {
        act_.reset();
        nxt_.reset();
        warm_left_ = 0;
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
        return v <= 0.0f ? 0u : (v >= 4.0f ? 4u : static_cast<std::uint32_t>(v + 0.5f));
    }

    // Outside playback: the active crossover takes the parameters at once.
    void settle() noexcept {
        act_.set_slope(wanted_slope());
        act_.reset();
        nxt_.reset();
        warm_left_ = 0;
        fade_left_ = 0;
        act_.set_freq(smoother(kFreq).current(), sample_rate());
    }

    // A slope switch has three stages (ADR-0382 amendment 2): the new
    // crossover is warmed on the side signal while the active one still
    // feeds the output (a zero-state filter on a running low tone leaks a
    // transient), then the two are crossfaded, then the new one takes over.
    // A request that arrives during the fade waits for its end, so the
    // weight of the old crossover is never dropped.
    void begin_chunk(std::uint32_t m) noexcept {
        const std::uint32_t want = wanted_slope();
        bool fresh = false;
        if (fade_left_ == 0) {
            if (warm_left_ != 0 && want == act_.slope()) {
                warm_left_ = 0;  // asked back for the active slope: drop the candidate
            } else if (want != (warm_left_ != 0 ? nxt_.slope() : act_.slope())) {
                nxt_.set_slope(want);
                nxt_.reset();
                warm_left_ = warm_len();
                fresh = true;
            }
        }
        const bool both = warm_left_ != 0 || fade_left_ != 0;
        if (smoother(kFreq).moving()) {
            const double f = smoother(kFreq).advance(m);
            act_.set_freq(f, sample_rate());
            if (both) nxt_.set_freq(f, sample_rate());
        } else {
            smoother(kFreq).advance(m);
            if (fresh) nxt_.set_freq(smoother(kFreq).current(), sample_rate());
        }
    }

    // About ten time constants of the lowest pole at the current corner (the
    // 20 Hz first-order pole alone has tau = 8 ms), never shorter than the fade.
    std::uint32_t warm_len() noexcept {
        const double hz = smoother(kFreq).current();
        const double n = std::ceil(10.0 / (2.0 * 3.14159265358979 * (hz < 1.0 ? 1.0 : hz)) * sample_rate());
        const std::uint32_t w = static_cast<std::uint32_t>(n);
        return w < fade_len_ ? fade_len_ : w;
    }

    // Side signal after the width law, for one crossover.
    // One signal path whatever the widths: mixing the dry side with the legs'
    // sum (an all-pass) cancelled at the corner, where that all-pass is -1
    // (ADR-0382 amendment), so the weights go on the legs and nothing else.
    static double shaped(SideCrossover& x, double s, double wl, double wh) noexcept {
        double lo = 0.0, hi = 0.0;
        x.tick(s, lo, hi);
        return wl * lo + wh * hi;
    }

    void sample(const float* const* in, float* const* out, std::uint32_t k) noexcept {
        const double wl = smoother(kWidthLow).next() * 0.01;
        const double wh = smoother(kWidthHigh).next() * 0.01;
        const double l = in[0][k], r = in[1][k];
        const double mid = 0.5 * (l + r);
        const double side = 0.5 * (l - r);
        double s = shaped(act_, side, wl, wh);
        if (fade_left_ != 0) {
            const double a = static_cast<double>(fade_len_ - fade_left_ + 1) / static_cast<double>(fade_len_);
            s = (1.0 - a) * s + a * shaped(nxt_, side, wl, wh);
            if (--fade_left_ == 0) act_ = nxt_;
        } else if (warm_left_ != 0) {
            shaped(nxt_, side, wl, wh);  // warm-up only: the output stays on act_
            if (--warm_left_ == 0) fade_left_ = fade_len_;
        }
        if (wl == 1.0 && wh == 1.0) {
            out[0][k] = in[0][k];  // bit-exact: no M/S round trip
            out[1][k] = in[1][k];
            return;
        }
        out[0][k] = static_cast<float>(mid + s);
        out[1][k] = static_cast<float>(mid - s);
    }

    SideCrossover act_, nxt_;
    std::uint32_t warm_left_ = 0;
    std::uint32_t fade_len_ = 480;
    std::uint32_t fade_left_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_bass_mono() { return std::make_unique<BassMono>(); }

}  // namespace sonora::native
