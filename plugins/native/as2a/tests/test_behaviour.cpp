// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the AS-2A does over time: the meter telemetry (reduction rises with
// peak reduction, the output follows the level), the side-chain high-pass,
// the external key, a long noise run, a bit-exact reset and independence
// of the host's block size.
#include <cstring>

#include "test_util.h"

using namespace as2a_test;
using namespace sonora::native;
namespace m = sonora::measure;

namespace {

struct Meters {
    float gr = 0.0f, out = 0.0f, lamp = 0.0f;
    bool ok = false;
};

// Renders `x` and reads the telemetry frame the last block published.
Meters meters_after(const Params& p, const Chans& x) {
    auto proc = make(p, static_cast<std::uint32_t>(x.size()));
    run(*proc, x);
    sonora::plugin::TelemetrySnapshot s;
    Meters r;
    auto* base = dynamic_cast<ProcessorBase*>(proc.get());
    r.ok = base != nullptr && base->telemetry().read(s);
    if (r.ok) {
        r.gr = s.meters[as2a::kMeterGr];
        r.out = s.meters[as2a::kMeterOut];
        r.lamp = s.meters[as2a::kMeterLamp];
        r.ok = (s.meter_mask & (1u << as2a::kMeterLamp)) != 0 && (s.meter_mask & (1u << as2a::kMeterGr)) != 0;
    }
    return r;
}

void telemetry() {
    const Chans loud = m::sine(kFs, 1000.0, -6.0, 3.0, 2);
    const Meters lo = meters_after({{"peak_reduction", 20.0f}}, loud);
    const Meters hi = meters_after({{"peak_reduction", 100.0f}}, loud);
    const Meters off = meters_after({{"peak_reduction", 0.0f}}, loud);
    expect(lo.ok && hi.ok && off.ok, "the gr and lamp meters are published");
    expect(off.gr < 0.5f, "no reduction at peak reduction 0 (" + num(off.gr) + " dB)");
    expect(hi.gr > 1.0f && hi.gr > lo.gr + 0.1f, "reduction rises with peak reduction (" + num(lo.gr) + " -> " + num(hi.gr) + ")");
    expect(hi.lamp > off.lamp && hi.lamp <= 1.0f && off.lamp >= 0.0f, "the lamp follows the drive (" + num(off.lamp) + " -> " + num(hi.lamp) + ")");
    // The output meter follows the level, at unity (minimum reduction, gain 0).
    const Meters a = meters_after({{"peak_reduction", 0.0f}}, m::sine(kFs, 1000.0, -20.0, 1.0, 2));
    const Meters b = meters_after({{"peak_reduction", 0.0f}}, m::sine(kFs, 1000.0, -40.0, 1.0, 2));
    expect(std::fabs(a.out - -20.0f) < 1.5f, "out meter near -20 dBFS for a -20 dBFS tone (" + num(a.out) + ")");
    expect(std::fabs((a.out - b.out) - 20.0f) < 1.0f, "out meter follows a 20 dB step (" + num(a.out - b.out) + ")");
}

void side_chain_high_pass() {
    const Chans low = m::sine(kFs, 60.0, -12.0, 3.0, 1);
    const double off = reduction_db({{"peak_reduction", 100.0f}, {"sc_hp", 0.0f}}, low);
    const double on = reduction_db({{"peak_reduction", 100.0f}, {"sc_hp", 1.0f}}, low);
    expect(off - on > 0.5, "sc_hp on reduces a 60 Hz tone less (" + num(off) + " -> " + num(on) + " dB)");
}

void external_key() {
    const Chans x = m::sine(kFs, 1000.0, -12.0, 3.0, 1);
    const double own = reduction_db({{"peak_reduction", 100.0f}}, x);
    // The input as the key is the switch off, up to the audio path's own nonlinearity.
    const double same = reduction_db({{"peak_reduction", 100.0f}, {"external_sc", 1.0f}}, x, 0, &x);
    expect(own > 1.0 && std::fabs(own - same) < 1.5, "key = input is about the switch off (" + num(own) + " / " + num(same) + ")");
    const Chans quiet = m::sine(kFs, 1000.0, -80.0, 3.0, 1);
    const double none = reduction_db({{"peak_reduction", 100.0f}, {"external_sc", 1.0f}}, x, 0, &quiet);
    expect(none < 0.5, "a quiet key leaves a loud input alone (" + num(none) + " dB)");
}

void long_noise_is_stable() {
    const double seconds = m::quick() ? 3.0 : 10.0;
    const Chans x = m::noise(kFs, -6.0, seconds, 21, 2);
    auto p = make({{"peak_reduction", 100.0f}, {"gain", 24.0f}}, 2);
    const Chans y = run(*p, x);
    double worst = 0.0;
    bool finite = true;
    for (const auto& ch : y)
        for (float v : ch) {
            finite = finite && std::isfinite(v);
            worst = std::fmax(worst, std::fabs(v));
        }
    expect(finite, "noise, full reduction and +24 dB gain: finite");
    // 12 dB of headroom above 0 dBFS and +24 dB of make-up bound the output.
    expect(worst < 100.0, "noise: the output stays bounded (" + num(worst) + ")");
}

void bit_exact_reset() {
    const Params set = {{"peak_reduction", 85.0f}, {"gain", 3.0f}, {"sc_hp", 1.0f}};
    const Chans x = m::noise(kFs, -9.0, 1.0, 31, 2);
    auto reused = make(set, 2);
    run(*reused, m::noise(kFs, -3.0, 1.0, 32, 2));  // leave state behind
    reused->reset();
    auto fresh = make(set, 2);
    const Chans a = run(*reused, x), b = run(*fresh, x);
    expect(a[0] == b[0] && a[1] == b[1], "reset(): the same render as a fresh processor, bit for bit");
}

void block_size_independence() {
    const Params set = {{"peak_reduction", 85.0f}, {"gain", 3.0f}};
    const Chans x = m::noise(kFs, -9.0, 1.0, 41, 2);
    auto ref = make(set, 2);
    const Chans y = run(*ref, x, 128);
    for (std::uint32_t block : {1u, 7u, 16u, 37u, 500u}) {
        auto p = make(set, 2);
        const Chans z = run(*p, x, block);
        expect(max_abs_diff(y[0], z[0]) < 1e-7 && max_abs_diff(y[1], z[1]) < 1e-7,
               "the output does not depend on the block size (" + std::to_string(block) + ")");
    }
}

}  // namespace

int main() {
    telemetry();
    side_chain_high_pass();
    external_key();
    long_noise_is_stable();
    bit_exact_reset();
    block_size_independence();
    if (failures() == 0) std::printf("native_as2a_behaviour: all checks passed\n");
    return failures() == 0 ? 0 : 1;
}
