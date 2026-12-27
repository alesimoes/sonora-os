// SPDX-License-Identifier: GPL-3.0-or-later
#include "two_band_limiter.h"

#include <cmath>
#include <vector>

#include "sonora/dsp/crossover.h"
#include "sonora/dsp/limiter.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native::mastering2 {

namespace {

using namespace two_band;

constexpr double kLookaheadSeconds = 0.005;
constexpr double kGuardLookaheadSeconds = 0.001;  // AS Limiter's, measured there
constexpr std::uint32_t kLowGuard = 4;
// The lows aim this far under the ceiling (0.26 dB), so that the limiter
// behind, which reads between the samples, finds nothing left to do.
constexpr double kLowAim = 0.97;
// Sustained reduction: its average over a second, and the depth at which the
// release is all of four times the set one.
constexpr double kSustainSeconds = 1.0, kSustainDb = 3.0, kSlowest = 4.0;
constexpr std::uint32_t kControl = 64;

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"drive", "Drive", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"ceiling", "Ceiling", Unit::Decibel, Taper::Linear, -12.0f, 0.0f, -1.0f, 20.0f, true, false, false, "%.1f dBTP", nullptr, 0},
    {"release", "Release", Unit::Milliseconds, Taper::Log, 1.0f, 1000.0f, 100.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"low_first", "Lows give way first", Unit::Decibel, Taper::Linear, 0.0f, 6.0f, 3.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
};
const Descriptor kDesc = {"org.sonora.mastering2.limiter", "Two-band limiter", "Dynamics", 1, kParams, kParamCount, 1, 2, false};

constexpr std::uint32_t kMeterGr = 0, kMeterIn = 1, kMeterOut = 2;
const MeterDecl kMeters[] = {kGainReductionMeter, kInputMeter, kOutputMeter};
const ParamHint kHints[] = {{"drive", "Level", Widget::Knob, nullptr},
                            {"ceiling", "Level", Widget::Knob, nullptr},
                            {"release", "Timing", Widget::Knob, nullptr},
                            {"low_first", "Level", Widget::Knob, nullptr}};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 3, nullptr, 0};

class TwoBandLimiter final : public ProcessorBase {
public:
    TwoBandLimiter() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    void on_publish(Telemetry& t) noexcept override {
        collect();
        const double deepest = std::fmin(meter_db_, guard_.take_gain_reduction_db());
        t.meter(kMeterGr, static_cast<float>(deepest < 0.0 ? -deepest : 0.0));
        meter_db_ = 0.0;
    }

    bool on_prepare() override {
        const double fs = sample_rate();
        const double split = kSplitHz;
        bank_.prepare(fs, 2, &split);
        // The group delay at DC of a fourth-order Linkwitz-Riley low-pass, two
        // Butterworth sections of sqrt(2) / w0 each.
        align_ = static_cast<std::uint32_t>(std::lround(2.0 * 1.4142135623730951 / (dsp::kTwoPi * kSplitHz) * fs));
        look_ = static_cast<std::uint32_t>(std::lround(kLookaheadSeconds * fs));
        const auto guard_look = static_cast<std::uint32_t>(std::lround(kGuardLookaheadSeconds * fs));
        if (look_ < kLowGuard + 1) return false;
        for (std::uint32_t c = 0; c < channels(); ++c) {
            input_[c].assign(align_ + 1, 0.0);
            low_[c].assign(look_ + 1, 0.0);
            high_[c].assign(look_ + 1, 0.0);
        }
        low_gain_.prepare(look_, kLowGuard);
        if (!limiter_.prepare(fs, channels(), look_)) return false;
        if (!guard_.prepare(fs, channels(), max_frames(), guard_look)) return false;
        ceiling_.assign(max_frames(), 1.0);
        sustain_keep_ = dsp::time_constant_coeff(kSustainSeconds, fs / kControl);
        set_latency(align_ + look_ + limiter_.latency() + guard_.latency());
        return true;
    }

    void on_reset() noexcept override {
        bank_.reset();
        for (std::uint32_t c = 0; c < 2; ++c) {
            for (double& v : input_[c]) v = 0.0;
            for (double& v : low_[c]) v = 0.0;
            for (double& v : high_[c]) v = 0.0;
        }
        input_pos_ = band_pos_ = clock_ = 0;
        low_gain_.reset();
        limiter_.reset();
        guard_.reset();
        low_min_ = 1.0;
        sustained_db_ = window_db_ = meter_db_ = 0.0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        for (std::uint32_t i = 0; i < frames; ++i) {
            const double drive = dsp::db_to_gain(smoother(kDrive).next());
            const double ceiling = dsp::db_to_gain(smoother(kCeiling).next());
            const double release = smoother(kRelease).next() * 1e-3;
            const double floor = dsp::db_to_gain(-smoother(kLowFirst).next());
            // On a clock of its own, not the block's: the same output at any
            // block size.
            if (clock_ == 0) follow_programme(release);
            clock_ = (clock_ + 1) % kControl;
            ceiling_[i] = ceiling;

            const std::uint32_t oldest = input_pos_ == align_ ? 0 : input_pos_ + 1;
            const std::uint32_t leaving = band_pos_ == look_ ? 0 : band_pos_ + 1;
            double need = 1.0;
            for (std::uint32_t c = 0; c < chs; ++c) {
                const double x = in[c][i] * drive;
                input_[c][input_pos_] = x;
                double legs[2];
                bank_.process(c, x, legs);
                const double low = legs[0], high = input_[c][oldest] - low;
                low_[c][band_pos_] = low;
                high_[c][band_pos_] = high;
                need = std::fmin(need, low_need(low, high, ceiling * kLowAim, floor));
            }
            // One gain for both channels: the kick stays in the middle.
            const double g = low_gain_.next(need);
            low_min_ = std::fmin(low_min_, g);
            float frame[2] = {};
            for (std::uint32_t c = 0; c < chs; ++c) {
                // The 1 - g form is the sum exactly when g is 1.
                const double l = low_[c][leaving], h = high_[c][leaving];
                frame[c] = static_cast<float>((l + h) - (1.0 - g) * l);
            }
            input_pos_ = oldest;
            band_pos_ = leaving;
            limiter_.set_ceiling(ceiling);
            limiter_.process_frame(frame);
            for (std::uint32_t c = 0; c < chs; ++c) out[c][i] = frame[c];
        }
        bank_.flush();
        guard_.process(out, ceiling_.data(), frames);
    }

private:
    // The gain on the lows that brings low + high to `aim`, not under `floor`.
    static double low_need(double low, double high, double aim, double floor) noexcept SONORA_RT {
        const double sum = low + high;
        if (std::fabs(sum) <= aim) return 1.0;
        const double sign = sum < 0.0 ? -1.0 : 1.0;
        const double l = sign * low;
        if (l <= 0.0) return 1.0;  // the lows are holding this peak down
        return dsp::clamp((aim - sign * high) / l, floor, 1.0);
    }

    // What was taken since the last call, into the release's window and the
    // meter's: a frame published in between must not hide it from the release.
    void collect() noexcept SONORA_RT {
        const double now = std::fmin(limiter_.take_gain_reduction_db(), 20.0 * std::log10(std::fmax(low_min_, 1e-6)));
        low_min_ = 1.0;
        window_db_ = std::fmin(window_db_, now);
        meter_db_ = std::fmin(meter_db_, now);
    }

    // A single peak recovers at the set release; a passage that keeps the
    // limiter working recovers slower, so that the gain does not follow every
    // beat of it.
    void follow_programme(double release) noexcept SONORA_RT {
        collect();
        const double now = -window_db_;
        window_db_ = 0.0;
        sustained_db_ = now + sustain_keep_ * (sustained_db_ - now);
        const double slow = 1.0 + (kSlowest - 1.0) * dsp::clamp(sustained_db_ / kSustainDb, 0.0, 1.0);
        limiter_.set_release(release * slow);
        low_gain_.set_release_coeff(dsp::time_constant_coeff(release * slow, sample_rate()));
        guard_.set_release(release);
    }

    dsp::LrBank bank_;
    std::uint32_t align_ = 0, look_ = 0;
    std::vector<double> input_[2], low_[2], high_[2];
    std::uint32_t input_pos_ = 0, band_pos_ = 0, clock_ = 0;
    dsp::LookaheadGain low_gain_;
    dsp::LookaheadLimiter limiter_;
    dsp::TruePeakGuard guard_;
    std::vector<double> ceiling_;  // per sample of the block

    double low_min_ = 1.0;     // the lows' least gain since collect()
    double window_db_ = 0.0;   // <= 0, since the release last looked
    double meter_db_ = 0.0;    // <= 0, since the last frame
    double sustain_keep_ = 0.0, sustained_db_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_two_band_limiter() { return std::make_unique<TwoBandLimiter>(); }

}  // namespace sonora::native::mastering2
