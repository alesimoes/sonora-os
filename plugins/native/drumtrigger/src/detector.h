// SPDX-License-Identifier: GPL-3.0-or-later
//
// When a hit starts (plan dsp.drum_trigger 5.3). A band around the drum,
// then two views of its level: the sample itself against a fixed threshold,
// and against a max-hold envelope taken a few milliseconds ago. A stroke is
// a level that passes the threshold and stands 6 dB over that older
// envelope, so a drum's own decay, however long, never fires again while a
// second stroke does. Nothing here is learned or adaptive: the same audio
// fires at the same samples wherever playback started.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "sonora/drumkit/kit.h"
#include "sonora/dsp/biquad.h"
#include "sonora/rt.h"

namespace sonora::native::dt {

class Detector {
public:
    enum class Event : std::uint8_t { None, Fire, BelowThreshold, TooSoon };

    // Not real-time.
    void prepare(double rate) {
        rate_ = rate;
        lag_.assign(static_cast<std::size_t>(ms(kLagMs)) + 1, 0.0f);
        decay_ = static_cast<float>(std::exp(-1.0 / (kReleaseSeconds * rate)));
        set_drum(drumkit::Drum::Kick);
        reset();
    }

    // The band is wide on purpose: a narrow one would fire late on the body
    // and the anchor window (dsp/drum_anchor.h) would miss the attack.
    void set_drum(drumkit::Drum drum) noexcept SONORA_RT {
        const Band b = band_of(drum);
        hp_c_ = design(dsp::Shape::HighPass, b.low_hz);
        lp_c_ = design(dsp::Shape::LowPass, b.high_hz);
    }

    void reset() noexcept SONORA_RT {
        hp_.reset();
        lp_.reset();
        for (float& v : lag_) v = 0.0f;
        lag_pos_ = 0;
        env_ = 0.0f;
        block_until_ = 0;
        fired_at_ = -(std::int64_t{1} << 40);
        below_at_ = -1;
        soon_reported_ = false;
    }

    // One sample of the signal detected on, at frame `n`. `threshold` is
    // linear.
    Event tick(float x, float threshold, std::int64_t retrigger, std::int64_t n) noexcept SONORA_RT {
        const float m = std::fabs(static_cast<float>(lp_.tick(lp_c_, hp_.tick(hp_c_, x))));
        const float older = lag_[lag_pos_];
        const float decayed = env_ * decay_;
        env_ = m > decayed ? m : decayed;
        lag_[lag_pos_] = env_;
        lag_pos_ = lag_pos_ + 1 == lag_.size() ? 0 : lag_pos_ + 1;

        const bool rises = m >= kRise * older;
        if (rises && m >= threshold) {
            if (n >= block_until_) {
                fired_at_ = n;
                block_until_ = n + retrigger;
                below_at_ = -1;
                soon_reported_ = false;
                return Event::Fire;
            }
            // The first milliseconds after a fire are the same attack still
            // rising, not a second stroke.
            if (!soon_reported_ && n - fired_at_ >= ms(kSameAttackMs)) {
                soon_reported_ = true;
                return Event::TooSoon;
            }
        } else if (rises && m >= threshold * kBelowFloor && n >= block_until_ && below_at_ < 0) {
            below_at_ = n;
        }
        if (below_at_ >= 0 && n - below_at_ >= ms(kSameAttackMs)) {
            below_at_ = -1;
            return Event::BelowThreshold;
        }
        return Event::None;
    }

    // The hit that fired at `fired` was not the drum: do not hold off a real
    // stroke right behind it for a whole retrigger time.
    void refuse(std::int64_t fired) noexcept SONORA_RT {
        const std::int64_t until = fired + ms(kRefusedHoldMs);
        if (until < block_until_) block_until_ = until;
    }

private:
    struct Band {
        double low_hz, high_hz;
    };
    // A tom keeps its own body and leaves out what is under it: the kick is
    // what a tom's microphone hears most.
    static Band band_of(drumkit::Drum drum) noexcept SONORA_RT {
        switch (drum) {
            case drumkit::Drum::Kick: return {30.0, 8000.0};
            case drumkit::Drum::Snare: return {100.0, 12000.0};
            case drumkit::Drum::HighTom: return {90.0, 10000.0};
            case drumkit::Drum::MidTom: return {70.0, 9000.0};
            case drumkit::Drum::FloorTom: break;
        }
        return {45.0, 8000.0};
    }

    static constexpr double kLagMs = 3.0;
    static constexpr double kReleaseSeconds = 0.040;
    static constexpr double kSameAttackMs = 8.0;
    static constexpr double kRefusedHoldMs = 10.0;
    static constexpr float kRise = 2.0f;          // 6 dB
    static constexpr float kBelowFloor = 0.25f;  // -12 dB: worth showing

    std::int64_t ms(double v) const noexcept { return static_cast<std::int64_t>(std::llround(v * 1e-3 * rate_)); }
    dsp::BiquadCoeffs design(dsp::Shape shape, double hz) const noexcept SONORA_RT {
        dsp::FilterSpec s;
        s.shape = shape;
        s.freq_hz = hz;
        return dsp::design_matched(s, rate_);
    }

    double rate_ = 48000.0;
    dsp::BiquadCoeffs hp_c_, lp_c_;
    dsp::BiquadState hp_, lp_;
    std::vector<float> lag_;
    std::size_t lag_pos_ = 0;
    float env_ = 0.0f, decay_ = 0.0f;
    std::int64_t block_until_ = 0, fired_at_ = 0, below_at_ = -1;
    bool soon_reported_ = false;
};

}  // namespace sonora::native::dt
