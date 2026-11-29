// SPDX-License-Identifier: GPL-3.0-or-later
//
// Sonora Tube Drive (neural) against its bars: the checks every processor
// runs (latency against the measured delay on the wet path, the dry path and
// the bypass, non-finite input, reset, denormals, zipper, golden, CPU). What
// the network sounds like against the tube stage it learned is not measured
// here: native_neural_selfcapture holds the capture to ADR-0322's gates.
#include <memory>

#include "sonora/measure/measure.h"
#include "sonora/native/tubeneural.h"

namespace sonora::native::suites {

using measure::Config;
using measure::Suite;

// The golden configuration, shared with the host tests (sonora-dsp-measure
// --host-fixture): the bundles are rendered through Sonora's hosts with it.
measure::Config tubeneural_golden_config() { return {{"input", 6.0f}, {"output", -3.0f}, {"mix", 90.0f}}; }

int tubeneural(const measure::Args& args) {
    Suite s("tubeneural",
            [] {
                auto p = make_tubeneural();
                // These checks compare instances, so each must load the
                // network: a loaded or instrumented machine can time one
                // prepare() past class E (the refusal has its own test,
                // native_tubeneural_capture).
                p->set_budget(tubeneural::Budget{1e12, 1e12});
                return std::unique_ptr<Processor>(std::move(p));
            },
            args);
    const Config golden = tubeneural_golden_config();
    measure::check_latency(s, {{"network, mix 100", {{"mix", 100.0f}}}, {"dry path, mix 0", {{"mix", 0.0f}}}});
    measure::check_nonfinite(s, golden);
    measure::check_reset(s, golden);
    measure::check_denormals(s, golden);
    measure::check_zipper(s, {}, "");
    measure::check_golden(s, golden);
    measure::check_cpu(s, golden);
    return s.finish();
}

}  // namespace sonora::native::suites
