// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/clip.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "clip_curve.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace clip;
using clip_curve::Knee;

const char* const kQualities[] = {"eco (2x)", "standard (4x)", "high (8x)", "off (no latency)"};
const char* const kOffOn[] = {"off", "on"};

const ParamInfo kParams[kParamCount] = {
    kBypassParam,
    {"input", "Input", Unit::Decibel, Taper::Linear, 0.0f, 18.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"ceiling", "Ceiling", Unit::Decibel, Taper::Linear, -12.0f, 0.0f, -1.0f, 20.0f, true, false, false, "%.1f dBFS", nullptr, 0},
    {"softness", "Softness", Unit::Percent, Taper::Linear, 0.0f, 100.0f, 40.0f, 20.0f, true, false, false, "%.0f %%", nullptr, 0},
    {"quality", "Quality", Unit::Choice, Taper::Stepped, 0.0f, 3.0f, 3.0f, 0.0f, false, true, false, "%.0f", kQualities, 4},
    {"link", "Link", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    {"output", "Output", Unit::Decibel, Taper::Linear, -12.0f, 6.0f, 0.0f, 20.0f, true, false, false, "%+.1f dB", nullptr, 0},
    {"match", "Match level", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
    {"delta", "Delta listen", Unit::Toggle, Taper::Stepped, 0.0f, 1.0f, 0.0f, 0.0f, false, false, true, "%.0f", kOffOn, 2},
};

const Descriptor kDesc = {"org.sonora.clip", "AS Clip", "Dynamics", 1, kParams, kParamCount, 1, 2, false};

const MeterDecl kMeters[] = {kGainReductionMeter, kOutputMeter};
const ParamHint kHints[] = {
    {"input", "Level", Widget::Knob, nullptr},
    {"ceiling", "Level", Widget::Knob, nullptr},
    {"softness", "Level", Widget::Knob, nullptr},
    {"quality", "Mode", Widget::Choice, nullptr},
    {"link", "Mode", Widget::Switch, nullptr},
    {"output", "Level", Widget::Knob, nullptr},
    {"match", "Listen", Widget::Switch, nullptr},
    {"delta", "Listen", Widget::Switch, nullptr},
};
const UiHints kUi = {kHints, sizeof kHints / sizeof kHints[0], kMeters, 2, nullptr, 0};

constexpr std::uint32_t kMaxCh = 2;
constexpr double kTrimAim = 0.995;   // the filtered peak is held this close under the ceiling
constexpr double kTrimDead = 0.97;   // below this the trim may recover; between, it holds
constexpr double kTrimFloor = 0.25;  // -12 dB: never more, whatever the input
constexpr double kTrimTau = 0.3;     // seconds for the trim to recover

class Clip final : public ProcessorBase {
public:
    Clip() : ProcessorBase(kDesc) { publish_levels(kNoSlot, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUi; }

protected:
    void on_publish(Telemetry& t) noexcept override {
        const double gr = min_ratio_ < 1.0 ? -20.0 * std::log10(std::fmax(min_ratio_, 1e-9)) : 0.0;
        t.meter(kMeterGr, static_cast<float>(gr));
        min_ratio_ = 1.0;
    }

    bool on_prepare() override {
        long q = std::lround(value(kQuality));
        q = q < 0 ? 0 : (q > 3 ? 3 : q);
        factor_ = kFactors[q];
        const double passband = std::fmin(0.4535, 20000.0 / sample_rate());
        if (factor_ > 1) {
            if (!os_.prepare(factor_, channels(), max_frames(), passband)) return false;
            set_latency(os_.latency());
            dry_len_ = os_.latency() + 1;
        } else {
            set_latency(0);
            dry_len_ = 1;
        }
        for (auto& v : dry_) v.assign(dry_len_, 0.0f);
        dry_pos_ = 0;
        knee_.assign(max_frames(), Knee{});
        knee_os_.assign(max_frames(), Knee{});
        trim_ = trim_target_ = 1.0;
        release_ = std::exp(static_cast<double>(max_frames() < 128 ? max_frames() : 128) / (kTrimTau * sample_rate()));
        for (auto* v : {&in_gain_, &out_gain_}) v->assign(max_frames(), 1.0);
        for (auto& v : proc_) v.assign(max_frames(), 0.0);
        for (auto& v : scaled_) v.assign(max_frames(), 0.0f);
        wet_.assign(max_frames(), 0.0f);
        min_ratio_ = 1.0;
        return true;
    }

    void on_reset() noexcept override {
        os_.reset();
        for (auto& a : adaa_) a.reset();
        link_adaa_.reset();
        for (auto& v : dry_) std::fill(v.begin(), v.end(), 0.0f);
        dry_pos_ = 0;
        trim_ = trim_target_ = 1.0;
        min_ratio_ = 1.0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        fill_params(frames);
        const std::uint32_t chs = channels();
        const bool linked = chs > 1 && value(kLink) >= 0.5f;
        for (std::uint32_t c = 0; c < chs; ++c) {
            for (std::uint32_t k = 0; k < frames; ++k) {
                scaled_[c][k] = static_cast<float>(in[c][k] * in_gain_[k]);
            }
        }
        if (factor_ == 1) {
            run_off(in, frames, chs, linked);
        } else {
            run_oversampled(frames, chs, linked);
        }
        finish(in, out, frames, chs);
    }

private:
    // A parameter that is not moving gives the same value every sample: its
    // function once per block (the same bits, one exp instead of `frames`).
    template <class F>
    static void fill(ParamSmoother& sm, double* dst, std::uint32_t frames, F&& f) noexcept {
        if (sm.moving()) {
            for (std::uint32_t k = 0; k < frames; ++k) dst[k] = f(sm.next());
        } else {
            const double g = f(sm.next());
            for (std::uint32_t k = 0; k < frames; ++k) dst[k] = g;
        }
    }

    void fill_params(std::uint32_t frames) noexcept {
        fill(smoother(kInput), in_gain_.data(), frames, [](double v) noexcept { return dsp::db_to_gain(v); });
        fill(smoother(kOutput), out_gain_.data(), frames, [](double v) noexcept { return dsp::db_to_gain(v); });
        // The knee depends on two smoothed parameters: recomputed per sample
        // only while either moves.
        const bool moving = smoother(kCeiling).moving() || smoother(kSoftness).moving();
        for (std::uint32_t k = 0; k < frames; ++k) {
            const double cdb = smoother(kCeiling).next();
            const double s = smoother(kSoftness).next();
            knee_[k] = (moving || k == 0) ? clip_curve::make_knee(cdb, s) : knee_[0];
            // The oversampled curve sits `trim_` under the user's ceiling
            // (a linear scale of the whole knee), ramped over the block.
            const double t = trim_ + (trim_target_ - trim_) * static_cast<double>(k + 1) / static_cast<double>(frames);
            const Knee& u = knee_[k];
            knee_os_[k] = Knee{u.k * t, u.c * t, u.w * t, u.xe * t};
        }
        trim_ = trim_target_;
    }

    // Off: the input plus the ADAA of the residual; exactly the input below
    // the knee.
    void run_off(const float* const*, std::uint32_t frames, std::uint32_t chs, bool linked) noexcept {
        for (std::uint32_t k = 0; k < frames; ++k) {
            const Knee& n = knee_[k];
            if (linked) {
                const double x0 = scaled_[0][k], x1 = scaled_[1][k];
                const double m = std::fmax(std::fabs(x0), std::fabs(x1));
                const double rr = link_adaa_.tick(n, m);
                const double g = m > 1e-12 ? 1.0 + rr / m : 1.0;
                proc_[0][k] = x0 * g;
                proc_[1][k] = x1 * g;
            } else {
                for (std::uint32_t c = 0; c < chs; ++c) {
                    const double x = scaled_[c][k];
                    proc_[c][k] = x + adaa_[c].tick(n, x);
                }
            }
        }
    }

    void run_oversampled(std::uint32_t frames, std::uint32_t chs, bool linked) noexcept {
        double* x[kMaxCh] = {nullptr, nullptr};
        for (std::uint32_t c = 0; c < chs; ++c) x[c] = os_.up(c, scaled_[c].data(), frames);
        for (std::uint32_t k = 0; k < frames; ++k) {
            const Knee& n = knee_os_[k];
            for (std::uint32_t j = 0; j < factor_; ++j) {
                const std::uint32_t i = k * factor_ + j;
                if (linked) {
                    const double m = std::fmax(std::fabs(x[0][i]), std::fabs(x[1][i]));
                    const double rr = link_adaa_.tick(n, m);
                    const double g = m > 1e-12 ? 1.0 + rr / m : 1.0;
                    x[0][i] *= g;
                    x[1][i] *= g;
                } else {
                    // ADAA of the residual at the oversampled rate too: the
                    // knee's harmonics past the oversampled Nyquist fold back
                    // otherwise (measured floor -47 dBc at 2x without it).
                    for (std::uint32_t c = 0; c < chs; ++c) x[c][i] += adaa_[c].tick(n, x[c][i]);
                }
            }
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            os_.down(c, wet_.data(), frames);
            for (std::uint32_t k = 0; k < frames; ++k) proc_[c][k] = wet_[k];
        }
    }

    // Output gain, then the guard: the downsampling FIR rings past the
    // ceiling, so the ceiling is a hard clamp on the final sample.
    void finish(const float* const* in, float* const* out, std::uint32_t frames, std::uint32_t chs) noexcept {
        double min_ratio = min_ratio_;
        double pre_peak = 0.0;
        const bool match = value(kMatch) >= 0.5f, delta = value(kDelta) >= 0.5f;
        for (std::uint32_t c = 0; c < chs; ++c) {
            std::uint32_t pos = dry_pos_;
            for (std::uint32_t k = 0; k < frames; ++k) {
                const Knee& n = knee_[k];
                // Kept current whether heard or not, so switching Delta in
                // never plays a stale line.
                dry_[c][pos] = scaled_[c][k];
                pos = pos + 1 == dry_len_ ? 0 : pos + 1;
                const double dry = dry_[c][pos];
                const double pre = proc_[c][k] * out_gain_[k];
                pre_peak = std::fmax(pre_peak, std::fabs(pre));
                const double y = std::fmax(-n.c, std::fmin(n.c, pre));
                double heard = delta ? dry * out_gain_[k] - y : y;
                if (match) heard /= in_gain_[k];
                out[c][k] = static_cast<float>(heard);
                const double xin = std::fabs(in[c][k] * in_gain_[k]);
                // The stated curve at the input sample, not the output over
                // the input: the oversampler delays the output, so that ratio
                // compares two different moments (it read 180 dB at start-up).
                if (xin > n.k) min_ratio = std::fmin(min_ratio, clip_curve::curve(n, xin) / xin);
            }
        }
        dry_pos_ = (dry_pos_ + frames) % dry_len_;
        min_ratio_ = min_ratio;
        if (factor_ > 1 && frames > 0) servo_trim(pre_peak, knee_[frames - 1].c);
    }

    // The downsampler rings past the oversampled curve's flat top (by 2.5 to
    // 4 dB on a hard-clipped 5 kHz tone, measured), and a hard clamp on that
    // ringing aliases (-37 dBc). So the oversampled curve is trimmed until the
    // filtered peak just meets the ceiling and the clamp is a safety net:
    // down at once when the peak is over, back up slowly (kTrimTau). Linear
    // in the signal, so the correction is the ratio itself.
    void servo_trim(double peak, double ceiling) noexcept {
        const double want = kTrimAim * ceiling;
        if (peak > want) {
            trim_target_ = std::fmax(kTrimFloor, trim_ * want / peak);
        } else if (peak < kTrimDead * ceiling) {
            trim_target_ = std::fmin(1.0, trim_ * release_);
        } else {
            // Dead band: a trim that keeps stepping modulates the output
            // and shows as inharmonic sidebands (-51 dBc measured without).
            trim_target_ = trim_;
        }
    }

    dsp::Oversampler os_;
    clip_curve::ResidualAdaa adaa_[kMaxCh];
    clip_curve::ResidualAdaa link_adaa_;
    std::uint32_t factor_ = 1;
    double min_ratio_ = 1.0;
    std::vector<Knee> knee_, knee_os_;
    double trim_ = 1.0, trim_target_ = 1.0, release_ = 1.0;
    std::vector<double> in_gain_, out_gain_, proc_[kMaxCh];
    std::vector<float> scaled_[kMaxCh];
    std::vector<float> wet_;
    std::vector<float> dry_[kMaxCh];  // the gained input, delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_clip() { return std::make_unique<Clip>(); }

}  // namespace sonora::native
