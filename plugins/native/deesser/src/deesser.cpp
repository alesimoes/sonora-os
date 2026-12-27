// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/deesser.h"

#include <cmath>
#include <cstdint>
#include <cstring>

#include "sonora/dsp/biquad.h"
#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace deesser;

const char* const kOffOn[] = {"off", "on"};
const char* const kModes[] = {"band", "wide"};
const char* const kDetects[] = {"absolute", "relative"};
const char* const kShapes[] = {"bell", "shelf"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"mode", "Mode", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kModes, 2},
    {"frequency", "Frequency", Unit::Hertz, Taper::Log, 2000.0f, 16000.0f, 6500.0f, 20.0f, true, false, false, "%.0f Hz", nullptr, 0},
    {"q", "Width (Q)", Unit::Ratio, Taper::Log, 0.5f, 4.0f, 1.4f, 20.0f, true, false, false, "%.2f", nullptr, 0},
    {"threshold", "Threshold", Unit::Decibel, Taper::Linear, -60.0f, 0.0f, -30.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"ratio", "Ratio", Unit::Ratio, Taper::Log, 1.0f, 20.0f, 4.0f, 20.0f, true, false, false, "%.1f:1", nullptr, 0},
    {"knee", "Knee", Unit::Decibel, Taper::Linear, 0.0f, 24.0f, 6.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"range", "Range", Unit::Decibel, Taper::Linear, 0.0f, 40.0f, 12.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"attack", "Attack", Unit::Milliseconds, Taper::Log, 0.05f, 50.0f, 0.5f, 20.0f, true, false, false, "%.2f ms", nullptr, 0},
    {"release", "Release", Unit::Milliseconds, Taper::Log, 5.0f, 1000.0f, 60.0f, 20.0f, true, false, false, "%.0f ms", nullptr, 0},
    {"link", "Stereo link", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 100.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 12.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"listen", "Listen", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    // State version 2 (ADR-0390). Default and absent value are the old sound.
    {"detect", "Detection", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kDetects, 2, 0.0f},
    {"sensitivity", "Sensitivity", Unit::Decibel, Taper::Linear, -30.0f, 0.0f, -12.0f, 20.0f, true, false, false, "%.1f dB", nullptr, 0},
    {"shape", "Cut shape", Unit::Choice, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kShapes, 2, 0.0f},
    {"listen_removed", "Listen removed", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2, 0.0f},
};

const Descriptor kDesc = {"org.sonora.deesser", "AS De-esser", "Dynamics", 2, kParams, kParamCount, 1, 2, false};

constexpr std::uint32_t kControl = 16;
constexpr std::uint32_t kMaxCh = 2;
// The detector's RMS window is a few periods of the band's own centre, so
// the ripple at twice that frequency stays near 0.2 dB at any setting,
// while the lag it adds stays small against a 5 ms attack.
constexpr double kWindowPeriods = 3.0;
constexpr double kNoLevelDb = -400.0;  // no key at all: far under any trigger

// What an editor draws (ui_hints.h): sections, the gain-reduction and level
// meters (ADR-0272 slots 0, 1, 2), the sibilance meter (slot 3: how far the
// detector stands over its trigger point) and the static transfer curve, which
// the host's control thread writes from the ResponseModel, never process().
constexpr std::uint32_t kMeterGr = 0, kMeterIn = 1, kMeterOut = 2, kMeterSibilance = 3;
constexpr float kSibilanceSpanDb = 24.0f;
const MeterDecl kMeters[] = {kGainReductionMeter, kInputMeter, kOutputMeter,
                             {"sibilance", "Sibilance over the trigger", "dB", MeterKind::Other, -kSibilanceSpanDb,
                              kSibilanceSpanDb}};
const CurveDecl kCurves[] = {{"transfer", "Transfer curve", "dB", "dB", 128, false, -60.0f, 0.0f, -60.0f, 12.0f}};
const ParamHint kHints[] = {
    {"mode", "Detector", Widget::Choice, nullptr},
    {"frequency", "Detector", Widget::Knob, "transfer"},
    {"q", "Detector", Widget::Knob, nullptr},
    {"threshold", "Compressor", Widget::Knob, "transfer"},
    {"ratio", "Compressor", Widget::Knob, "transfer"},
    {"knee", "Compressor", Widget::Knob, "transfer"},
    {"range", "Compressor", Widget::Knob, "transfer"},
    {"attack", "Timing", Widget::Knob, nullptr},
    {"release", "Timing", Widget::Knob, nullptr},
    {"link", "Stereo", Widget::Knob, nullptr},
    {"output", "Output", Widget::Knob, "transfer"},
    {"listen", "Output", Widget::Switch, nullptr},
    {"detect", "Detector", Widget::Choice, "transfer"},
    {"sensitivity", "Detector", Widget::Knob, "transfer"},
    {"shape", "Compressor", Widget::Choice, nullptr},
    {"listen_removed", "Output", Widget::Switch, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 4, kCurves, 1};

// 10 log10(x) for x > 0 by the atanh series on the mantissa folded to
// [sqrt(1/2), sqrt(2)): ln m = 2 (z + z^3/3 + z^5/5 + z^7/7) with
// z = (m - 1) / (m + 1), |z| < 0.172, so the series' error is under 3e-8 of
// ln m. It runs once per sample and channel on the detector's level; the
// libm log10 was a fifth of the block's cost (measured).
inline double ten_log10(double x) noexcept {
    std::uint64_t bits;
    std::memcpy(&bits, &x, sizeof bits);
    int e = static_cast<int>((bits >> 52) & 0x7ff) - 1023;
    bits = (bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;
    double m;
    std::memcpy(&m, &bits, sizeof m);
    if (m > 1.4142135623730951) {
        m *= 0.5;
        ++e;
    }
    const double z = (m - 1.0) / (m + 1.0);
    const double z2 = z * z;
    const double ln_m = 2.0 * z * (1.0 + z2 * (1.0 / 3.0 + z2 * (0.2 + z2 * (1.0 / 7.0))));
    constexpr double kLn2 = 0.6931471805599453;
    constexpr double kTenOverLn10 = 4.342944819032518;
    return kTenOverLn10 * (ln_m + e * kLn2);
}

class Deesser final : public ProcessorBase {
public:
    Deesser() : ProcessorBase(kDesc) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }
    const ResponseModel* response() const noexcept override { return deesser_response(); }

protected:
    void on_publish(Telemetry& t) noexcept override {
        // The channel that is cut most: a source on the right alone reads too.
        double red = 0.0;
        for (std::uint32_t c = 0; c < channels(); ++c) red = std::fmax(red, red_[c]);
        t.meter(kMeterGr, static_cast<float>(red));
        const double over = std::fmin(kSibilanceSpanDb, std::fmax(-kSibilanceSpanDb, over_peak_));
        t.meter(kMeterSibilance, static_cast<float>(over));
        over_peak_ = kNoLevelDb;
    }

    bool on_prepare() override {
        update_detector(0, true);
        update_times();
        design_cuts(kMaxCh, 0, true);
        out_gain_ = dsp::db_to_gain(smoother(kOutput).current());
        return true;
    }

    void on_reset() noexcept override {
        for (std::uint32_t c = 0; c < kMaxCh; ++c) {
            key_[c].reset();
            cut_[c].reset();
            ms_[c].reset();
            full_ms_[c].reset();
            det_[c].reset(0.0);
            red_[c] = 0.0;
        }
        over_peak_ = kNoLevelDb;
        design_cuts(kMaxCh, 0, true);
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (!jump) return;
        if (index == kFrequency || index == kQ) {
            update_detector(0, true);
            design_cuts(kMaxCh, 0, true);
        }
        // Both arrive here from the bottom of a declick: another detector, or
        // another filter, starts from rest.
        if (index == kDetect) {
            update_detector(0, true);
            for (std::uint32_t c = 0; c < kMaxCh; ++c) {
                key_[c].reset();
                ms_[c].reset();
                full_ms_[c].reset();
            }
        }
        if (index == kShape) {
            for (auto& f : cut_) f.reset();
            design_cuts(kMaxCh, 0, true);
        }
        if (index == kAttack || index == kRelease) update_times();
        if (index == kOutput) out_gain_ = dsp::db_to_gain(smoother(kOutput).current());
    }

    void render(const float* const* in, float* const* out, const float* const*,
                std::uint32_t, std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const bool wide = value(kMode) >= 0.5f;
        const bool listen = value(kListen) >= 0.5f;
        const bool removed = value(kListenRemoved) >= 0.5f;
        const bool relative = value(kDetect) >= 0.5f;
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            const bool fq_moving = smoother(kFrequency).moving() || smoother(kQ).moving();
            if (fq_moving) {
                update_detector(m, false);
            } else {
                smoother(kFrequency).advance(m);
                smoother(kQ).advance(m);
            }
            const bool tmov = smoother(kAttack).moving() || smoother(kRelease).moving();
            smoother(kAttack).advance(m);
            smoother(kRelease).advance(m);
            if (tmov) update_times();
            // The output trim moves linearly in gain between block ends, so
            // the exp runs once per block and only while it moves.
            double out_end = out_gain_;
            if (smoother(kOutput).moving()) out_end = dsp::db_to_gain(smoother(kOutput).advance(m));
            else smoother(kOutput).advance(m);
            const double out_step = (out_end - out_gain_) / static_cast<double>(m);
            // The cut filter takes the reduction reached at the end of the last
            // block: a lag of at most kControl samples (0.33 ms at 48 kHz),
            // which wide mode, where the gain is per sample, does not have.
            if (!wide && !listen) design_cuts(chs, m, false, fq_moving);
            for (std::uint32_t i = 0; i < m; ++i) {
                const std::uint32_t k = pos + i;
                out_gain_ += out_step;
                const double threshold = smoother(kThreshold).next();
                const double sensitivity = smoother(kSensitivity).next();
                const double thr = relative ? sensitivity : threshold;
                const double ratio = smoother(kRatio).next();
                const double knee = smoother(kKnee).next();
                const double range = smoother(kRange).next();
                const double link = smoother(kLink).next() * 0.01;
                const dsp::SvfState::Derived& dk = key_ramp_.next();

                double key[kMaxCh], lvl[kMaxCh];
                double lmax = kNoLevelDb;
                for (std::uint32_t c = 0; c < chs; ++c) {
                    key[c] = key_[c].tick(dk, in[c][k]);
                    const double band_ms = ms_[c].process(key[c]);
                    if (relative) {
                        const double full_ms = full_ms_[c].process(in[c][k]);
                        lvl[c] = full_ms > kFloorMs ? ten_log10((band_ms + 1e-30) / full_ms) : kNoLevelDb;
                    } else {
                        // Times two: a sine reads its peak level, as the
                        // threshold of a peak detector would.
                        lvl[c] = ten_log10(2.0 * band_ms + 1e-30);
                    }
                    if (lvl[c] > lmax) lmax = lvl[c];
                }
                if (lmax - thr > over_peak_) over_peak_ = lmax - thr;
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const double x = link * lmax + (1.0 - link) * lvl[c];
                    double cdb = x - dsp::compressor_curve_db(x, thr, ratio, knee);
                    if (cdb > range) cdb = range;
                    red_[c] = det_[c].process(cdb);
                    const double dry = in[c][k];
                    double y;
                    if (listen) y = key[c];
                    else if (wide) y = dry * dsp::db_to_gain(-red_[c]);
                    else y = cut_[c].tick(cut_ramp_[c].next(), dry);
                    if (removed && !listen) y = dry - y;
                    out[c][k] = static_cast<float>(y * out_gain_);
                }
            }
            out_gain_ = out_end;
        }
    }

private:
    void update_detector(std::uint32_t m, bool jump) noexcept {
        const double f = jump ? smoother(kFrequency).current() : smoother(kFrequency).advance(m);
        const double q = jump ? smoother(kQ).current() : smoother(kQ).advance(m);
        const bool relative = value(kDetect) >= 0.5f;
        // The relative key is all the shelf cuts, as a Butterworth high-pass.
        const dsp::FilterSpec spec = relative
            ? dsp::FilterSpec{dsp::Shape::HighPass, f * kCrossoverRatio, 0.7071067811865476, 0.0}
            : dsp::FilterSpec{dsp::Shape::BandPass, f, q, 0.0};
        const auto c = dsp::to_svf(dsp::design_matched(spec, sample_rate()));
        if (jump) key_ramp_.set(c);
        else key_ramp_.ramp_to(c, m);
        const double tau = relative ? kRelativeWindowS : kWindowPeriods / f;
        for (auto& w : ms_) w.set_time(tau, sample_rate());
        for (auto& w : full_ms_) w.set_time(kRelativeWindowS, sample_rate());
    }
    // Each channel's cut at the reduction it has reached: the bell at the
    // detector's frequency and width, or the shelf above the crossover. Zero
    // reduction is a 0 dB design, which is the identity.
    void design_cuts(std::uint32_t chs, std::uint32_t m, bool jump, bool force = true) noexcept {
        const bool shelf = value(kShape) >= 0.5f;
        const double f = smoother(kFrequency).current();
        const double q = smoother(kQ).current();
        dsp::SvfCoeffs b;
        double designed = -1.0;  // the reduction `b` is for; linked channels share one design
        for (std::uint32_t c = 0; c < chs; ++c) {
            // A redesign costs more than the block's filtering; below 0.002 dB
            // of change (and with the frequency and width still) the last
            // design stands.
            if (!jump && !force && std::fabs(red_[c] - cut_red_[c]) < 0.002) continue;
            cut_red_[c] = red_[c];
            if (red_[c] != designed) {
                const dsp::FilterSpec spec = shelf
                    ? dsp::FilterSpec{dsp::Shape::HighShelf, f * kCrossoverRatio, kShelfQ, -red_[c]}
                    : dsp::FilterSpec{dsp::Shape::Peak, f, q, -red_[c]};
                b = dsp::to_svf(dsp::design_matched(spec, sample_rate()));
                designed = red_[c];
            }
            if (jump) cut_ramp_[c].set(b);
            else cut_ramp_[c].ramp_to(b, m);
        }
    }
    void update_times() noexcept {
        const double a = smoother(kAttack).current() * 1e-3;
        const double r = smoother(kRelease).current() * 1e-3;
        for (auto& d : det_) d.set_times(a, r, sample_rate());
    }

    // The floor as a mean square, sine-calibrated like the levels: 10^(dB/10) / 2.
    static constexpr double kFloorMs = 0.5e-7;
    static_assert(kRelativeFloorDb == -70.0, "kFloorMs is kRelativeFloorDb as a mean square");

    dsp::SvfRamp key_ramp_, cut_ramp_[kMaxCh];
    dsp::SvfState key_[kMaxCh], cut_[kMaxCh];
    dsp::MeanSquare ms_[kMaxCh], full_ms_[kMaxCh];
    dsp::BranchingSmoother det_[kMaxCh];
    double red_[kMaxCh] = {0.0, 0.0};
    double cut_red_[kMaxCh] = {0.0, 0.0};
    double over_peak_ = kNoLevelDb;  // since the last frame, dB over the trigger
    double out_gain_ = 1.0;
};

}  // namespace

std::unique_ptr<Processor> make_deesser() { return std::make_unique<Deesser>(); }

}  // namespace sonora::native
