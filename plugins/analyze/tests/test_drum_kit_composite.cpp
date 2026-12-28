// SPDX-License-Identifier: GPL-3.0-or-later
//
// The average of 16 hits under noise as loud as the drum must come out at
// least 9 dB cleaner than any one of them, with its attack where it was.
#include <algorithm>
#include <cmath>

#include "composite.h"
#include "cut.h"
#include "drum_hits_synth.h"

using namespace drum_hits_synth;
using namespace sonora::analyze::drumkit_extract;

namespace {

// Error against the clean hit over 100 ms, both lined up on their onsets.
double snr_db(const Cut& c, const Cut& truth) {
    double signal = 0.0, error = 0.0;
    const long long shift = static_cast<long long>(c.mark) - static_cast<long long>(truth.mark);
    for (std::size_t n = 0; n < at_s(0.1) && n < truth.audio.size(); ++n) {
        const long long i = static_cast<long long>(n) + shift;
        const double v = i >= 0 && i < static_cast<long long>(c.audio.size()) ? c.audio[std::size_t(i)] : 0.0;
        signal += double(truth.audio[n]) * truth.audio[n];
        error += (v - truth.audio[n]) * (v - truth.audio[n]);
    }
    return 10.0 * std::log10(signal / (error + 1e-20));
}

}  // namespace

int main() {
    std::vector<float> clean(at_s(17.0), 0.0f), dirty;
    for (int i = 0; i < 16; ++i) add_kick(clean, at_s(0.5 + i), 0.5);
    dirty = clean;
    double drum = 0.0;
    for (std::size_t i = at_s(0.5); i < at_s(0.6); ++i) drum += double(clean[i]) * clean[i];
    const double sigma = std::sqrt(drum / double(at_s(0.1)));
    Noise noise{3};
    // Three uniforms: near enough to a bell, unit variance.
    for (float& v : dirty) v += static_cast<float>(sigma * (noise() + noise() + noise()));

    const Cut truth = cut_hit(clean, at_s(0.5), at_s(0.9));
    std::vector<Cut> cuts;
    double best = -100.0;
    for (int i = 0; i < 16; ++i) {
        cuts.push_back(cut_hit(dirty, at_s(0.5 + i), at_s(0.9 + i)));
        best = std::max(best, snr_db(cuts.back(), truth));
    }
    const Cut avg = composite_of(cuts);
    const double got = snr_db(avg, truth);
    std::printf("composite %.1f dB, best single %.1f dB\n", got, best);
    check(got >= best + 9.0, "composite at least 9 dB cleaner than the best single hit");

    // The attack of the clean hits' average sits on the clean hit's own.
    std::vector<Cut> quiet;
    for (int i = 0; i < 16; ++i) quiet.push_back(cut_hit(clean, at_s(0.5 + i), at_s(0.9 + i)));
    const Cut same = composite_of(quiet);
    auto rise = [](const Cut& c) {
        float peak = 0.0f;
        for (const float v : c.audio) peak = std::max(peak, std::fabs(v));
        std::size_t i = 0;
        while (i < c.audio.size() && std::fabs(c.audio[i]) < 0.5f * peak) ++i;
        return double(i) - c.anchor;
    };
    check(std::fabs(rise(same) - rise(truth)) <= 0.3e-3 * kRate, "attack rise within 0.3 ms of the truth");
    return failures == 0 ? 0 : 1;
}
