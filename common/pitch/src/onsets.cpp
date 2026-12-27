// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/pitch/onsets.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace sonora::pitch {
namespace {

constexpr double kHopSeconds = 0.005;
constexpr double kApartSeconds = 0.080;
constexpr double kRiseDb = 9.0;    // over the loudest of the 30 ms before
constexpr double kRangeDb = 35.0;  // onsets this far under the loudest are bleed
constexpr std::size_t kBefore = 6;
// What came before the audio began is not known: only a sound near the
// loudest is taken for a note cut at its start.
constexpr double kUnheardDb = 20.0;

std::vector<double> levels_db(const std::vector<float>& x, std::size_t hop) {
    std::vector<double> out(x.size() / hop, -120.0);
    for (std::size_t f = 0; f < out.size(); ++f) {
        double sum = 0.0;
        for (std::size_t i = std::max<std::size_t>(1, f * hop); i < (f + 1) * hop; ++i) {
            const double d = double(x[i]) - double(x[i - 1]);
            sum += d * d;
        }
        out[f] = 10.0 * std::log10(sum / double(hop) + 1e-12);
    }
    return out;
}

}  // namespace

std::vector<uint64_t> find_onsets(const std::vector<float>& mono, uint32_t rate) {
    std::vector<uint64_t> out;
    const std::size_t hop = std::size_t(kHopSeconds * rate);
    if (hop == 0 || mono.size() < hop) return out;
    const std::vector<double> level = levels_db(mono, hop);
    const double loudest = *std::max_element(level.begin(), level.end());
    if (loudest <= -100.0) return out;
    const auto apart = std::size_t(std::lround(kApartSeconds / kHopSeconds));
    std::size_t last = 0;
    for (std::size_t f = 0; f < level.size(); ++f) {
        if (level[f] < loudest - kRangeDb) continue;
        if (!out.empty() && f - last < apart) continue;
        double before = f < kBefore ? loudest - kUnheardDb : -120.0;
        for (std::size_t k = f - std::min(f, kBefore); k < f; ++k) before = std::max(before, level[k]);
        if (level[f] - before < kRiseDb) continue;
        last = f;
        out.push_back(uint64_t(f) * hop);
    }
    return out;
}

}  // namespace sonora::pitch
