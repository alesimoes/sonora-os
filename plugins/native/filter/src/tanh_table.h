// SPDX-License-Identifier: GPL-3.0-or-later
//
// tanh for the ladder's loop, which needs it three times a sample at the
// oversampled rate: cubic Hermite between nodes 1/128 apart, whose slopes come
// free (1 - t^2). Within 1e-10 of std::tanh to 12, and 1 past it, where tanh is
// 1 to 1e-10.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>

#include "sonora/rt.h"

namespace sonora::native::ladder {

class TanhTable {
public:
    // Built once, on the first call: from prepare(), never on the audio thread.
    static const TanhTable& instance() {
        static const TanhTable table;
        return table;
    }

    double operator()(double x) const noexcept SONORA_RT {
        const double a = std::fabs(x);
        // The negated test sends a NaN here too, never to an index.
        if (!(a < kTop)) return x > 0.0 ? 1.0 : (x < 0.0 ? -1.0 : x);
        const double at = a * kPerUnit;
        const auto i = static_cast<std::size_t>(at);
        const double f = at - static_cast<double>(i);
        const double y0 = node_[i], y1 = node_[i + 1];
        const double m0 = (1.0 - y0 * y0) * kStep, m1 = (1.0 - y1 * y1) * kStep;
        const double rise = y1 - y0;
        const double y = y0 + f * (m0 + f * (3.0 * rise - 2.0 * m0 - m1 + f * (m0 + m1 - 2.0 * rise)));
        return x < 0.0 ? -y : y;
    }

private:
    static constexpr double kTop = 12.0, kPerUnit = 128.0, kStep = 1.0 / kPerUnit;
    TanhTable() {
        for (std::size_t i = 0; i < node_.size(); ++i) node_[i] = std::tanh(static_cast<double>(i) * kStep);
    }
    std::array<double, 12 * 128 + 2> node_;
};

}  // namespace sonora::native::ladder
