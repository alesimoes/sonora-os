// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Spring under the common harness checks: no latency in either tank,
// non-finite input, reset, denormals, zipper, golden, CPU. What it does to a
// sound is test_spring.cpp.
#include "sonora/measure/measure.h"
#include "sonora/native/spring.h"

namespace sonora::native::suites {

measure::Config spring_golden_config() {
    return {{"decay", 2.0f}, {"predelay", 8.0f}, {"low_cut", 150.0f}, {"bass", 2.0f}, {"treble", -3.0f}, {"mix", 45.0f}};
}

int spring(const measure::Args& args) {
    measure::Suite s("spring", [] { return make_spring(); }, args);
    const measure::Config golden = spring_golden_config();
    const measure::Config zipper = {{"mix", 50.0f}, {"decay", 1.5f}};
    measure::check_common(s, golden, {{"studio", {}}, {"amp", {{"tank", 1.0f}}}}, &zipper);
    return s.finish();
}

}  // namespace sonora::native::suites
