// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/monitor_section.h"

namespace sonora {

void MonitorSection::process(float* left, float* right, uint32_t n) noexcept SONORA_RT {
    const float gain = mute() ? 0.0f : (dim() ? kDimGain : 1.0f);
    const float sum = mono() ? 1.0f : 0.0f;
    const float g0 = gain_;
    const float s0 = sum_;
    if (n == 0) return;
    gain_ = gain;
    sum_ = sum;
    // Untouched, to the bit, while nothing is on.
    if (g0 == 1.0f && gain == 1.0f && s0 == 0.0f && sum == 0.0f) return;
    const float step = 1.0f / static_cast<float>(n);
    const bool pair = left != nullptr && right != nullptr && left != right;
    float* const one = left != nullptr ? left : right;
    for (uint32_t i = 0; i < n; ++i) {
        const float a = static_cast<float>(i + 1) * step;
        const float g = g0 + (gain - g0) * a;
        if (!pair) {
            if (one != nullptr) one[i] *= g;
            continue;
        }
        const float s = s0 + (sum - s0) * a;
        const float mid = 0.5f * (left[i] + right[i]);
        left[i] = g * (left[i] + (mid - left[i]) * s);
        right[i] = g * (right[i] + (mid - right[i]) * s);
    }
}

}  // namespace sonora
