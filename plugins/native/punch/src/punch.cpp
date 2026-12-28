// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/punch.h"

#include <cmath>
#include <vector>

#include "colour.h"
#include "curves.h"
#include "descriptor.h"
#include "envelope.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace punch;

constexpr std::uint32_t kMaxCh = 2;
// Attack and release reach the envelope every this many base-rate samples.
constexpr std::uint32_t kControl = 16;
constexpr double kDetectorHpfHz = 100.0;

class Punch final : public ProcessorBase {
public:
    Punch() : ProcessorBase(descriptor_table()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &hints_table(); }
    const ResponseModel* response() const noexcept override { return punch_response(); }

protected:
    // The deepest reduction since the last frame: a 50 us attack is over
    // long before the block's last sample.
    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterGr, static_cast<float>(gr_peak_db_));
        gr_peak_db_ = 0.0;
    }

    bool on_prepare() override {
        long q = std::lround(value(kQuality));
        q = q < 0 ? 0 : (q > 2 ? 2 : q);
        factor_ = kFactors[q];
        const std::uint32_t chs = channels();
        latency_ = 0;
        if (factor_ > 1) {
            // The input's channels, then the key's, so a keyed detector sees
            // what an unkeyed one would.
            const double passband = std::fmin(0.4535, 20000.0 / sample_rate());
            if (!os_.prepare(factor_, 2 * chs, max_frames(), passband)) return false;
            latency_ = os_.latency();
        }
        set_latency(latency_);
        const double fs = sample_rate() * factor_;
        hpf_coeffs_.set(dsp::to_svf(dsp::design_matched(
            {dsp::Shape::HighPass, kDetectorHpfHz, 0.7071067811865476, 0.0}, fs)));
        for (auto& c : colour_) c.prepare(fs);
        for (std::uint32_t c = 0; c < chs; ++c) {
            dry_[c].prepare(latency_ + 1);
            buf_[c].assign(factor_ == 1 ? max_frames() : 0, 0.0);
        }
        for (auto& w : wet_) w.assign(max_frames(), 0.0f);
        update_times();
        return true;
    }

    void on_reset() noexcept override {
        os_.reset();
        for (std::uint32_t c = 0; c < kMaxCh; ++c) {
            env_[c].reset();
            hpf_[c].reset();
            colour_[c].reset();
        }
        for (auto& d : dry_) d.reset();
        gr_peak_db_ = 0.0;
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        // The position changes what the times mean (opto, all buttons).
        if (index == kRatio || (jump && (index == kAttack || index == kRelease))) update_times();
    }

    void render(const float* const* in, float* const* out, const float* const* sc, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const std::uint32_t f = factor_;
        const bool keyed = value(kExternalSc) >= 0.5f;
        const int ratio_choice = static_cast<int>(std::lround(value(kRatio)));
        const int mode_choice = static_cast<int>(std::lround(value(kDistortion)));
        const bool all = ratio_choice == kRatioAll;
        // All buttons colours even with the switch on clean.
        const int mode = all && mode_choice == kClean ? kOdd : mode_choice;
        const double drive = all ? kAllDrive : 1.0;
        const Curve& curve = curve_of(ratio_choice);

        double* y[kMaxCh] = {nullptr, nullptr};
        const double* key_hi[kMaxCh] = {nullptr, nullptr};
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (f > 1) {
                y[c] = os_.up(c, in[c], frames);
                // Upsampled keyed or not, so the switch never starts the
                // detector from a stale history.
                key_hi[c] = os_.up(chs + c, sc[c], frames);
            } else {
                double* b = buf_[c].data();
                for (std::uint32_t n = 0; n < frames; ++n) b[n] = in[c][n];
                y[c] = b;
            }
        }

        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            const bool moving = smoother(kAttack).moving() || smoother(kRelease).moving();
            smoother(kAttack).advance(m);
            smoother(kRelease).advance(m);
            if (moving) update_times();
            for (std::uint32_t n = pos; n < pos + m; ++n) {
                const double gin = dsp::db_to_gain(smoother(kInput).next());
                const double gout = dsp::db_to_gain(smoother(kOutput).next());
                const double hpw = smoother(kScHpf).next();
                const double link = smoother(kLink).next();
                const dsp::SvfState::Derived& d = hpf_coeffs_.next();
                for (std::uint32_t j = n * f; j < (n + 1) * f; ++j) {
                    double level[kMaxCh] = {-400.0, -400.0};
                    double loudest = -400.0;
                    for (std::uint32_t c = 0; c < chs; ++c) {
                        double s;
                        if (f > 1) s = keyed ? key_hi[c][j] : y[c][j];
                        else s = keyed ? sc[c][n] : y[c][j];
                        const double h = hpf_[c].tick(d, s);
                        s += hpw * (h - s);
                        level[c] = dsp::gain_to_db(std::fabs(s * gin), -400.0);
                        if (level[c] > loudest) loudest = level[c];
                    }
                    for (std::uint32_t c = 0; c < chs; ++c) {
                        const double x = link * loudest + (1.0 - link) * level[c];
                        const double want =
                            x - dsp::compressor_curve_db(x, curve.threshold_db, curve.ratio, curve.knee_db);
                        const double gr = env_[c].process(want);
                        if (gr > gr_peak_db_) gr_peak_db_ = gr;
                        const double cell = y[c][j] * gin * dsp::db_to_gain(-gr);
                        y[c][j] = colour_[c].process(cell, mode, drive) * gout;
                    }
                }
            }
        }

        for (std::uint32_t c = 0; c < chs; ++c) {
            if (f > 1) os_.down(c, wet_[c].data(), frames);
        }
        for (std::uint32_t n = 0; n < frames; ++n) {
            const double mix = smoother(kMix).next() * 0.01;
            for (std::uint32_t c = 0; c < chs; ++c) {
                // The dry signal delayed by the latency, so Mix never combs.
                double dry = in[c][n];
                if (latency_ > 0) {
                    dry_[c].push(in[c][n]);
                    dry = dry_[c].read(latency_);
                }
                const double w = f > 1 ? static_cast<double>(wet_[c][n]) : y[c][n];
                out[c][n] = static_cast<float>(dry + mix * (w - dry));
            }
        }
    }

private:
    void update_times() noexcept {
        const int r = static_cast<int>(std::lround(value(kRatio)));
        const double a = smoother(kAttack).current() * 1e-3;
        const double rel = smoother(kRelease).current() * 1e-3;
        for (auto& e : env_) e.set_times(a, rel, r == kRatio10Opto, r == kRatioAll, sample_rate() * factor_);
    }

    dsp::Oversampler os_;
    dsp::SvfRamp hpf_coeffs_;
    dsp::SvfState hpf_[kMaxCh];
    Envelope env_[kMaxCh];
    Colour colour_[kMaxCh];
    dsp::DelayLine dry_[kMaxCh];
    std::vector<double> buf_[kMaxCh];
    std::vector<float> wet_[kMaxCh];
    std::uint32_t factor_ = 1;
    std::uint32_t latency_ = 0;
    double gr_peak_db_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_punch() { return std::make_unique<Punch>(); }

}  // namespace sonora::native
