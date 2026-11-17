// SPDX-License-Identifier: GPL-3.0-or-later
#include "path_sink.h"

namespace sonora {

namespace {

// -3 dB: a centred mono source panned at the -3 dB law folds back to unity.
constexpr float kFold = 0.70710678f;

void add_into(float* dst, const float* src, uint32_t n) noexcept SONORA_RT {
    for (uint32_t i = 0; i < n; ++i) dst[i] += src[i];
}

}  // namespace

void add_path_out(float* const* outputs, uint32_t output_count, uint32_t offset, uint16_t first,
                  uint8_t width, const float* L, const float* R, uint32_t n) noexcept SONORA_RT {
    const uint32_t c = first;
    if (c >= output_count) return;
    float* const out = outputs[c] + offset;
    if (width == 1) {
        for (uint32_t i = 0; i < n; ++i) out[i] += (L[i] + R[i]) * kFold;
        return;
    }
    add_into(out, L, n);
    if (c + 1u < output_count) add_into(outputs[c + 1u] + offset, R, n);
}

void fold_to_side(uint8_t side, float* L, float* R, uint32_t n) noexcept SONORA_RT {
    float* const keep = side == 2 ? R : L;
    float* const quiet = side == 2 ? L : R;
    for (uint32_t i = 0; i < n; ++i) {
        keep[i] = (L[i] + R[i]) * kFold;
        quiet[i] = 0.0f;
    }
}

}  // namespace sonora
