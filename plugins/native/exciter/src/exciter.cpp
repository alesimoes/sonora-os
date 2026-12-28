// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Exciter (ADR-0411): the input, delayed by the oversampler's latency and
// otherwise untouched, plus what the side chain makes of it. Only the added
// signal goes through the oversampler's filters.
#include "sonora/native/exciter.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "descriptor.h"
#include "exciter_core.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace exciter;

constexpr std::uint32_t kFactors[] = {2, 4, 8, 1};
constexpr std::uint32_t kChunk = 32;  // samples between two filter retunings
constexpr double kListenRampS = 0.01;

class Exciter final : public ProcessorBase {
public:
    Exciter() : ProcessorBase(exciter::descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &exciter::ui_hints(); }

protected:
    bool on_prepare() override {
        const long q = std::clamp(std::lround(value(kQuality)), 0l, 3l);
        factor_ = kFactors[q];
        std::uint32_t latency = 0;
        if (factor_ > 1) {
            const double passband = std::fmin(0.4535, 20000.0 / sample_rate());
            if (!os_.prepare(factor_, channels(), max_frames(), passband)) return false;
            latency = os_.latency();
        }
        set_latency(latency);
        dry_len_ = latency + 1;
        for (auto& v : dry_) v.assign(dry_len_, 0.0f);
        for (auto& v : work_) v.assign(max_frames(), 0.0);
        high_gain_.assign(max_frames(), SideGain{});
        low_gain_.assign(max_frames(), SideGain{});
        output_.assign(max_frames(), 1.0);
        heard_dry_.set_ramp_samples(static_cast<std::uint32_t>(kListenRampS * sample_rate()));
        return chain_.prepare(sample_rate() * factor_);
    }

    void on_reset() noexcept override {
        if (factor_ > 1) os_.reset();
        chain_.reset();
        chain_.tune(smoother(kHighTune).current(), smoother(kLowTune).current(), 0);
        for (auto& v : dry_) std::fill(v.begin(), v.end(), 0.0f);
        dry_pos_ = 0;
        heard_dry_.reset(value(kListen) >= 0.5f ? 0.0 : 1.0);
        added_peak_ = 0.0;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        fill_gains(frames);
        set_listen();
        const std::uint32_t chs = channels();
        for (std::uint32_t pos = 0; pos < frames; pos += kChunk) {
            run_side(in, out, pos, std::min(kChunk, frames - pos));
        }
        double peak = added_peak_;
        std::uint32_t at = dry_pos_;
        for (std::uint32_t k = 0; k < frames; ++k) {
            const double dry_gain = heard_dry_.next(), gain = output_[k];
            for (std::uint32_t c = 0; c < chs; ++c) {
                dry_[c][at] = in[c][k];
                const double dry = dry_[c][at + 1 == dry_len_ ? 0 : at + 1];
                // out holds the added signal here (run_side); in never aliases it.
                const double wet = out[c][k];
                peak = std::fmax(peak, std::fabs(wet));
                out[c][k] = static_cast<float>((dry * dry_gain + wet) * gain);
            }
            at = at + 1 == dry_len_ ? 0 : at + 1;
        }
        dry_pos_ = at;
        added_peak_ = peak;
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterAdded, static_cast<float>(std::fmax(-120.0, dsp::gain_to_db(added_peak_))));
        added_peak_ = 0.0;
    }

private:
    // Listening to the added signal is for the ears only: a bounce always
    // gets the whole signal, from its first sample (ADR-0389 section 6).
    void set_listen() noexcept {
        if (transport().offline) {
            heard_dry_.reset(1.0);
            return;
        }
        const double target = value(kListen) >= 0.5f ? 0.0 : 1.0;
        if (target != heard_dry_.target()) heard_dry_.set_target(target);
    }

    void fill_gains(std::uint32_t frames) noexcept {
        side(kHighDrive, kHighMix, high_gain_.data(), frames);
        side(kLowDrive, kLowMix, low_gain_.data(), frames);
        ParamSmoother& o = smoother(kOutput);
        const bool moving = o.moving();
        for (std::uint32_t k = 0; k < frames; ++k) {
            const double db = o.next();
            output_[k] = (moving || k == 0) ? dsp::db_to_gain(db) : output_[0];
        }
    }

    void side(std::uint32_t drive, std::uint32_t mix, SideGain* dst, std::uint32_t frames) noexcept {
        const bool moving = smoother(drive).moving() || smoother(mix).moving();
        for (std::uint32_t k = 0; k < frames; ++k) {
            const double d = smoother(drive).next(), m = smoother(mix).next();
            dst[k] = (moving || k == 0) ? side_gain(d, m) : dst[0];
        }
    }

    // Writes what is added to in[pos, pos + n) into out at the same place;
    // render() adds the dry signal to it.
    void run_side(const float* const* in, float* const* out, std::uint32_t pos, std::uint32_t n) noexcept {
        const std::uint32_t chs = channels();
        chain_.tune(smoother(kHighTune).advance(n), smoother(kLowTune).advance(n), n * factor_);
        double* x[kMaxChannels] = {nullptr, nullptr};
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (factor_ > 1) {
                x[c] = os_.up(c, in[c] + pos, n);
            } else {
                x[c] = work_[c].data();
                for (std::uint32_t k = 0; k < n; ++k) x[c][k] = in[c][pos + k];
            }
        }
        for (std::uint32_t k = 0; k < n; ++k) {
            for (std::uint32_t j = 0; j < factor_; ++j) {
                chain_.tick(x, k * factor_ + j, chs, high_gain_[pos + k], low_gain_[pos + k]);
            }
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            if (factor_ > 1) {
                os_.down(c, out[c] + pos, n);
            } else {
                for (std::uint32_t k = 0; k < n; ++k) out[c][pos + k] = static_cast<float>(x[c][k]);
            }
        }
    }

    exciter::SideChain chain_;
    dsp::Oversampler os_;
    std::uint32_t factor_ = 1;
    std::vector<double> work_[kMaxChannels], output_;
    std::vector<SideGain> high_gain_, low_gain_;
    std::vector<float> dry_[kMaxChannels];  // the input, delayed by the latency
    std::uint32_t dry_len_ = 1, dry_pos_ = 0;
    dsp::LinearSmoother heard_dry_;
    double added_peak_ = 0.0;
};

}  // namespace

std::unique_ptr<Processor> make_exciter() { return std::make_unique<Exciter>(); }

}  // namespace sonora::native
