// SPDX-License-Identifier: GPL-3.0-or-later
#include "fine_peak_source.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sonora::ui {

bool sample_minmax(const SampleSource& samples, model::Id source, uint16_t channel,
                   model::Frames first, double frames_per_bucket, int count, PeakPair* out) {
    if (count <= 0 || !(frames_per_bucket > 0.0)) return false;
    const auto frames = static_cast<int>(std::ceil(count * frames_per_bucket)) + 1;
    // Reused across builds, so a scroll step does not allocate once warm.
    static thread_local std::vector<float> pcm;
    pcm.resize(static_cast<std::size_t>(frames));
    samples.read(source, channel, first, frames, pcm.data());
    // Asked after the read: ready() speaks of the window read() last asked for.
    if (!samples.ready(source)) return false;
    for (int i = 0; i < count; ++i) {
        const auto a = static_cast<int>(std::llround(i * frames_per_bucket));
        const int b = std::min(frames, std::max(a + 1, static_cast<int>(std::llround((i + 1) * frames_per_bucket))));
        float lo = pcm[static_cast<std::size_t>(a)], hi = lo;
        for (int f = a + 1; f < b; ++f) {
            lo = std::min(lo, pcm[static_cast<std::size_t>(f)]);
            hi = std::max(hi, pcm[static_cast<std::size_t>(f)]);
        }
        out[i] = {lo, hi};
    }
    return true;
}

void FinePeakSource::peaks(model::Id source, uint16_t channel, model::Frames first,
                           double frames_per_bucket, int count, PeakPair* out) const {
    const bool fine = samples_ != nullptr && frames_per_bucket > kSampleViewMaxFpp &&
                      frames_per_bucket <= kFinePeakMaxFpp;
    if (fine && sample_minmax(*samples_, source, channel, first, frames_per_bucket, count, out)) {
        return;
    }
    // Not loaded yet, or not a fine zoom: the overview, never silence.
    coarse_.peaks(source, channel, first, frames_per_bucket, count, out);
}

}  // namespace sonora::ui
