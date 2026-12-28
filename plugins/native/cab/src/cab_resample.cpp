// SPDX-License-Identifier: GPL-3.0-or-later
#include "cab_resample.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "sonora/dsp/resample.h"

namespace sonora::native::cab {

bool resample(const float* x, std::size_t n, double from, double to, std::vector<double>& y) {
    if (from == to) {
        y.assign(x, x + n);
        return true;
    }
    dsp::RatePlan plan;
    std::string err;
    if (!dsp::plan_rates(from, to, &plan, &err)) return false;
    const std::uint64_t pq = static_cast<std::uint64_t>(plan.p) * plan.q;
    std::uint64_t delay = plan.delay_up;
    if (2 * (delay + pq) + plan.p <= dsp::Resampler::kMaxCoefficients) delay = (delay + pq - 1) / pq * pq;
    constexpr std::uint32_t kChunk = 4096;
    dsp::Resampler rs;
    if (!rs.prepare(plan.p, plan.q, plan.cut_up, static_cast<std::uint32_t>(delay), kChunk)) return false;
    const std::size_t skip = static_cast<std::size_t>(std::llround(static_cast<double>(delay) / plan.q));
    const std::size_t out_n =
        std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(static_cast<double>(n) * to / from)));
    y.assign(out_n, 0.0);
    std::vector<float> zeros(kChunk, 0.0f), out(rs.max_out());
    std::size_t made = 0, fed = 0;
    while (made < skip + out_n) {
        const std::uint32_t m = static_cast<std::uint32_t>(std::min<std::size_t>(kChunk, n > fed ? n - fed : kChunk));
        const float* src = fed < n ? x + fed : zeros.data();
        const std::uint32_t got = rs.process(src, m, out.data(), static_cast<std::uint32_t>(out.size()));
        fed += m;
        for (std::uint32_t i = 0; i < got; ++i, ++made) {
            if (made >= skip && made - skip < out_n) y[made - skip] = out[i];
        }
    }
    return true;
}

}  // namespace sonora::native::cab
