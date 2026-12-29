// SPDX-License-Identifier: GPL-3.0-or-later
//
// "head_on" on the audio thread: how much of each sample is the amplifier and
// how much the bare input, for a guitar that was recorded already distorted.
//
//   on     the amplifier alone, as if this were not here (plain())
//   off    the bare input alone; the amplifier is not computed
//   between, a raised cosine whose two shares add to 1
//
// An amplifier that has not run holds an old signal, so putting it back starts
// it over (take_restart()) and leaves it unheard while its latency fills and
// its coupling capacitors settle.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sonora/dsp/math.h"
#include "sonora/rt.h"

namespace sonora::native::amp {

class HeadSwitch {
public:
    static constexpr double kFadeSeconds = 0.010;  // the bypass's
    // Longer than a cabinet's 60 ms response and its partition: a cabinet that
    // is only the bare input's rings out, and is left silent.
    static constexpr double kTailSeconds = 0.080;

    void prepare(double sample_rate, std::uint32_t latency, bool on) noexcept {
        fade_ = std::max<std::uint32_t>(16, static_cast<std::uint32_t>(std::lround(kFadeSeconds * sample_rate)));
        warm_for_ = latency + fade_;
        tail_for_ = static_cast<std::uint32_t>(std::lround(kTailSeconds * sample_rate));
        on_ = on;
        settle();
    }
    // Straight to where it is headed. The caller resets the amplifier.
    void settle() noexcept SONORA_RT {
        at_ = on_ ? fade_ : 0;
        warm_ = tail_ = 0;
        restart_ = false;
    }
    void set(bool on, bool jump) noexcept SONORA_RT {
        if (on != on_) {
            on_ = on;
            restart_ = on && at_ == 0;
            warm_ = restart_ ? warm_for_ : 0;
            tail_ = tail_for_;
        }
        if (!jump) return;
        const bool restart = restart_;
        settle();
        restart_ = restart;
    }

    // Only the amplifier is heard: nothing here has to run.
    bool plain() const noexcept SONORA_RT { return on_ && at_ == fade_ && tail_ == 0; }
    // The amplifier must run for the samples that follow.
    bool amp_runs() const noexcept SONORA_RT { return on_ || at_ > 0; }
    // True once after the amplifier is put back: start it over.
    bool take_restart() noexcept SONORA_RT {
        const bool r = restart_;
        restart_ = false;
        return r;
    }
    // The amplifier's share of the next sample; the bare input has the rest.
    double next() noexcept SONORA_RT {
        if (!on_) {
            if (at_ > 0) --at_;
        } else if (warm_ > 0) {
            --warm_;
        } else if (at_ < fade_) {
            ++at_;
        } else if (tail_ > 0) {
            --tail_;
        }
        if (at_ == 0) return 0.0;
        if (at_ == fade_) return 1.0;
        return 0.5 - 0.5 * std::cos(dsp::kPi * at_ / fade_);
    }

private:
    bool on_ = true, restart_ = false;
    std::uint32_t fade_ = 16, at_ = 16;
    std::uint32_t warm_ = 0, warm_for_ = 0, tail_ = 0, tail_for_ = 0;
};

}  // namespace sonora::native::amp
