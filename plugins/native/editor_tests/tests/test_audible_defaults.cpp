// SPDX-License-Identifier: GPL-3.0-or-later
//
// A fresh AS Echo and AS Tape must be audible at their defaults. Owner
// report, mixing: "very little change in the sound" turning the knobs. A
// measurement (synthetic sine and impulse, no audio of anyone's) showed the
// knobs were exact, but the starting point was timid: the tape's drive at
// 0 dB left a -18 dBFS tone at 0.6 % THD, and the echo's first repeat sat 8.6
// dB under the dry with a tail that fell 10 dB per repeat. The defaults
// moved (tape drive +6 dB with output -6 dB so the level matches, echo mix
// 40 % and feedback 45 %); this test holds the result, and that the tape's
// level stays within 1.5 dB of what went in so the default is not just louder.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/native/delay.h"
#include "sonora/native/tape.h"

namespace {

using namespace sonora::native;
constexpr double kRate = 48000.0;
int failures = 0;

void check(bool ok, const char* what, double value) {
    std::printf("%s %s (%.3f)\n", ok ? "ok  " : "FAIL", what, value);
    if (!ok) ++failures;
}

std::vector<float> run(Processor& p, const std::vector<float>& x) {
    std::vector<float> out(x.size());
    std::vector<float> a(512), b(512), oa(512), ob(512);
    for (std::size_t pos = 0; pos < x.size(); pos += 512) {
        const std::size_t m = std::min<std::size_t>(512, x.size() - pos);
        for (std::size_t k = 0; k < 512; ++k) a[k] = b[k] = k < m ? x[pos + k] : 0.0f;
        const float* in[2] = {a.data(), b.data()};
        float* o[2] = {oa.data(), ob.data()};
        const AudioBuffers io{in, o, nullptr, 2, 0, static_cast<std::uint32_t>(m)};
        p.process(io, nullptr, 0, Transport{});
        for (std::size_t k = 0; k < m; ++k) out[pos + k] = oa[k];
    }
    return out;
}

double bin(const std::vector<float>& x, std::size_t a, std::size_t b, double f) {
    double re = 0, im = 0;
    for (std::size_t i = a; i < b; ++i) {
        re += x[i] * std::cos(2 * M_PI * f * static_cast<double>(i) / kRate);
        im += x[i] * std::sin(2 * M_PI * f * static_cast<double>(i) / kRate);
    }
    return 2 * std::sqrt(re * re + im * im) / static_cast<double>(b - a);
}

double db(double r) { return 20 * std::log10(std::max(r, 1e-12)); }

void tape_defaults() {
    auto p = make_tape();
    p->prepare(kRate, 512, 2);
    std::vector<float> s(96000);
    for (std::size_t i = 0; i < s.size(); ++i)
        s[i] = static_cast<float>(0.125892541 * std::sin(2 * M_PI * 1000.0 * static_cast<double>(i) / kRate));  // -18 dBFS
    const auto y = run(*p, s);
    const double f1 = bin(y, 48000, 96000, 1000);
    double h = 0;
    for (int k = 2; k <= 8; ++k) h += std::pow(bin(y, 48000, 96000, 1000.0 * k), 2);
    const double thd = 100 * std::sqrt(h) / f1;
    const double gain = db(f1 / bin(s, 48000, 96000, 1000));
    check(thd >= 1.0, "tape default: THD at -18 dBFS, 1 kHz, at least 1 %", thd);
    check(std::fabs(gain) <= 1.5, "tape default: level within 1.5 dB of the input", gain);
}

void echo_defaults() {
    auto p = make_delay();
    // 200 ms, no sync, so the repeats sit at known samples; everything else
    // is the default (mix, feedback, filters).
    const auto& d = p->descriptor();
    for (std::uint32_t i = 0; i < d.param_count; ++i) {
        const std::string id = d.params[i].id;
        if (id == "sync") p->set_param(i, 0.0f);
        if (id == "time_l") p->set_param(i, 200.0f);
        if (id == "link") p->set_param(i, 1.0f);
    }
    p->prepare(kRate, 512, 2);
    std::vector<float> x(48000 * 4, 0.0f);
    x[100] = 1.0f;
    const auto y = run(*p, x);
    auto peak = [&](int e) {
        const std::size_t c = 100 + static_cast<std::size_t>(e) * 9600;
        double m = 0;
        for (std::size_t i = c - 2; i <= c + 2; ++i) m = std::max(m, static_cast<double>(std::fabs(y[i])));
        return db(m);
    };
    const double dry = db(std::fabs(y[100]));
    check(peak(1) - dry >= -6.0, "echo default: first repeat within 6 dB of the dry", peak(1) - dry);
    check(peak(3) - peak(1) >= -18.0, "echo default: third repeat at most 18 dB under the first", peak(3) - peak(1));
}

}  // namespace

int main() {
    tape_defaults();
    echo_defaults();
    return failures == 0 ? 0 : 1;
}
