// SPDX-License-Identifier: GPL-3.0-or-later
// RT60 and pre-delay on synthetic impulse responses of known values:
// exponentially decaying white noise after a silent lead-in. Tolerance: RT60
// within 5 % (the noise's own spread), pre-delay within 1 ms.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/reverb_measure.h"

using sonora::analyze::ReverbMeasurement;
using sonora::analyze::measure_reverb;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

namespace {
float lcg_noise(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return static_cast<float>(static_cast<double>(s >> 8) / 8388608.0 - 1.0);
}

std::vector<float> make_ir(double rate, double rt60, double pre_ms, double len_s, unsigned ch) {
    const std::size_t n = static_cast<std::size_t>(len_s * rate);
    const std::size_t pre = static_cast<std::size_t>(pre_ms * 1e-3 * rate);
    std::vector<float> v(n * ch, 0.0f);
    std::uint32_t s = 12345u;
    for (std::size_t i = pre; i < n; ++i) {
        const double env = std::pow(10.0, -3.0 * static_cast<double>(i - pre) / (rate * rt60));
        for (unsigned c = 0; c < ch; ++c) v[i * ch + c] = static_cast<float>(0.5 * env * lcg_noise(s));
    }
    return v;
}
}  // namespace

int main() {
    const double rts[] = {0.4, 1.2, 2.5};
    const double pres[] = {0.0, 30.0, 80.0};
    for (const double rate : {44100.0, 48000.0}) {
        for (int k = 0; k < 3; ++k) {
            const unsigned ch = k == 1 ? 2u : 1u;
            const auto ir = make_ir(rate, rts[k], pres[k], rts[k] * 1.6 + 0.3, ch);
            ReverbMeasurement m;
            std::string err;
            CHECK(measure_reverb(ir.data(), ir.size() / ch, ch, rate, m, err));
            std::printf("rate %.0f rt60 %.2f -> %.3f, pre %.1f -> %.2f\n", rate, rts[k], m.rt60_s,
                        pres[k], m.predelay_ms);
            CHECK(std::fabs(m.rt60_s - rts[k]) <= 0.05 * rts[k]);
            CHECK(std::fabs(m.predelay_ms - pres[k]) <= 1.0);
        }
    }
    // Flat noise does not decay 25 dB: refused, not guessed.
    std::vector<float> flat(48000);
    std::uint32_t s = 7u;
    for (auto& x : flat) x = lcg_noise(s) * 0.1f;
    ReverbMeasurement m;
    std::string err;
    CHECK(!measure_reverb(flat.data(), flat.size(), 1, 48000.0, m, err));
    const std::vector<float> silent(4800, 0.0f);
    CHECK(!measure_reverb(silent.data(), silent.size(), 1, 48000.0, m, err));
    CHECK(!measure_reverb(nullptr, 0, 1, 48000.0, m, err));
    std::puts("ok");
    return 0;
}
