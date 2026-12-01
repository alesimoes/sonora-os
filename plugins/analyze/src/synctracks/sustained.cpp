// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/sustained.h"

#include <algorithm>
#include <cmath>

#include "synctracks/onsets.h"

namespace sonora::analyze::synctracks {

namespace {

constexpr double kSilentRms = 3e-5;     // onsets.cpp's floor
constexpr double kActiveBelowDb = 50.0;
constexpr double kMeanSeconds = 0.15;
constexpr std::size_t kMinActive = 200;  // 0.27 s of frames at 48 kHz

double percentile(std::vector<float> v, double p) {
    if (v.empty()) return 0.0;
    const std::size_t k = std::min(v.size() - 1, std::size_t(p * double(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return v[k];
}

}  // namespace

std::vector<std::uint8_t> activity(const std::vector<const std::vector<float>*>& members, double rate,
                                   std::size_t frames) {
    const FluxParams fp = flux_params(rate);
    std::vector<float> rms(frames, 0.0f);
    for (const auto* m : members) {
        std::vector<double> cum(m->size() + 1, 0.0);
        for (std::size_t i = 0; i < m->size(); ++i) cum[i + 1] = cum[i] + double((*m)[i]) * (*m)[i];
        for (std::size_t t = 0; t < frames; ++t) {
            const std::size_t a = t * std::size_t(fp.hop), b = std::min(m->size(), a + std::size_t(fp.window));
            if (b <= a) continue;
            rms[t] = std::max(rms[t], float(std::sqrt((cum[b] - cum[a]) / double(b - a))));
        }
    }
    const double floor = std::max(kSilentRms, percentile(rms, 0.95) * std::pow(10.0, -kActiveBelowDb / 20.0));
    std::vector<std::uint8_t> on(frames, 0);
    for (std::size_t t = 0; t < frames; ++t) on[t] = rms[t] > floor ? 1 : 0;
    return on;
}

double flux_kappa(const std::vector<float>& f, const std::vector<std::uint8_t>& active, double rate) {
    const std::size_t n = f.size();
    if (n < 3 || active.size() != n) return 1e9;
    const double frame_rate = rate / flux_params(rate).hop;
    const std::size_t half = std::max<std::size_t>(2, std::size_t(kMeanSeconds * frame_rate));
    std::vector<double> cum(n + 1, 0.0);
    for (std::size_t i = 0; i < n; ++i) cum[i + 1] = cum[i] + f[i];
    std::vector<float> lf;
    for (std::size_t i = 0; i < n; ++i) {
        if (!active[i]) continue;
        const std::size_t a = i > half ? i - half : 0, b = std::min(n, i + half + 1);
        lf.push_back(float(std::max(0.0, f[i] - (cum[b] - cum[a]) / double(b - a))));
    }
    if (lf.size() < kMinActive) return 1e9;
    const double p75 = percentile(lf, 0.75);
    const double p995 = percentile(lf, 0.995);
    return p75 > 1e-9 ? p995 / p75 : 1e9;
}

double flux_periodicity(const std::vector<float>& f, const std::vector<std::uint8_t>& active, double rate) {
    const std::size_t n = f.size();
    if (n < 3 || active.size() != n) return 0.0;
    const double fr = rate / flux_params(rate).hop;
    double mean = 0.0;
    std::size_t cnt = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (active[i]) mean += f[i], ++cnt;
    if (cnt < kMinActive) return 0.0;
    mean /= double(cnt);
    const int lo = std::max(2, int(0.005 * fr)), hi = int(0.045 * fr);
    std::vector<double> r(std::size_t(hi + 2), 0.0);
    for (int L = 0; L <= hi + 1; ++L) {
        if (L > 0 && L < lo - 1) continue;
        double s = 0.0;
        for (std::size_t i = 0; i + std::size_t(L) < n; ++i)
            if (active[i] && active[i + std::size_t(L)]) s += (f[i] - mean) * (f[i + std::size_t(L)] - mean);
        r[std::size_t(L)] = s;
    }
    if (!(r[0] > 0.0)) return 0.0;
    for (int L = lo; L <= hi; ++L)
        if (r[std::size_t(L)] > r[std::size_t(L - 1)] && r[std::size_t(L)] >= r[std::size_t(L + 1)])
            return std::max(0.0, r[std::size_t(L)] / r[0]);
    return 0.0;
}

}  // namespace sonora::analyze::synctracks
