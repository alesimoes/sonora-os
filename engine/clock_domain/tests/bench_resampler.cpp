// SPDX-License-Identifier: GPL-3.0-or-later
// The resampler's cost (plan drivers.multi_interface, 0.6: under about 3%
// of one core). Prints the share of one core that 2 channels at 48 kHz and
// a drifting ratio take; it asserts nothing about time, so a loaded machine
// cannot fail it.
#include <chrono>
#include <cstdio>
#include <vector>

#include "sonora/clock_domain/sinc_resampler.h"

int main() {
    constexpr uint32_t kChannels = 2, kPeriod = 256, kRate = 48000, kSeconds = 20;
    sonora::clock_domain::SincResampler r(kChannels, kPeriod, 1.0011);
    std::vector<float> in(kPeriod * 2 * kChannels, 0.25f);
    std::vector<float> out(kPeriod * kChannels);
    float* ptr[kChannels] = {out.data(), out.data() + kPeriod};
    const uint32_t periods = kRate * kSeconds / kPeriod;
    double sink = 0.0;
    const auto t0 = std::chrono::steady_clock::now();
    for (uint32_t k = 0; k < periods; ++k) {
        r.set_ratio(1.0 + 1e-4 * ((k & 1) ? 1.0 : 0.99));
        r.append(in.data(), r.input_needed(kPeriod));
        r.render(ptr, kPeriod);
        sink += out[k % kPeriod];
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("resampler: %u channels, %u s of audio in %.3f s: %.2f%% of one core (%.1f per channel)\n",
                kChannels, kSeconds, s, 100.0 * s / kSeconds, 100.0 * s / kSeconds / kChannels);
    return sink == -1.0 ? 1 : 0;
}
