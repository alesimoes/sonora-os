// SPDX-License-Identifier: GPL-3.0-or-later
//
// What holds AS Root's added signal back (ADR-0413 section 4): the key's low
// end turns it down, and it never exceeds the limit.
#pragma once

#include <cstdint>

#include "sonora/rt.h"

namespace sonora::native::root {

class RootGuard {
public:
    void prepare(double sample_rate, double limit_gain) noexcept;
    void reset() noexcept;
    // Every `frames` samples: the ducking and the limit they ramp to.
    void control(double duck_db, double threshold_db, double limit_gain, std::uint32_t frames) noexcept SONORA_RT;
    // The gain for this sample of the added signal, whose louder channel is
    // `peak`; one gain for both, so its image stays.
    double gain(double peak, double key) noexcept SONORA_RT;

private:
    double limited(double a) noexcept;

    double low_a_ = 0.0, attack_a_ = 0.0, release_a_ = 0.0;
    double low1_ = 0.0, low2_ = 0.0, key_level_ = 0.0;
    double duck_ = 1.0, duck_step_ = 0.0;
    double limit_ = 1.0, limit_step_ = 0.0, crest_ = 0.0, crest_fall_ = 0.0;
    std::uint32_t hold_ = 0, hold_left_ = 0;
};

}  // namespace sonora::native::root
