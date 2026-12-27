// SPDX-License-Identifier: GPL-3.0-or-later
//
// Stage 11: AS Imager with a floor (ADR-0389 section 11). Its parameters are
// the imager's own, at the same indices.
//
// In each band, with M and S the mean squares of mid and side, a pair with
// equal channels correlates at (M - S) / (M + S), and one with unequal
// channels at more than that while S < M. Folded to mono it loses
// 10 log10((M + S) / M). So one limit on S / M keeps both: at a correlation
// of 0.25 the ratio is 0.6 and the mono loss 2.0 dB.
//
// Only widening is held back. What came in wide stays as wide as it came:
// narrowing it is the operator's decision, not a guard's. The low band is
// never widened at all.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native::mastering2 {

constexpr double kFloorCorrelation = 0.25;  // aims above the promised 0.2: the average is 0.3 s long

std::unique_ptr<Processor> make_safe_imager();

}  // namespace sonora::native::mastering2
