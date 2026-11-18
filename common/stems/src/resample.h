#pragma once
// Offline windowed-sinc resampler for the model adapter (ADR-0284 §3). Hann-
// windowed sinc, 32 zero crossings per side, cutoff scaled down when
// decimating so nothing aliases. O(n * taps): fine off the audio thread.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sonora::stems::detail {

inline std::vector<float> resample(const float* in, std::int64_t n, int rate_in, int rate_out) {
    if (rate_in == rate_out) return std::vector<float>(in, in + n);
    const std::int64_t m = (n * rate_out + rate_in - 1) / rate_in;
    const double step = double(rate_in) / rate_out;
    const double fc = std::min(1.0, double(rate_out) / rate_in);
    const double half = 32 / fc;
    const double pi = 3.14159265358979323846;
    std::vector<float> out(std::size_t(std::max<std::int64_t>(m, 0)));
    for (std::int64_t k = 0; k < m; ++k) {
        const double t = k * step;
        const std::int64_t lo = std::max<std::int64_t>(0, std::int64_t(std::ceil(t - half)));
        const std::int64_t hi = std::min<std::int64_t>(n - 1, std::int64_t(std::floor(t + half)));
        double acc = 0;
        for (std::int64_t i = lo; i <= hi; ++i) {
            const double x = (i - t) * fc;
            const double sinc = x == 0 ? 1.0 : std::sin(pi * x) / (pi * x);
            const double w = 0.5 + 0.5 * std::cos(pi * (i - t) / half);
            acc += in[i] * sinc * w;
        }
        out[std::size_t(k)] = float(acc * fc);
    }
    return out;
}

}  // namespace sonora::stems::detail
