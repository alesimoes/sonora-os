// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Spring (ADR-0412): the input summed to mono, low cut, limiter,
// pre-delay, two springs, tone on the return, mix.
//
// Mono compatibility: both springs are driven by the same signal with the
// same sign and nothing is inverted on the way out. The studio pair differs
// only in delay, so left and right are uncorrelated, not opposed; the amp
// tank has one pickup, the same in both channels.
#include "sonora/native/spring.h"

#include <algorithm>
#include <cmath>

#include "descriptor.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/delay_line.h"
#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/native/mix_law.h"
#include "sonora/native/processor_base.h"
#include "spring_line.h"

namespace sonora::native {

namespace {

using namespace spring;

constexpr SpringShape kShapes[2][2] = {
    // Studio: two long springs, a wider band, gentler chirp.
    {{0.0370, 5000.0, 0.55}, {0.0443, 5000.0, 0.55}},
    // Amp: shorter, darker, drips more.
    {{0.0330, 3800.0, 0.65}, {0.0412, 3800.0, 0.65}},
};
constexpr std::uint32_t kRetuneEvery = 16;
constexpr double kBassHz = 200.0, kTrebleHz = 3000.0;
constexpr double kPredelayFadeSeconds = 0.02;
// Instant attack: with any other the front of a hit reaches the springs over
// the threshold the panel promises.
constexpr double kAttackSeconds = 0.0, kReleaseSeconds = 0.15;
constexpr double kQ = 0.7071067811865476;
// Makes up for what the loop's normalisation and the band limit take.
constexpr double kReturnGain = 2.0;

struct Filter {
    dsp::SvfRamp ramp;
    double value = 0.0;
    dsp::SvfState state[2];
    float tick(std::uint32_t c, const dsp::SvfState::Derived& d, float x) noexcept SONORA_RT {
        return static_cast<float>(state[c].tick(d, x));
    }
    void reset() noexcept {
        state[0].reset();
        state[1].reset();
    }
};

class Spring final : public ProcessorBase {
public:
    Spring() : ProcessorBase(spring::descriptor()) { publish_levels(kMeterIn, kMeterOut); }
    const UiHints* ui_hints() const noexcept override { return &spring::ui_hints(); }

protected:
    bool on_prepare() override {
        for (SpringLine& s : springs_) s.prepare(sample_rate());
        pre_.prepare(static_cast<std::uint32_t>(std::ceil(kMaxPredelaySeconds * sample_rate())) + 1);
        fade_length_ = static_cast<std::uint32_t>(std::lround(kPredelayFadeSeconds * sample_rate()));
        if (fade_length_ == 0) fade_length_ = 1;
        limiter_.set_times(kAttackSeconds, kReleaseSeconds, sample_rate());
        threshold_ = dsp::db_to_gain(kLimiterThresholdDb);
        set_latency(0);
        return true;
    }

    void on_reset() noexcept override {
        build_tank();
        pre_.reset();
        limiter_.reset();
        low_cut_.reset();
        bass_.reset();
        treble_.reset();
        for (std::uint32_t i : {kLowCut, kBass, kTreble}) retune(i, smoother(i).current(), 0);
        delay_ = predelay_target();
        fade_ = 0;
        clock_ = 0;
        least_gain_ = 1.0;
    }

    void on_param(std::uint32_t index, bool jump) noexcept override {
        if (index == kTank) {
            build_tank();
        } else if (jump && (index == kLowCut || index == kBass || index == kTreble)) {
            retune(index, smoother(index).current(), 0);
        } else if (jump && index == kPredelay) {
            delay_ = predelay_target();
            fade_ = 0;
        }
    }

    void render(const float* const* in, float* const* out, const float* const*, std::uint32_t,
                std::uint32_t frames) noexcept override {
        const bool stereo = channels() == 2;
        for (std::uint32_t i = 0; i < frames; ++i) {
            if (clock_ == 0) follow();
            clock_ = clock_ + 1 == kRetuneEvery ? 0 : clock_ + 1;
            const float l = in[0][i];
            const float r = stereo ? in[1][i] : l;
            float drive = low_cut_.tick(0, low_cut_.ramp.next(), 0.5f * (l + r));
            drive = predelay(limit(drive));
            float a = 0.0f, b = 0.0f;
            springs(drive, a, b);
            const double mix = smoother(kMix).next() * 0.01;
            const double width = smoother(kWidth).next() * 0.01;
            float wet_l = 0.0f, wet_r = 0.0f;
            returns(a, b, width, stereo, wet_l, wet_r);
            const auto& bass = bass_.ramp.next();
            const auto& treble = treble_.ramp.next();
            const double dry = dry_at_unity(mix);
            wet_l = treble_.tick(0, treble, bass_.tick(0, bass, wet_l));
            out[0][i] = static_cast<float>(dry * l + mix * wet_l);
            if (!stereo) continue;
            wet_r = treble_.tick(1, treble, bass_.tick(1, bass, wet_r));
            out[1][i] = static_cast<float>(dry * r + mix * wet_r);
        }
    }

    void on_publish(Telemetry& t) noexcept override {
        t.meter(kMeterGr, static_cast<float>(-dsp::gain_to_db(least_gain_)));
        least_gain_ = 1.0;
    }

private:
    int tank() const noexcept { return value(kTank) >= 0.5f ? kAmp : kStudio; }

    void build_tank() noexcept {
        if (channels() == 0) return;
        for (int s = 0; s < 2; ++s) springs_[s].configure(kShapes[tank()][s]);
        decay_ = -1.0;
    }

    std::uint32_t predelay_target() const noexcept {
        return static_cast<std::uint32_t>(std::lround(value(kPredelay) * 1e-3 * sample_rate()));
    }

    // Every kRetuneEvery samples, counted across blocks, so the output does
    // not depend on the block size.
    void follow() noexcept {
        for (std::uint32_t i : {kLowCut, kBass, kTreble}) {
            Filter& f = filter(i);
            const double v = smoother(i).advance(kRetuneEvery);
            if (v != f.value) retune(i, v, kRetuneEvery);
        }
    }

    Filter& filter(std::uint32_t i) noexcept { return i == kLowCut ? low_cut_ : (i == kBass ? bass_ : treble_); }

    void retune(std::uint32_t i, double v, std::uint32_t samples) noexcept {
        dsp::FilterSpec spec;
        if (i == kLowCut) spec = {dsp::Shape::HighPass, v, kQ, 0.0};
        else if (i == kBass) spec = {dsp::Shape::LowShelf, kBassHz, kQ, v};
        else spec = {dsp::Shape::HighShelf, kTrebleHz, kQ, v};
        Filter& f = filter(i);
        f.value = v;
        f.ramp.ramp_to(dsp::to_svf(dsp::design_matched(spec, sample_rate())), samples);
    }

    // A gain only: the springs' input is held under the threshold, as a tank's
    // driver is. The toggle's smoother fades it in and out.
    float limit(float x) noexcept {
        const double envelope = limiter_.process(std::fabs(x));
        const double amount = smoother(kLimiter).next();
        double gain = envelope > threshold_ ? threshold_ / envelope : 1.0;
        gain = 1.0 + amount * (gain - 1.0);
        least_gain_ = std::min(least_gain_, gain);
        return static_cast<float>(x * gain);
    }

    float predelay(float x) noexcept {
        pre_.push(x);
        const std::uint32_t want = predelay_target();
        if (fade_ == 0 && want != delay_) {
            next_delay_ = want;
            fade_ = fade_length_;
        }
        if (fade_ == 0) return pre_.read(delay_);
        const float t = 1.0f - static_cast<float>(fade_) / static_cast<float>(fade_length_);
        const float y = pre_.read(delay_) * (1.0f - t) + pre_.read(next_delay_) * t;
        if (--fade_ == 0) delay_ = next_delay_;
        return y;
    }

    void springs(float drive, float& a, float& b) noexcept {
        const double decay = smoother(kDecay).next();
        if (decay != decay_) {
            decay_ = decay;
            for (int s = 0; s < 2; ++s) {
                const double g = springs_[s].gain_for(decay);
                gain_[s] = static_cast<float>(g);
                // A longer decay stores more: keep the return's level.
                level_[s] = static_cast<float>(kReturnGain * std::sqrt(1.0 - g * g));
            }
        }
        a = level_[0] * springs_[0].tick(drive, gain_[0]);
        b = level_[1] * springs_[1].tick(drive, gain_[1]);
    }

    void returns(float a, float b, double width, bool stereo, float& l, float& r) const noexcept {
        constexpr float kHalfPower = 0.70710678f;
        if (tank() == kAmp || !stereo) {
            l = r = kHalfPower * (a + b);
            return;
        }
        // Width moves the side only: the mono fold does not depend on it.
        const float mid = 0.5f * (a + b);
        const float side = static_cast<float>(0.5 * width) * (a - b);
        l = mid + side;
        r = mid - side;
    }

    SpringLine springs_[2];
    dsp::DelayLine pre_;
    dsp::BranchingSmoother limiter_;
    Filter low_cut_, bass_, treble_;
    double threshold_ = 1.0, least_gain_ = 1.0, decay_ = -1.0;
    float gain_[2] = {0.0f, 0.0f}, level_[2] = {0.0f, 0.0f};
    std::uint32_t delay_ = 0, next_delay_ = 0, fade_ = 0, fade_length_ = 1, clock_ = 0;
};

}  // namespace

std::unique_ptr<Processor> make_spring() { return std::make_unique<Spring>(); }

}  // namespace sonora::native
