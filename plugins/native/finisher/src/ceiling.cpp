// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/finisher/ceiling.h"

#include <algorithm>

namespace sonora::finisher {

bool Ceiling::prepare(double rate, std::uint32_t channels, std::uint32_t lookahead, double release_seconds) {
    if (!(rate > 0.0) || !(release_seconds > 0.0)) return false;
    if (!limiter_.prepare(rate, channels, lookahead, kDetectorTaps)) return false;
    limiter_.set_release(release_seconds);
    limiter_.set_true_peak(true);
    limiter_.set_linked(true);
    limiter_.set_ceiling(1.0);
    reset();
    return true;
}

void Ceiling::process(float* const* io, std::uint32_t frames) noexcept SONORA_RT {
    limiter_.process(io, frames);
    min_gain_db_ = std::min(min_gain_db_, limiter_.take_gain_reduction_db());
}

double Ceiling::take_reduction_db() noexcept SONORA_RT {
    const double db = -min_gain_db_;
    min_gain_db_ = 0.0;
    // A gain that reached 0 is -inf dB: report a finite worst case, which
    // the meter shows as full scale instead of 0 (finite_or_zero).
    if (!(db > 0.0)) return 0.0;
    return db < kMaxReductionDb ? db : kMaxReductionDb;
}

}  // namespace sonora::finisher
