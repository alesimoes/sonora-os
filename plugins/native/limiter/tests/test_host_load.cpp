// SPDX-License-Identifier: GPL-3.0-or-later
//
// The limiter loaded the way a plugin host loads a saved insert: activated at
// its defaults, then handed the session's values in its first blocks (LV2
// reads control ports only in run()). The look-ahead is a reconfiguring value,
// so until the host re-activates, the instance is the default zero-latency
// sample-peak limiter whatever the true-peak switch says. That is what let a
// master bounce read +0.3 dBTP against a -1 dB ceiling. Judged by the 16x
// reference meter (reference_peak.h), which shares no filter with either
// limiter stage.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "sonora/dsp/reference_peak.h"
#include "sonora/native/format/bridge.h"
#include "sonora/native/limiter.h"

#define CHECK(cond)                                                                \
    do {                                                                           \
        if (!(cond)) {                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
            return 1;                                                              \
        }                                                                          \
    } while (0)

namespace {

using namespace sonora::native;
using sonora::native::format::Bridge;

constexpr double kRate = 48000.0;
constexpr std::uint32_t kBlock = 128;
constexpr std::uint32_t kFrames = 48000;
const double kCeiling = std::pow(10.0, -1.0 / 20.0);

// Loud and rich up to Nyquist: full-band noise over a tone at fs/4 sampled
// off its crests, whose samples read 3 dB under its true peak.
std::vector<float> material(std::uint32_t seed) {
    std::vector<float> x(kFrames);
    std::uint32_t s = seed;
    for (std::uint32_t i = 0; i < kFrames; ++i) {
        s = s * 1664525u + 1013904223u;
        const double noise = static_cast<double>(s >> 8) / 8388608.0 - 1.0;
        const double tone = std::sin(3.14159265358979323846 * (0.5 * (i % 4) + 0.25));
        x[i] = static_cast<float>(0.5 * noise + 0.6 * tone);
    }
    return x;
}

void run(Bridge& b, std::vector<float>& l, std::vector<float>& r) {
    const Transport transport{};
    for (std::size_t at = 0; at < l.size(); at += kBlock) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, l.size() - at));
        float* io[2] = {l.data() + at, r.data() + at};
        const float* in[2] = {io[0], io[1]};
        b.run(in, io, n, transport);
    }
}

struct Result {
    std::uint32_t latency;
    double true_peak;
};

Result load_and_render(bool reactivate) {
    Bridge b(make_limiter(), 2);
    b.activate(kRate, kBlock);
    b.set_value(limiter::kInput, 5.5f);
    b.set_value(limiter::kCeiling, -1.0f);
    b.set_value(limiter::kRelease, 100.0f);
    b.set_value(limiter::kLookahead, 2.4f);
    b.set_value(limiter::kTruePeak, 1.0f);
    std::vector<float> l(4 * kBlock, 0.0f), r(4 * kBlock, 0.0f);
    run(b, l, r);
    if (reactivate) b.activate(kRate, kBlock);

    l = material(1);
    r = material(2);
    run(b, l, r);
    const double tp = std::max(sonora::dsp::reference_true_peak(l.data(), l.size(), kCeiling),
                               sonora::dsp::reference_true_peak(r.data(), r.size(), kCeiling));
    return {b.latency(), tp};
}

}  // namespace

int main() {
    const Result stale = load_and_render(false);
    const Result loaded = load_and_render(true);
    std::printf("without re-activation: latency %u, %.3f dBTP\n", stale.latency,
                20.0 * std::log10(stale.true_peak));
    std::printf("re-activated:          latency %u, %.3f dBTP\n", loaded.latency,
                20.0 * std::log10(loaded.true_peak));
    // Why the re-activation is not optional for a host.
    CHECK(stale.latency == 0);
    CHECK(stale.true_peak > kCeiling * 1.06);  // more than 0.5 dB over
    CHECK(loaded.latency > 0);
    CHECK(loaded.true_peak <= kCeiling);
    return 0;
}
