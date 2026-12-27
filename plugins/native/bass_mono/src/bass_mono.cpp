// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/bass_mono.h"

#include <cmath>

#include "sonora/native/side_crossover.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace bass_mono;

const char* const kSlopes[kSlopeCount] = {"6 dB/oct", "12 dB/oct", "18 dB/oct", "24 dB/oct", "Clean"};
const char* const kCleanLaws[kCleanLawCount] = {"Old", "On the dial"};
const char* const kOffOn[] = {"off", "on"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"freq", "Mono below", Unit::Hertz, Taper::Log, 20.0f, 500.0f, 90.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"slope", "Fold slope", Unit::Choice, Taper::Stepped, 0.0f, 4.0f, 1.0f, 0.0f, true, false, false, "%.0f", kSlopes, kSlopeCount},
    {"width_low", "Low width", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 0.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"width_high", "High width", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // Not automatable: what the session was made with, changed by hand.
    {"clean_law", "Clean fold", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, false, "%.0f", kCleanLaws, kCleanLawCount, 0.0f},
    {"monitor", "Listen removed", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kOffOn, 2},
};

const MeterDecl kMeters[kMeterCount] = {
    kInputMeter,
    kOutputMeter,
    {"low_corr_in", "Low-end correlation in", "", MeterKind::Other, -1.0f, 1.0f},
    {"low_corr_out", "Low-end correlation out", "", MeterKind::Other, -1.0f, 1.0f},
    {"low_side_in", "Low-end side in", "dB", MeterKind::Other, -60.0f, 6.0f},
    {"low_side_out", "Low-end side out", "dB", MeterKind::Other, -60.0f, 6.0f},
};
const UiHints kUi = {nullptr, 0, kMeters, kMeterCount, nullptr, 0};

const Descriptor kDesc = {"org.sonora.bass_mono", "AS Bass Mono", "Stereo", 2, kParams, kParamCount, 1, 2, false};

// Filter coefficients follow the smoothed frequency every this many samples.
constexpr std::uint32_t kControl = 32;
// A slope switch crossfades the old and the new crossover over this long.
constexpr double kSlopeFadeSeconds = 0.010;
constexpr double kMeterSeconds = 0.400;
constexpr double kMeterFloor = 1e-9;  // mean square, -90 dBFS

// A switch between two signals over the fade length, with no corner at
// either end. Exactly 0 or 1 when it is not moving.
class Fade {
public:
    void prepare(std::uint32_t samples) noexcept { step_ = 1.0 / static_cast<double>(samples); }
    void jump(bool on) noexcept { pos_ = on ? 1.0 : 0.0; }
    double next(bool on) noexcept SONORA_RT {
        pos_ += on ? step_ : -step_;
        if (pos_ > 1.0) pos_ = 1.0;
        if (pos_ < 0.0) pos_ = 0.0;
        return pos_ * pos_ * (3.0 - 2.0 * pos_);
    }

private:
    double step_ = 1.0, pos_ = 0.0;
};

// The low end's side level and correlation, for the panel only.
class LowMeter {
public:
    void prepare(double rate) noexcept { a_ = 1.0 - std::exp(-1.0 / (kMeterSeconds * rate)); }
    void reset() noexcept { lp_l_ = lp_r_ = l_ = r_ = lr_ = 0.0; }
    void tick(double c, double l, double r) noexcept SONORA_RT {
        lp_l_ += c * (l - lp_l_);
        lp_r_ += c * (r - lp_r_);
        l_ += a_ * (lp_l_ * lp_l_ - l_);
        r_ += a_ * (lp_r_ * lp_r_ - r_);
        lr_ += a_ * (lp_l_ * lp_r_ - lr_);
    }
    // Once a control block: a tail ends in exact zeros, not in subnormals.
    void flush() noexcept SONORA_RT {
        for (double* v : {&lp_l_, &lp_r_, &l_, &r_, &lr_})
            if (std::fabs(*v) < 1e-30) *v = 0.0;
    }
    bool active() const noexcept { return l_ > kMeterFloor || r_ > kMeterFloor; }
    float correlation() const noexcept SONORA_RT {
        const double den = std::sqrt(l_ * r_);
        if (!active() || !(den > 1e-3 * kMeterFloor)) return kNoReading;
        const double c = lr_ / den;
        return static_cast<float>(c > 1.0 ? 1.0 : (c < -1.0 ? -1.0 : c));
    }
    float side_db() const noexcept SONORA_RT {
        if (!active()) return kNoReading;
        const double s = 0.25 * (l_ + r_ - 2.0 * lr_);
        return static_cast<float>(s > 1e-12 ? 10.0 * std::log10(s) : -120.0);
    }

private:
    double a_ = 1.0;
    double lp_l_ = 0.0, lp_r_ = 0.0, l_ = 0.0, r_ = 0.0, lr_ = 0.0;
};

class BassMono final : public ProcessorBase {
public:
    BassMono() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    bool on_prepare() override {
        if (channels() > 2) return false;
        fade_len_ = static_cast<std::uint32_t>(std::lround(kSlopeFadeSeconds * sample_rate()));
        if (fade_len_ == 0) fade_len_ = 1;
        fade_left_ = 0;
        warm_left_ = 0;
        copy_.prepare(fade_len_);
        removed_.prepare(fade_len_);
        in_low_.prepare(sample_rate());
        out_low_.prepare(sample_rate());
        settle();
        return true;
    }
    void on_reset() noexcept override {
        act_.reset();
        nxt_.reset();
        warm_left_ = 0;
        fade_left_ = 0;
        in_low_.reset();
        out_low_.reset();
        settle_fades();
    }
    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (!jump) return;
        if (index == kFreq || index == kSlope || index == kCleanLaw) settle();
        else settle_fades();
    }
    void on_publish(Telemetry& t) noexcept override {
        if (channels() != 2) return;
        t.meter(kMeterCorrIn, in_low_.correlation());
        t.meter(kMeterCorrOut, out_low_.correlation());
        t.meter(kMeterSideIn, in_low_.side_db());
        t.meter(kMeterSideOut, out_low_.side_db());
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
        if (v < 3.5f) return v <= 0.0f ? 0u : static_cast<std::uint32_t>(v + 0.5f);
        return value(kCleanLaw) >= 0.5f ? kCrossoverCleanDial : kCrossoverClean;
    }

    // Outside playback nothing is heard, so the switches take their end.
    void settle_fades() noexcept {
        copy_.jump(value(kWidthLow) == 100.0f && value(kWidthHigh) == 100.0f);
        removed_.jump(value(kMonitor) >= 0.5f);
    }

    // Outside playback: the active crossover takes the parameters at once.
    void settle() noexcept {
        act_.set_slope(wanted_slope());
        act_.reset();
        nxt_.reset();
        warm_left_ = 0;
        fade_left_ = 0;
        act_.set_freq(smoother(kFreq).current(), sample_rate());
        settle_fades();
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
        in_low_.flush();
        out_low_.flush();
        const double w = 2.0 * 3.14159265358979 * smoother(kFreq).current() / sample_rate();
        meter_c_ = w / (1.0 + w);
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
        // At 100 % / 100 % the output is the input, bit for bit. The path it
        // replaces is the legs' all-pass sum, so the change over is faded:
        // switched, it was a click (ADR-0388).
        const double copy = copy_.next(wl == 1.0 && wh == 1.0);
        const double removed = removed_.next(value(kMonitor) >= 0.5f);
        in_low_.tick(meter_c_, l, r);
        if (copy == 1.0 && removed == 0.0) {
            out_low_.tick(meter_c_, l, r);
            out[0][k] = in[0][k];  // no M/S round trip
            out[1][k] = in[1][k];
            return;
        }
        if (copy != 0.0) s += copy * (side - s);
        out_low_.tick(meter_c_, mid + s, mid - s);
        if (removed == 0.0) {
            out[0][k] = static_cast<float>(mid + s);
            out[1][k] = static_cast<float>(mid - s);
            return;
        }
        const double gone = side - s;  // the mid is never removed
        out[0][k] = static_cast<float>((1.0 - removed) * (mid + s) + removed * gone);
        out[1][k] = static_cast<float>((1.0 - removed) * (mid - s) - removed * gone);
    }

    SideCrossover act_, nxt_;
    std::uint32_t warm_left_ = 0;
    std::uint32_t fade_len_ = 480;
    std::uint32_t fade_left_ = 0;
    Fade copy_, removed_;
    LowMeter in_low_, out_low_;
    double meter_c_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_bass_mono() { return std::make_unique<BassMono>(); }

}  // namespace sonora::native
