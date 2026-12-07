// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0353 "Kit gestures" rule 2: the attacks the pooled picker hid.
#include <algorithm>
#include <cmath>
#include <numeric>

#include "synctracks/phase2/kit_gesture.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kBeforeSeconds = 0.030;
constexpr double kAfterSeconds = 0.005;
// Closer than this to a known attack it is that attack: the same drum heard
// by another mic (an overhead is about 3 ms late), and the analysis ties a
// hit to an onset within 5 ms anyway.
constexpr double kSameSeconds = 0.005;
// The mic's reference level is the 95th percentile of its window peaks, so
// one freak peak does not set the strong threshold.
constexpr double kReference = 0.95;
// The window's edge, for the placement's own scatter: a stroke 29 ms apart
// must not fall out on a millisecond of it.
constexpr double kEdgeSeconds = 0.002;
// An attack raises the level: 6 dB over the 9 ms before it. A noisy tail's
// flux flickers as high as a hit but only ever falls.
constexpr double kAttackRatio = 2.0;

// One mic's attack around one pooled onset.
struct Peak {
    std::size_t mic = 0;
    float rise = 0.0f;  // above the window's median flux
    Onset onset;
};

double level(const std::vector<float>& x, double from, double to) {
    const std::int64_t a = std::max<std::int64_t>(0, std::llround(from));
    const std::int64_t b = std::min<std::int64_t>(std::int64_t(x.size()), std::llround(to));
    double e = 0.0;
    for (std::int64_t i = a; i < b; ++i) e += double(x[std::size_t(i)]) * x[std::size_t(i)];
    return b > a ? std::sqrt(e / double(b - a)) : 0.0;
}

bool level_rises(const std::vector<float>& x, double rate, double peak) {
    const double ms = rate / 1000.0;
    return level(x, peak + ms, peak + 11.0 * ms) > kAttackRatio * level(x, peak - 10.0 * ms, peak - ms);
}

// The strongest local flux maximum of one mic whose attack, placed as the
// picker places it (4.2b), lies in the window and raises the level.
bool window_peak(const std::vector<float>& x, double rate, double at, Peak& out) {
    const FluxParams fp = flux_params(rate);
    const double H = fp.hop, half = 0.5 * fp.window;
    const double lo = at - (kBeforeSeconds + kEdgeSeconds) * rate, hi = at + kAfterSeconds * rate;
    // A window of margin each side: the flux maximum sits near, not on, the
    // attack, and the placement needs the frames around it.
    const std::int64_t from = std::max<std::int64_t>(0, std::int64_t(std::floor(lo - 2.0 * fp.window)));
    const std::int64_t to = std::min<std::int64_t>(std::int64_t(x.size()), std::int64_t(std::ceil(hi + 2.0 * fp.window)));
    if (to - from < fp.window + 3 * fp.hop) return false;
    const std::vector<float> slice(x.begin() + std::ptrdiff_t(from), x.begin() + std::ptrdiff_t(to));
    std::vector<float> flux, high;
    onset_flux(slice, rate, nullptr, flux, &high);
    std::vector<float> inside;
    std::vector<int> maxima;
    for (int t = 1; t + 1 < int(flux.size()); ++t) {
        const double centre = double(from) + t * H + half;
        if (centre < lo - half || centre > hi + half) continue;
        const float v = flux[std::size_t(t)];
        inside.push_back(v);
        if (v >= flux[std::size_t(t - 1)] && v >= flux[std::size_t(t + 1)]) maxima.push_back(t);
    }
    OnsetPlacer placer;
    if (maxima.empty() || !placer.prepare(flux, high, rate)) return false;
    std::nth_element(inside.begin(), inside.begin() + std::ptrdiff_t(inside.size() / 2), inside.end());
    const float median = inside[inside.size() / 2];
    std::stable_sort(maxima.begin(), maxima.end(),
                     [&](int a, int b) { return flux[std::size_t(a)] > flux[std::size_t(b)]; });
    for (int t : maxima) {
        if (!(flux[std::size_t(t)] > median)) break;
        Onset o;
        placer.place(t, o);
        o.peak += double(from), o.start += double(from), o.end += double(from);
        if (o.peak < lo || o.peak > hi || !level_rises(x, rate, o.peak)) continue;
        out.onset = o;
        out.rise = flux[std::size_t(t)] - median;
        return true;
    }
    return false;
}

std::vector<float> references(const std::vector<std::vector<Peak>>& peaks, std::size_t mics) {
    std::vector<std::vector<float>> rises(mics);
    for (const auto& event : peaks)
        for (const Peak& p : event) rises[p.mic].push_back(p.rise);
    std::vector<float> ref(mics, 0.0f);
    for (std::size_t m = 0; m < mics; ++m) {
        if (rises[m].empty()) continue;
        const std::size_t k = std::size_t(kReference * double(rises[m].size() - 1));
        std::nth_element(rises[m].begin(), rises[m].begin() + std::ptrdiff_t(k), rises[m].end());
        ref[m] = rises[m][k];
    }
    return ref;
}

bool known(const std::vector<Onset>& on, double t, double tol) {
    return std::any_of(on.begin(), on.end(), [&](const Onset& o) { return std::fabs(o.peak - t) <= tol; });
}

// A peak over the mic's strong threshold, shaped on that mic alone (4.3):
// the other mics' sound there is another drum's.
bool own_attack(const std::vector<float>& x, double rate, float reference, Peak& p) {
    if (p.rise < kStrongOnset * reference) return false;
    p.onset.strength = std::min(1.0f, p.rise / reference);
    std::vector<Onset> one{p.onset};
    shape_onsets({&x}, rate, one);
    p.onset = one.front();
    return true;
}

}  // namespace

KitEvents kit_gesture_onsets(const Members& mics, double rate, const std::vector<Onset>& pooled) {
    KitEvents out;
    out.onsets = pooled;
    out.hidden.assign(pooled.size(), 0);
    if (mics.size() < 2) return out;  // one mic: the pool is that mic's own detection
    std::vector<std::vector<Peak>> peaks(pooled.size());
    for (std::size_t e = 0; e < pooled.size(); ++e)
        for (std::size_t m = 0; m < mics.size(); ++m) {
            Peak p;
            p.mic = m;
            if (window_peak(mics[m], rate, pooled[e].peak, p)) peaks[e].push_back(p);
        }
    const std::vector<float> ref = references(peaks, mics.size());
    std::vector<Onset> added;
    for (auto& event : peaks) {
        // Earliest first: a later copy of the same attack is the bleed.
        std::stable_sort(event.begin(), event.end(),
                         [](const Peak& a, const Peak& b) { return a.onset.peak < b.onset.peak; });
        for (Peak& p : event) {
            if (!own_attack(mics[p.mic], rate, ref[p.mic], p)) continue;
            const double tol = kSameSeconds * rate;
            if (known(pooled, p.onset.peak, tol) || known(added, p.onset.peak, tol)) continue;
            added.push_back(p.onset);
        }
    }
    std::vector<Onset> all = pooled;
    all.insert(all.end(), added.begin(), added.end());
    std::vector<std::size_t> order(all.size());
    std::iota(order.begin(), order.end(), std::size_t(0));
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return all[a].peak < all[b].peak; });
    out.onsets.clear();
    out.hidden.clear();
    for (std::size_t i : order) {
        out.onsets.push_back(all[i]);
        out.hidden.push_back(i >= pooled.size() ? 1 : 0);
    }
    return out;
}

}  // namespace sonora::analyze::synctracks
