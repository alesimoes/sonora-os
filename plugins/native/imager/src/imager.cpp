// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/imager.h"

#include <cmath>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/stereo_image.h"
#include "sonora/native/processor_base.h"
#include "sonora/native/ui_hints.h"

namespace sonora::native {

namespace {

using namespace imager;

const char* const kOffOn[] = {"off", "on"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"low_xover", "Low crossover", Unit::Hertz, Taper::Log, 40.0f, 500.0f, 150.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"high_xover", "High crossover", Unit::Hertz, Taper::Log, 1000.0f, 12000.0f, 4000.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"width_low", "Low width", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"width_mid", "Mid width", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"width_high", "High width", Unit::Percent, Taper::Linear, 0.0f, 200.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    // No declick: the side's gain eases to where the switch puts it.
    {"mono_safe", "Mono safe", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, true, false, false, "%.0f", kOffOn, 2, 0.0f},
};

const Descriptor kDesc = {"org.sonora.imager", "AS Imager", "Stereo", 1, kParams, kParamCount, 1, 2, false};

const ParamHint kHints[] = {
    {"low_xover", "Bands", Widget::Knob, nullptr},  {"high_xover", "Bands", Widget::Knob, nullptr},
    {"width_low", "Width", Widget::Knob, nullptr},  {"width_mid", "Width", Widget::Knob, nullptr},
    {"width_high", "Width", Widget::Knob, nullptr}, {"mono_safe", "Width", Widget::Switch, nullptr},
};
enum : std::uint32_t { kInSlot, kOutSlot, kCorrSlot, kWidthSlot, kLossSlot = kWidthSlot + 3 };
const MeterDecl kMeters[] = {
    kInputMeter,
    kOutputMeter,
    {"correlation", "Correlation", "", MeterKind::Other, -1.0f, 1.0f},
    {"low", "Low width", "%", MeterKind::Other, 0.0f, 200.0f},
    {"mid", "Mid width", "%", MeterKind::Other, 0.0f, 200.0f},
    {"high", "High width", "%", MeterKind::Other, 0.0f, 200.0f},
    {"mono_loss", "Mono loss", "dB", MeterKind::Other, -24.0f, 0.0f},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, sizeof kMeters / sizeof kMeters[0], nullptr, 0};

constexpr std::uint32_t kControl = 16;
constexpr double kEnergySeconds = 0.150;  // a band's mid and side levels
constexpr double kGuardSeconds = 0.020;   // how fast Mono safe's gain moves
constexpr std::uint32_t kMaxCh = 2;
constexpr double kButterworthQ = 0.7071067811865476;

// Two cascaded Butterworth sections: one Linkwitz-Riley fourth-order leg.
struct Lr4 {
    dsp::SvfState s[2];
    double tick(const dsp::SvfState::Derived& d, double x) noexcept {
        return s[1].tick(d, s[0].tick(d, x));
    }
    void reset() noexcept { s[0].reset(); s[1].reset(); }
};

struct Chan {
    Lr4 lo1, hi1;      // the lower crossover on the input
    Lr4 lo2, hi2;      // the upper crossover on the lower crossover's high leg
    Lr4 ap_lo, ap_hi;  // the upper crossover's all-pass on the low band
    void reset() noexcept {
        lo1.reset(); hi1.reset(); lo2.reset(); hi2.reset(); ap_lo.reset(); ap_hi.reset();
    }
};

class Imager final : public ProcessorBase {
public:
    Imager() : ProcessorBase(kDesc) { publish_levels(kInSlot, kOutSlot); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    void on_publish(Telemetry& t) noexcept override {
        const bool stereo = channels() == 2;
        const float ms = stereo ? image_.balance_ms_db() : dsp::StereoImage::kNoReading;
        t.meter(kCorrSlot, stereo ? image_.correlation() : kNoCorrelation);
        for (std::uint32_t b = 0; b < 3; ++b) t.meter(kWidthSlot + b, stereo ? band_[b].width_percent() : kNoWidth);
        // The mono sum keeps the mid of a level that is mid plus side.
        t.meter(kLossSlot, ms == dsp::StereoImage::kNoReading
                               ? kNoMonoLoss
                               : static_cast<float>(-10.0 * std::log10(1.0 + std::pow(10.0, 0.1 * ms))));
    }

    bool on_prepare() override {
        image_.prepare(sample_rate());
        energy_step_ = 1.0 - std::exp(-1.0 / (kEnergySeconds * sample_rate()));
        guard_step_ = 1.0 - std::exp(-1.0 / (kGuardSeconds * sample_rate()));
        update_filters(0, true);
        return true;
    }
    void on_reset() noexcept override {
        for (auto& c : ch_) c.reset();
        for (auto& b : band_) b = Band{};
        image_.reset();
    }
    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (jump && (index == kLowXover || index == kHighXover)) update_filters(0, true);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool safe = value(kMonoSafe) >= 0.5f;
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            if (smoother(kLowXover).moving() || smoother(kHighXover).moving()) {
                update_filters(m, false);
            } else {
                smoother(kLowXover).advance(m);
                smoother(kHighXover).advance(m);
            }
            const std::uint32_t w_index[3] = {kWidthLow, kWidthMid, kWidthHigh};
            for (int b = 0; b < 3; ++b) band_[b].aim(safe, smoother(w_index[b]).current() * 0.01);
            for (std::uint32_t i = 0; i < m; ++i) {
                const std::uint32_t k = pos + i;
                const double w[3] = {smoother(kWidthLow).next() * 0.01, smoother(kWidthMid).next() * 0.01,
                                     smoother(kWidthHigh).next() * 0.01};
                const dsp::SvfState::Derived& dl1 = lp1_.next();
                const dsp::SvfState::Derived& dh1 = hp1_.next();
                const dsp::SvfState::Derived& dl2 = lp2_.next();
                const dsp::SvfState::Derived& dh2 = hp2_.next();
                double band[kMaxCh][3];
                for (std::uint32_t c = 0; c < chs; ++c) {
                    Chan& s = ch_[c];
                    const double x = in[c][k];
                    const double lo = s.lo1.tick(dl1, x);
                    const double rest = s.hi1.tick(dh1, x);
                    band[c][0] = s.ap_lo.tick(dl2, lo) + s.ap_hi.tick(dh2, lo);
                    band[c][1] = s.lo2.tick(dl2, rest);
                    band[c][2] = s.hi2.tick(dh2, rest);
                }
                if (chs == 1) {
                    out[0][k] = static_cast<float>(band[0][0] + band[0][1] + band[0][2]);
                    continue;
                }
                double l = 0.0, r = 0.0;
                for (int b = 0; b < 3; ++b) {
                    const double mid = 0.5 * (band[0][b] + band[1][b]);
                    const double source = 0.5 * (band[0][b] - band[1][b]);
                    const double gain = band_[b].tick(mid, source, w[b], energy_step_, guard_step_);
                    const double side = source * gain;
                    l += mid + side;
                    r += mid - side;
                }
                out[0][k] = static_cast<float>(l);
                out[1][k] = static_cast<float>(r);
            }
        }
        if (chs == 2) image_.process(out[0], out[1], frames);
    }

private:
    // One band's levels, and the gain Mono safe has on its side.
    struct Band {
        double mid2 = 0.0, side2 = 0.0;    // powers of the mid and of the source's side
        double guard = 1.0, target = 1.0;  // exactly 1 until Mono safe first acts
        double gain = 1.0;                 // on the side, with the width

        // The widest it may go: where the side meets the mid, or the
        // source's own width where that is already past it.
        void aim(bool safe, double width) noexcept {
            target = 1.0;
            if (!safe || width <= 1.0 || side2 <= 0.0) return;
            const double most = std::fmax(1.0, std::sqrt(mid2 / side2));
            if (width > most) target = most / width;
        }
        double tick(double mid, double side, double width, double energy_step, double guard_step) noexcept {
            mid2 += energy_step * (mid * mid - mid2);
            side2 += energy_step * (side * side - side2);
            guard += guard_step * (target - guard);
            gain = width * guard;
            return gain;
        }
        float width_percent() const noexcept {
            const double out2 = side2 * gain * gain;
            if (mid2 + out2 < dsp::StereoImage::kSilencePower) return kNoWidth;
            return static_cast<float>(100.0 * std::fmin(2.0, std::sqrt(out2 / std::fmax(mid2, 1e-30))));
        }
    };

    void update_filters(std::uint32_t m, bool jump) noexcept {
        const double f1 = jump ? smoother(kLowXover).current() : smoother(kLowXover).advance(m);
        double f2 = jump ? smoother(kHighXover).current() : smoother(kHighXover).advance(m);
        const double top = dsp::kMaxFreqRatio * sample_rate();
        if (f2 > top) f2 = top;
        // Bilinear, prewarped at the corner: a frequency warping maps the
        // analog identity LP4 + HP4 = all-pass exactly, so the bands sum
        // flat at every frequency. A matched design agrees with the analog
        // magnitude only at the corner; its phase differs elsewhere and the
        // sum ripples near Nyquist (measured 1 dB at 12 kHz, 44.1 kHz). The
        // crossover's own cramping near Nyquist does not matter here.
        const auto design = [&](dsp::Shape sh, double f) {
            return dsp::to_svf(dsp::design_bilinear({sh, f, kButterworthQ, 0.0}, sample_rate()));
        };
        const auto a = design(dsp::Shape::LowPass, f1), b = design(dsp::Shape::HighPass, f1);
        const auto c = design(dsp::Shape::LowPass, f2), d = design(dsp::Shape::HighPass, f2);
        if (jump) {
            lp1_.set(a); hp1_.set(b); lp2_.set(c); hp2_.set(d);
        } else {
            lp1_.ramp_to(a, m); hp1_.ramp_to(b, m); lp2_.ramp_to(c, m); hp2_.ramp_to(d, m);
        }
    }

    dsp::SvfRamp lp1_, hp1_, lp2_, hp2_;
    Chan ch_[kMaxCh];
    Band band_[3];
    dsp::StereoImage image_;
    double energy_step_ = 1.0, guard_step_ = 1.0;
};

}  // namespace

std::unique_ptr<Processor> make_imager() { return std::make_unique<Imager>(); }

}  // namespace sonora::native
