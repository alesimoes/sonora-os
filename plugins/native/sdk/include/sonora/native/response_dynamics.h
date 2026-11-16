// SPDX-License-Identifier: GPL-3.0-or-later
//
// Small pieces the dynamics processors' Transfer models share (ADR-0272).
// The axis of a Transfer graph is the level of a steady key, in dB peak:
// a signal whose rectified level is constant, which is what "static, after
// the detector has settled" means. A sine's rectified level ripples, and a
// peak detector with a slower release reads it a little low, which is the
// detector's behaviour and not the static law. The circuit models (fet,
// opto) and the de-esser, whose side chains are filters, are stated for a
// 1 kHz tone (the de-esser's centre frequency) at that peak level; each
// model's header says so.
#pragma once

#include <cmath>
#include <cstdint>

#include "sonora/native/response.h"

namespace sonora::native {

// dB of the dry + mix (wet - dry) blend of a signal and its processed copy
// of gain `wet_db`, both in phase, as the parallel-mix controls make it.
inline double mixed_db(double wet_db, double mix) noexcept {
    const double m = mix < 0.0 ? 0.0 : (mix > 1.0 ? 1.0 : mix);
    const double g = (1.0 - m) + m * std::pow(10.0, wet_db / 20.0);
    return 20.0 * std::log10(g > 1e-12 ? g : 1e-12);
}

// The drag handle of a gain computer: it sits on the threshold, moves
// horizontally with it, and its wheel is the ratio (or the range).
inline std::uint32_t threshold_node(GraphNode* out, std::uint32_t max, std::int32_t threshold_param,
                                    std::int32_t wheel_param, float threshold_db) noexcept {
    if (max == 0) return 0;
    out[0] = GraphNode{};
    out[0].kind = NodeKind::Threshold;
    out[0].x_param = threshold_param;
    out[0].wheel_param = wheel_param;
    out[0].x = threshold_db;
    out[0].y = threshold_db;
    return 1;
}

}  // namespace sonora::native
