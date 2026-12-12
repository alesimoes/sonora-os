// SPDX-License-Identifier: GPL-3.0-or-later
#include "fine_peak_source.h"

#include "fine_wave_cache.h"

namespace sonora::ui {

bool FinePeakSource::fine_zoom(double fpb, double dpr) {
    const double logical = fpb * (dpr >= 1.0 ? dpr : 1.0);
    return logical > kSampleViewMaxFpp && logical <= kFinePeakMaxFpp;
}

void FinePeakSource::peaks(model::Id source, uint16_t channel, model::Frames first,
                           double frames_per_bucket, int count, PeakPair* out) const {
    if (cache_ != nullptr && samples_ != nullptr && fine_zoom(frames_per_bucket, dpr_) &&
        cache_->minmax(*samples_, source, channel, first, frames_per_bucket, count, out)) {
        return;
    }
    // Loading, unreadable, or not a fine zoom: the overview, never silence.
    coarse_.peaks(source, channel, first, frames_per_bucket, count, out);
}

}  // namespace sonora::ui
