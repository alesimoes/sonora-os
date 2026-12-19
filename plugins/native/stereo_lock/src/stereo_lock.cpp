// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/native/stereo_lock.h"

#include <cmath>

#include "band_corrector.h"
#include "band_tracker.h"
#include "descriptor.h"
#include "sonora/dsp/crossover.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace stereo_lock;

// Gains, ballistics and crossover coefficients follow the parameters every
// this many samples; the gains are interpolated in between (no zipper).
constexpr std::uint32_t kControl = 32;
constexpr double kLn10Over20 = 0.11512925464970228;
// The wire <-> band-sum switch (ADR-0383 §2) crossfades this long.
constexpr double kEngageSeconds = 0.020;

class StereoLock final : public ProcessorBase {
public:
    StereoLock() : ProcessorBase(stereo_lock::descriptor()) { publish_levels(0, 1); }
    const UiHints* ui_hints() const noexcept override { return &stereo_lock::ui_hints(); }

protected:
    bool on_prepare() override {
        if (channels() > 2) return false;
        retune(true);
        window_ms_ = -1.0;
        engage_step_ = 1.0 / std::ceil(kEngageSeconds * sample_rate());
        on_reset();
        return true;
    }

    void on_reset() noexcept override {
        bank_.reset();
        for (std::uint32_t b = 0; b < kBands; ++b) {
            in_[b].reset();
            out_[b].reset();
            fix_[b].reset();
            bal_in_[b] = bal_out_[b] = 0.0f;
            corr_in_[b] = corr_out_[b] = 0.0f;
        }
        engage_ = wants_engaged() ? 1.0 : 0.0;
        engage_target_ = engage_;
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (jump && index >= kXover1 && index < kXover1 + kCrossovers && channels() == 2) retune(false);
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        if (channels() == 1) {
            for (std::uint32_t k = 0; k < frames; ++k) out[0][k] = in[0][k];
            return;
        }
        for (std::uint32_t pos = 0; pos < frames; pos += kControl) {
            const std::uint32_t m = frames - pos < kControl ? frames - pos : kControl;
            control(m);
            for (std::uint32_t i = 0; i < m; ++i) sample(in, out, pos, i);
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        if (channels() != 2) return;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            // Below the floor the readings freeze (ADR-0383 step 1).
            if (in_[b].active()) {
                bal_in_[b] = static_cast<float>(in_[b].balance_db());
                corr_in_[b] = static_cast<float>(in_[b].correlation());
            }
            if (out_[b].active()) {
                bal_out_[b] = static_cast<float>(out_[b].balance_db());
                corr_out_[b] = static_cast<float>(out_[b].correlation());
            }
        }
        t.curve(kCurveBalanceIn, bal_in_, kBands);
        t.curve(kCurveBalanceOut, bal_out_, kBands);
        t.curve(kCurveCorrIn, corr_in_, kBands);
        t.curve(kCurveCorrOut, corr_out_, kBands);
    }

private:
    // The banks' coefficients from the smoothed crossovers; the state is
    // kept, so a live sweep neither steps nor restarts the filters.
    void retune(bool fresh) noexcept {
        double hz[kCrossovers];
        for (std::uint32_t i = 0; i < kCrossovers; ++i) hz[i] = smoother(kXover1 + i).current();
        dsp::order_crossovers(hz, kCrossovers, sample_rate());
        if (fresh) bank_.prepare(sample_rate(), kBands, hz);
        else bank_.retune(sample_rate(), hz);
    }

    // Engaged while a band may correct or still does, and MIX lets it through.
    // Idle by settings, the output is the input, bit for bit; engaged, it is
    // the bands' sum, whose all-pass phase the corrections need (ADR-0383 §2).
    bool wants_engaged() const noexcept {
        if (!(value(kMix) > 0.0f)) return false;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            if (value(band_param(b, kFieldBalance)) >= 0.5f || value(band_param(b, kFieldAmount)) > 0.0f) return true;
            if (!fix_[b].idle()) return true;
        }
        return false;
    }

    double block_coefficient(double ms, std::uint32_t m) const noexcept {
        const double tau = ms * 1e-3 * sample_rate();
        return tau < 1.0 ? 1.0 : 1.0 - std::exp(-static_cast<double>(m) / tau);
    }

    void control(std::uint32_t m) noexcept {
        bool moved = false;
        for (std::uint32_t i = 0; i < kCrossovers; ++i) {
            moved |= smoother(kXover1 + i).moving();
            smoother(kXover1 + i).advance(m);
        }
        if (moved) retune(false);

        const double window = smoother(kWindow).advance(m);
        if (window != window_ms_) {
            window_ms_ = window;
            const double a = BandTracker::coefficient(window, sample_rate());
            for (std::uint32_t b = 0; b < kBands; ++b) {
                in_[b].set_coefficient(a);
                out_[b].set_coefficient(a);
            }
        }
        const Ballistics bal{block_coefficient(smoother(kAttack).advance(m), m),
                             block_coefficient(smoother(kRelease).advance(m), m)};
        const double threshold = smoother(kThreshold).advance(m);
        for (std::uint32_t b = 0; b < kBands; ++b) {
            BandSettings s;
            s.balance = value(band_param(b, kFieldBalance)) >= 0.5f;
            s.max_db = smoother(band_param(b, kFieldMax)).advance(m);
            s.target = smoother(band_param(b, kFieldTarget)).advance(m);
            s.amount = smoother(band_param(b, kFieldAmount)).advance(m) * 0.01;
            s.threshold = threshold;
            in_[b].flush();
            out_[b].flush();
            fix_[b].update(in_[b], s, bal, m);
        }
        engage_target_ = wants_engaged() ? 1.0 : 0.0;
    }

    double next_engage() noexcept {
        if (engage_ < engage_target_) {
            engage_ += engage_step_;
            if (engage_ > engage_target_) engage_ = engage_target_;
        } else if (engage_ > engage_target_) {
            engage_ -= engage_step_;
            if (engage_ < engage_target_) engage_ = engage_target_;
        }
        return engage_;
    }

    double output_gain() noexcept {
        ParamSmoother& o = smoother(kOutput);
        if (!o.moving() && o.current() == out_db_) return out_gain_;
        out_db_ = o.next();
        // Exactly one at 0 dB, so a neutral setting stays bit-exact.
        out_gain_ = out_db_ == 0.0 ? 1.0 : std::exp(out_db_ * kLn10Over20);
        return out_gain_;
    }

    void sample(const float* const* in, float* const* out, std::uint32_t pos, std::uint32_t i) noexcept {
        const std::uint32_t k = pos + i;
        const double l = in[0][k], r = in[1][k];
        double bl[dsp::kMaxCrossoverBands], br[dsp::kMaxCrossoverBands];
        bank_.process(0, l, bl);
        bank_.process(1, r, br);
        const double mix = smoother(kMix).next() * 0.01;
        double sum_l = 0.0, sum_r = 0.0, ap_l = 0.0, ap_r = 0.0;
        for (std::uint32_t b = 0; b < kBands; ++b) {
            ap_l += bl[b];
            ap_r += br[b];
            in_[b].tick(bl[b], br[b]);
            double dl = 0.0, dr = 0.0;
            if (!fix_[b].idle()) fix_[b].apply(i, bl[b], br[b], dl, dr);
            dl *= mix;
            dr *= mix;
            out_[b].tick(bl[b] + dl, br[b] + dr);
            sum_l += dl;
            sum_r += dr;
        }
        const double g = output_gain();
        const double e = next_engage();
        // Idle: in + 0.0 is in, exactly, a wire. Engaged: the bands' sum
        // plus the corrections, each band's correction in phase with the
        // band it corrects.
        double yl = l + sum_l, yr = r + sum_r;
        if (e != 0.0) {
            yl += e * (ap_l - l);
            yr += e * (ap_r - r);
        }
        if (g != 1.0) {
            yl *= g;
            yr *= g;
        }
        out[0][k] = static_cast<float>(yl);
        out[1][k] = static_cast<float>(yr);
    }

    // Both channels through one bank: the same coefficients by construction.
    dsp::LrBank bank_;
    stereo_lock::BandTracker in_[kBands], out_[kBands];
    stereo_lock::BandCorrector fix_[kBands];
    double window_ms_ = -1.0;
    double engage_ = 0.0, engage_target_ = 0.0, engage_step_ = 1.0 / 960.0;
    double out_db_ = 0.0;
    double out_gain_ = 1.0;
    float bal_in_[kBands] = {}, bal_out_[kBands] = {};
    float corr_in_[kBands] = {}, corr_out_[kBands] = {};
};

}  // namespace

std::unique_ptr<Processor> make_stereo_lock() { return std::make_unique<StereoLock>(); }

}  // namespace sonora::native
