// SPDX-License-Identifier: GPL-3.0-or-later
#include "cut.h"

#include <algorithm>
#include <cmath>

#include "sonora/drumkit/kit.h"
#include "sonora/dsp/drum_anchor.h"

namespace sonora::analyze::drumkit_extract {
namespace {

constexpr std::size_t kLead = 144;  // 3 ms: the whole rise, inside kMaxLeadFrames
constexpr std::size_t kFadeIn = 24;
constexpr std::size_t kFadeOut = 960;  // 20 ms
constexpr std::size_t kSearch = 1200;  // the anchor is in the first 25 ms
constexpr double kPi = 3.14159265358979323846;

}  // namespace

void fade_out(std::vector<float>& x, std::size_t frames) {
    frames = std::min(frames, x.size());
    for (std::size_t i = 0; i < frames; ++i) {
        const double g = 0.5 - 0.5 * std::cos(kPi * double(i) / double(frames));
        x[x.size() - 1 - i] *= static_cast<float>(g);
    }
}

Cut cut_hit(const std::vector<float>& x, std::size_t onset, std::size_t end) {
    Cut c;
    if (onset >= x.size()) return c;
    const std::size_t lo = onset > 96 ? onset - 96 : 0, hi = std::min(x.size(), onset + kSearch);
    std::vector<float> scratch(hi - lo);
    const auto a = dsp::find_hit_anchor(x.data() + lo, hi - lo, drumkit::kKitRate, scratch.data());
    const double anchor = a.found ? double(lo) + a.frame : double(onset);
    const std::size_t whole = static_cast<std::size_t>(std::max(anchor, 0.0));
    const std::size_t start = whole > kLead ? whole - kLead : 0;
    // A sample always holds its anchor, however close the next hit is.
    std::size_t stop = std::max(end, whole + 480);
    stop = std::min({stop, x.size(), start + drumkit::kMaxSampleFrames});
    if (stop <= start) return c;
    c.audio.assign(x.begin() + static_cast<std::ptrdiff_t>(start), x.begin() + static_cast<std::ptrdiff_t>(stop));
    c.anchor = std::min(anchor - double(start), double(c.audio.size() - 1));
    const std::size_t in = std::min<std::size_t>(kFadeIn, static_cast<std::size_t>(c.anchor));
    for (std::size_t i = 0; i < in; ++i) c.audio[i] *= static_cast<float>(i) / static_cast<float>(in);
    const std::size_t out = std::min(kFadeOut, c.audio.size() / 4);
    fade_out(c.audio, out);
    c.usable = c.audio.size() - out;
    c.mark = onset - start;
    return c;
}

}  // namespace sonora::analyze::drumkit_extract
