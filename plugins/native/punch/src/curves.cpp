// SPDX-License-Identifier: GPL-3.0-or-later
#include "curves.h"

namespace sonora::native::punch {

namespace {
// 1000:1 stands for "limit": the gain computer's slope is then 0 to 0.001.
constexpr Curve kCurves[kRatioCount] = {
    {0.0, 0.0, 1.0},       // 1:1, colour only
    {-20.0, 24.0, 2.0},
    {-17.0, 18.0, 3.0},
    {-15.0, 12.0, 4.0},
    {-13.0, 9.0, 6.0},
    {-14.0, 18.0, 10.0},   // optical style: high ratio behind a wide knee
    {-10.0, 4.0, 20.0},
    {-8.0, 1.0, 1000.0},
    {-18.0, 8.0, 20.0},    // all buttons: early and hard
};
}  // namespace

const Curve& curve_of(int ratio_choice) noexcept {
    const int i = ratio_choice < 0 ? 0 : (ratio_choice >= kRatioCount ? kRatioCount - 1 : ratio_choice);
    return kCurves[i];
}

}  // namespace sonora::native::punch
