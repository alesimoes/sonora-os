// SPDX-License-Identifier: GPL-3.0-or-later
#include "composite.h"

#include <algorithm>
#include <cmath>

#include "sonora/drumkit/kit.h"
#include "sonora/dsp/drum_anchor.h"

namespace sonora::analyze::drumkit_extract {
namespace {

constexpr int kMaxLag = 144;           // 3 ms either way of the detector's onsets
constexpr std::size_t kCorr = 1440;    // 30 ms
constexpr std::size_t kEnough = 4;     // hits under which the tail ends

// Catmull-Rom between the samples; zero outside.
double at(const std::vector<float>& x, double p) {
    const long long i = static_cast<long long>(std::floor(p));
    const double t = p - double(i);
    auto s = [&](long long k) { return k >= 0 && k < static_cast<long long>(x.size()) ? double(x[std::size_t(k)]) : 0.0; };
    const double a = s(i - 1), b = s(i), c = s(i + 1), d = s(i + 2);
    return b + 0.5 * t * (c - a + t * (2.0 * a - 5.0 * b + 4.0 * c - d + t * (3.0 * (b - c) + d - a)));
}

// The position in `x` that matches the reference's anchor: the two onsets,
// moved by the lag of the best correlation. Not the two anchors: under a loud
// backing a single hit's anchor can be a peak of the backing.
double aligned_anchor(const Cut& ref, const Cut& x) {
    double score[2 * kMaxLag + 1];
    int best = 0;
    for (int lag = -kMaxLag; lag <= kMaxLag; ++lag) {
        const double shift = double(x.mark) - double(ref.mark) + lag;
        double xy = 0.0, yy = 1e-20;
        for (std::size_t n = 0; n < std::min(kCorr, ref.audio.size()); ++n) {
            const double y = at(x.audio, double(n) + shift);
            xy += double(ref.audio[n]) * y;
            yy += y * y;
        }
        score[lag + kMaxLag] = xy / std::sqrt(yy);
        if (score[lag + kMaxLag] > score[best + kMaxLag]) best = lag;
    }
    double frac = 0.0;
    if (best > -kMaxLag && best < kMaxLag) {
        const double l = score[best + kMaxLag - 1], c = score[best + kMaxLag], r = score[best + kMaxLag + 1];
        const double bend = l - 2.0 * c + r;
        if (bend < 0.0) frac = std::clamp(0.5 * (l - r) / bend, -0.5, 0.5);
    }
    return ref.anchor + double(x.mark) - double(ref.mark) + best + frac;
}

}  // namespace

Cut composite_of(const std::vector<Cut>& cuts) {
    Cut out;
    if (cuts.empty()) return out;
    out.anchor = cuts[0].anchor;
    std::vector<double> shift;
    for (std::size_t i = 0; i < cuts.size(); ++i)
        shift.push_back((i == 0 ? cuts[0].anchor : aligned_anchor(cuts[0], cuts[i])) - out.anchor);

    const std::size_t need = std::min(kEnough, cuts.size());
    std::vector<double> v;
    for (std::size_t n = 0; n < drumkit::kMaxSampleFrames; ++n) {
        v.clear();
        std::size_t lasting = 0;
        for (std::size_t i = 0; i < cuts.size(); ++i) {
            const double p = double(n) + shift[i];
            if (p >= double(cuts[i].usable)) continue;
            ++lasting;
            if (p >= 0.0) v.push_back(at(cuts[i].audio, p));
        }
        if (lasting < need) break;
        double sum = 0.0;
        for (const double s : v) sum += s;
        std::size_t count = v.size();
        if (count >= kEnough) {
            const auto ends = std::minmax_element(v.begin(), v.end());
            sum -= *ends.first + *ends.second;
            count -= 2;
        }
        out.audio.push_back(count == 0 ? 0.0f : static_cast<float>(sum / double(count)));
    }
    // The average is cleaner than any hit in it, so the anchor is read again;
    // a lead longer than a kit allows is cut off.
    out.mark = cuts[0].mark;
    std::vector<float> scratch(std::min<std::size_t>(out.audio.size(), 1440));
    const auto a = dsp::find_hit_anchor(out.audio.data(), scratch.size(), drumkit::kKitRate, scratch.data());
    if (a.found) out.anchor = a.frame;
    if (out.anchor > 144.0) {
        const std::size_t drop = static_cast<std::size_t>(out.anchor) - 144;
        out.audio.erase(out.audio.begin(), out.audio.begin() + static_cast<std::ptrdiff_t>(drop));
        out.anchor -= double(drop);
        out.mark = out.mark > drop ? out.mark - drop : 0;
        for (std::size_t i = 0; i < std::min<std::size_t>(24, out.audio.size()); ++i)
            out.audio[i] *= static_cast<float>(i) / 24.0f;
    }
    const std::size_t fade = std::min<std::size_t>(960, out.audio.size() / 4);
    fade_out(out.audio, fade);
    out.usable = out.audio.size() - fade;
    return out;
}

}  // namespace sonora::analyze::drumkit_extract
