// SPDX-License-Identifier: GPL-3.0-or-later
//
// The processor: envelope and coefficients at the host rate, the ladder at the
// oversampled one. The envelope leads the upsampled signal by the upsampler's
// delay (well under a millisecond), which its shortest attack hides.
#include "sonora/native/filter.h"

#include <cmath>
#include <cstdint>
#include <vector>

#include "descriptor.h"
#include "envelope.h"
#include "ladder_core.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/math.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/native/processor_base.h"

namespace sonora::native {

namespace {

using namespace ladder;

constexpr std::uint32_t kMaxCh = 2;
// Under self-oscillation the loop needs something to start from, as the
// circuit's own noise is in hardware: -120 dBFS, and only past the edge, so
// silence stays silent below it.
constexpr double kSeed = 1e-6;
constexpr std::uint32_t kSeedStart = 0x9E3779B9u;

class Filter final : public ProcessorBase {
public:
    Filter() : ProcessorBase(kDescriptor) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &kUiHints; }
    const ResponseModel* response() const noexcept override { return filter_response(); }

protected:
    bool on_prepare() override {
        factor_ = oversampling_factor(value(kQuality));
        const double passband = std::fmin(0.4535, 20000.0 / sample_rate());
        if (!os_.prepare(factor_, channels(), max_frames(), passband)) return false;
        latency_ = os_.latency();
        set_latency(latency_);
        for (auto& d : dry_) d.prepare(latency_);
        env_.prepare(sample_rate());
        for (auto* v : {&G_, &k_, &in_gain_, &out_gain_, &mix_, &post_, &seed_}) v->assign(max_frames(), 0.0);
        for (auto& w : wet_) w.assign(max_frames(), 0.0f);
        return true;
    }

    void on_reset() noexcept override {
        os_.reset();
        for (auto& d : dry_) d.reset();
        for (auto& l : ladder_) l.reset();
        env_.reset();
        rng_ = kSeedStart;
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const std::uint32_t chs = channels();
        const int poles = value(kPoles) >= 0.5f ? 4 : 2;
        const int speed = value(kResponseSpeed) >= 0.5f ? 1 : 0;
        const double rate = sample_rate() * factor_;
        for (std::uint32_t i = 0; i < frames; ++i) {
            double peak = 0.0;
            for (std::uint32_t c = 0; c < chs; ++c) peak = std::fmax(peak, std::fabs(static_cast<double>(in[c][i])));
            const double level = env_.tick(peak, speed) * dsp::db_to_gain(smoother(kEnvSens).next());
            const double octaves = smoother(kEnvAmount).next() * std::fmin(level, 1.0);
            double hz = smoother(kCutoff).next() * std::exp2(octaves);
            hz = std::fmax(hz, kMinCutoffHz);
            const double g = g_of(hz, rate);
            G_[i] = g / (1.0 + g);
            k_[i] = feedback_of(smoother(kResonance).next());
            // Drive goes into the saturator and comes back out, so a quiet
            // signal keeps its level and only the colour changes.
            const double drive = dsp::db_to_gain(smoother(kDrive).next());
            in_gain_[i] = drive * makeup_of(k_[i]);
            out_gain_[i] = 1.0 / drive;
            mix_[i] = 0.01 * smoother(kMix).next();
            post_[i] = dsp::db_to_gain(smoother(kOutput).next());
            rng_ ^= rng_ << 13;
            rng_ ^= rng_ >> 17;
            rng_ ^= rng_ << 5;
            seed_[i] = k_[i] >= 4.0 ? kSeed * (static_cast<double>(rng_) / 2147483648.0 - 1.0) : 0.0;
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            double* x = os_.up(c, in[c], frames);
            Ladder& l = ladder_[c];
            for (std::uint32_t i = 0; i < frames; ++i) {
                for (std::uint32_t j = 0; j < factor_; ++j) {
                    double& s = x[i * factor_ + j];
                    s = l.tick(s * in_gain_[i] + seed_[i], G_[i], k_[i], poles) * out_gain_[i];
                }
            }
            os_.down(c, wet_[c].data(), frames);
        }
        for (std::uint32_t c = 0; c < chs; ++c) {
            for (std::uint32_t i = 0; i < frames; ++i) {
                dry_[c].push(in[c][i]);
                const double d = dry_[c].read(latency_);
                out[c][i] = static_cast<float>((d + mix_[i] * (wet_[c][i] - d)) * post_[i]);
            }
        }
    }

private:
    dsp::Oversampler os_;
    dsp::DelayLine dry_[kMaxCh];
    Ladder ladder_[kMaxCh];
    Envelope env_;
    std::uint32_t factor_ = 1, latency_ = 0;
    std::uint32_t rng_ = kSeedStart;
    std::vector<double> G_, k_, in_gain_, out_gain_, mix_, post_, seed_;
    std::vector<float> wet_[kMaxCh];
};

}  // namespace

std::unique_ptr<Processor> make_filter() { return std::make_unique<Filter>(); }

}  // namespace sonora::native
