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
        on_reset();
        return true;
    }

    void on_reset() noexcept override {
        bank_.reset();
        for (std::uint32_t b = 0; b < kBands; ++b) {
            in_[b].reset();
            out_[b].reset();
            fix_[b].reset();
            bal_in_[b] = bal_out_[b] = kNoReading;
            corr_in_[b] = corr_out_[b] = kNoReading;
        }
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
            // Below the floor there is no reading (ADR-0383 step 1, Amendment
            // 1): the panel shows "--", never a stale value as if live.
            const bool in_on = in_[b].active(), out_on = out_[b].active();
            bal_in_[b] = in_on ? static_cast<float>(in_[b].balance_db()) : kNoReading;
            corr_in_[b] = in_on ? static_cast<float>(in_[b].correlation()) : kNoReading;
            bal_out_[b] = out_on ? static_cast<float>(out_[b].balance_db()) : kNoReading;
            corr_out_[b] = out_on ? static_cast<float>(out_[b].correlation()) : kNoReading;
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

    double block_coefficient(double ms, std::uint32_t m) const noexcept {
        const double tau = ms * 1e-3 * sample_rate();
        return tau < 1.0 ? 1.0 : 1.0 - std::exp(-static_cast<double>(m) / tau);
    }

    void control(std::uint32_t m) noexcept {
        guard();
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
    }

    // Once a block: filter tails flushed to zero (no denormal stall in a
    // silent tail), and a state gone non-finite starts over rather than
    // poisoning every later sample. The base already replaces non-finite
    // input, so this is the last line, not the first.
    void guard() noexcept {
        bank_.flush();
        bool ok = bank_.finite();
        for (std::uint32_t b = 0; b < kBands; ++b) ok = ok && in_[b].finite() && out_[b].finite();
        if (!ok) on_reset();
    }

    double output_gain() noexcept {
        ParamSmoother& o = smoother(kOutput);
        if (!o.moving() && o.current() == out_db_) return out_gain_;
        out_db_ = o.next();
        // Exactly one at 0 dB: no multiply, no rounding.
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
        // Always the bands' sum (ADR-0383 §2): every correction is in phase
        // with its band, and the all-pass phase never switches in or out.
        double yl = ap_l + sum_l, yr = ap_r + sum_r;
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
    double out_db_ = 0.0;
    double out_gain_ = 1.0;
    float bal_in_[kBands] = {}, bal_out_[kBands] = {};
    float corr_in_[kBands] = {}, corr_out_[kBands] = {};
};

}  // namespace

std::unique_ptr<Processor> make_stereo_lock() { return std::make_unique<StereoLock>(); }

}  // namespace sonora::native
