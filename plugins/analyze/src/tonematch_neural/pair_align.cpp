// SPDX-License-Identifier: GPL-3.0-or-later
//
// Lining a wet file up with its dry (capture mode, plan §1.2 step 3).
// Cross-correlation is the standard reamp alignment; the envelope pass makes
// it robust to what an amp does to the waveform (clipping, filtering, a
// polarity flip), the signal pass then gives the sample.
#include <algorithm>
#include <cmath>

#include "reference_prep.h"
#include "tone_audio.h"

namespace sonora::analyze::neural {
namespace {

constexpr std::size_t kEnvStep = 32;
constexpr std::size_t kRefineSpan = 48;       // samples either side of the coarse lag
constexpr std::size_t kRefineWindow = 4 * 48000;

std::vector<float> envelope(const std::vector<float>& x) {
    std::vector<float> e(x.size() / kEnvStep, 0.0f);
    for (std::size_t j = 0; j < e.size(); ++j) {
        double s = 0.0;
        for (std::size_t i = 0; i < kEnvStep; ++i) s += std::fabs(double(x[j * kEnvStep + i]));
        e[j] = static_cast<float>(s / double(kEnvStep));
    }
    return e;
}

// Normalised correlation of a[i] with b[i + k] over their overlap, means
// removed for the envelopes (`remove_mean`), none for the signal (a
// zero-mean audio signal needs none, and the sign is wanted away by the caller).
double ncc(const std::vector<float>& a, const std::vector<float>& b, long k, std::size_t from, std::size_t to,
           bool remove_mean) {
    const long lo = std::max<long>(static_cast<long>(from), -k);
    const long hi = std::min<long>(static_cast<long>(std::min(to, a.size())), static_cast<long>(b.size()) - k);
    if (hi - lo < 16) return 0.0;
    double ma = 0.0, mb = 0.0;
    const double n = double(hi - lo);
    if (remove_mean)
        for (long i = lo; i < hi; ++i) ma += a[std::size_t(i)], mb += b[std::size_t(i + k)];
    ma /= n, mb /= n;
    double xy = 0.0, xx = 0.0, yy = 0.0;
    for (long i = lo; i < hi; ++i) {
        const double x = double(a[std::size_t(i)]) - ma, y = double(b[std::size_t(i + k)]) - mb;
        xy += x * y, xx += x * x, yy += y * y;
    }
    return (xx > 1e-20 && yy > 1e-20) ? xy / std::sqrt(xx * yy) : 0.0;
}

}  // namespace

bool align_pair(const std::vector<float>& wet, const std::vector<float>& dry, std::size_t nominal, PairAlignment& out,
                std::string& error) {
    const std::vector<float> ew = envelope(wet), ed = envelope(dry);
    const long span = static_cast<long>(tonematch::kAnalysisRate * kMaxAlignSeconds / double(kEnvStep));
    const long centre = static_cast<long>(nominal / kEnvStep);
    long best_k = centre;
    double best = -2.0;
    for (long c = -span; c <= span; ++c) {
        const double r = ncc(ew, ed, centre + c, 0, ew.size(), true);
        if (r > best) best = r, best_k = centre + c;
    }
    if (best < kMinPairConfidence) {
        error = "tonematch-neural: the wet and dry files do not look like one performance (envelope correlation " +
                std::to_string(best).substr(0, 4) + ")";
        return false;
    }
    // Sample accuracy on the middle of the overlap, at the polarity that fits.
    long k0 = best_k * static_cast<long>(kEnvStep);
    const std::size_t mid = wet.size() / 2;
    const std::size_t from = mid > kRefineWindow / 2 ? mid - kRefineWindow / 2 : 0;
    const std::size_t to = from + kRefineWindow;
    long k = k0;
    double bestr = -1.0;
    for (long d = -static_cast<long>(kRefineSpan); d <= static_cast<long>(kRefineSpan); ++d) {
        const double r = std::fabs(ncc(wet, dry, k0 + d, from, to, false));
        if (r > bestr) bestr = r, k = k0 + d;
    }
    // wet[i] <-> dry[i + k] over the overlap.
    const long wet_begin = std::max<long>(0, -k);
    const long wet_end = std::min<long>(static_cast<long>(wet.size()), static_cast<long>(dry.size()) - k);
    if (wet_end <= wet_begin || double(wet_end - wet_begin) < kMinPairSeconds * tonematch::kAnalysisRate) {
        error = "tonematch-neural: the wet and dry files overlap for less than 4 seconds";
        return false;
    }
    out.wet_begin = static_cast<std::size_t>(wet_begin);
    out.dry_begin = static_cast<std::size_t>(wet_begin + k);
    out.length = static_cast<std::size_t>(wet_end - wet_begin);
    out.offset_ms = 1000.0 * double(k - static_cast<long>(nominal)) / tonematch::kAnalysisRate;
    out.confidence = std::clamp(best, 0.0, 1.0);
    return true;
}

}  // namespace sonora::analyze::neural
