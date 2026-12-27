// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Punch against its bars (quality.json): static curve per ratio, attack
// and release, the optical tail, the colour modes, mix, and the common checks.
#include <cmath>
#include <string>

#include "sonora/dsp/dynamics.h"
#include "sonora/dsp/math.h"
#include "sonora/measure/measure.h"
#include "sonora/native/punch.h"

namespace sonora::native::suites {

namespace {

using measure::Chans;
using measure::Config;
using measure::Suite;

// The laws of ADR-0409, restated so that a changed table is caught here.
struct Law {
    float choice;
    double threshold, knee, ratio;
};
constexpr Law kLaws[] = {{1, -20, 24, 2}, {2, -17, 18, 3},  {3, -15, 12, 4},  {4, -13, 9, 6},
                         {5, -14, 18, 10}, {6, -10, 4, 20}, {7, -8, 1, 1000}};

Chans dc(double fs, const std::vector<std::pair<double, double>>& segs) {
    std::vector<Chans> parts;
    for (const auto& [secs, db] : segs) {
        Chans p = measure::silence(fs, secs);
        for (auto& c : p) {
            for (float& v : c) v = static_cast<float>(dsp::db_to_gain(db));
        }
        parts.push_back(std::move(p));
    }
    return measure::concat(parts);
}

void static_curve(Suite& s) {
    const double fs = 48000.0;
    double worst = 0.0;
    for (const Law& law : kLaws) {
        for (double level = -48.0; level <= 0.0; level += 4.0) {
            auto p = s.make();
            measure::apply(*p, {{"ratio", law.choice}, {"attack", 1.0f}, {"release", 50.0f}});
            p->prepare(fs, 128, 2);
            // Long enough for the optical memory to charge.
            const Chans y = measure::render(*p, dc(fs, {{2.0, level}}));
            const double out_db = dsp::gain_to_db(y[0].back());
            const double want = dsp::compressor_curve_db(level, law.threshold, law.ratio, law.knee);
            worst = std::fmax(worst, std::fabs(out_db - want));
        }
    }
    s.check_le("static curve vs gain computer, 7 ratios x 13 levels", worst, s.bar("punch.static_db"), "dB");
}

double gain_db_at(const Chans& x, const Chans& y, std::size_t i) {
    return dsp::gain_to_db(std::fabs(y[0][i] / x[0][i]));
}

// Seconds from `from` until the gain has made `part` of the way from its value
// before `from` to its value at `to` - 1; -1 if it never does.
double time_to(const Chans& x, const Chans& y, std::size_t from, std::size_t to, double part, double fs) {
    const double g0 = gain_db_at(x, y, from - 1), g1 = gain_db_at(x, y, to - 1);
    const double mark = g0 + part * (g1 - g0);
    for (std::size_t i = from; i < to; ++i) {
        const double g = gain_db_at(x, y, i);
        if ((g1 < g0 && g <= mark) || (g1 > g0 && g >= mark)) return static_cast<double>(i - from + 1) / fs;
    }
    return -1.0;
}

void attack_release(Suite& s) {
    const double tol = s.bar("punch.time_tolerance");
    const double part = 1.0 - std::exp(-1.0);
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        for (const auto& [a, r] : {std::pair<float, float>{1.0f, 50.0f}, {10.0f, 200.0f}, {50.0f, 1000.0f}}) {
            auto p = s.make();
            measure::apply(*p, {{"attack", a}, {"release", r}});
            p->prepare(fs, 128, 2);
            const double len = 6.0 * r * 1e-3 + 0.4;
            const Chans x = dc(fs, {{0.2, -40.0}, {len, -3.0}, {len, -40.0}});
            const Chans y = measure::render(*p, x);
            const auto n0 = static_cast<std::size_t>(0.2 * fs);
            const auto n1 = n0 + static_cast<std::size_t>(len * fs);
            const double ta = time_to(x, y, n0, n1, part, fs);
            const double tr = time_to(x, y, n1, y[0].size(), part, fs);
            const std::string at = " at " + std::to_string(static_cast<int>(fs)) + " Hz";
            s.check_le("attack " + std::to_string(a) + " ms, |measured/set - 1|" + at,
                       std::fabs(ta / (a * 1e-3) - 1.0), tol, "ratio", "measured " + std::to_string(ta * 1e3) + " ms");
            s.check_le("release " + std::to_string(r) + " ms, |measured/set - 1|" + at,
                       std::fabs(tr / (r * 1e-3) - 1.0), tol, "ratio", "measured " + std::to_string(tr * 1e3) + " ms");
        }
    }
}

void opto_memory(Suite& s) {
    const double fs = 48000.0;
    double t[2] = {0.0, 0.0};
    const float choices[2] = {static_cast<float>(punch::kRatio4), static_cast<float>(punch::kRatio10Opto)};
    for (int i = 0; i < 2; ++i) {
        auto p = s.make();
        measure::apply(*p, {{"ratio", choices[i]}, {"attack", 1.0f}, {"release", 200.0f}});
        p->prepare(fs, 128, 2);
        const Chans x = dc(fs, {{0.2, -40.0}, {2.0, -3.0}, {8.0, -40.0}});
        const Chans y = measure::render(*p, x);
        t[i] = time_to(x, y, static_cast<std::size_t>(2.2 * fs), y[0].size(), 0.9, fs);
    }
    const double bar = s.bar("punch.opto_memory");
    s.check("opto tail: time to 90 % recovery over that of 4:1", t[1] / t[0], bar, t[0] > 0.0 && t[1] >= bar * t[0],
            "ratio", "4:1 " + std::to_string(t[0]) + " s, opto " + std::to_string(t[1]) + " s");
}

void colour_and_mix(Suite& s) {
    const double fs = 48000.0;
    for (int mode = punch::kClean; mode <= punch::kOdd; ++mode) {
        auto p = s.make();
        measure::apply(*p, {{"ratio", 0.0f}, {"distortion", static_cast<float>(mode)}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, measure::sine(fs, 1000.0, -18.0, 1.2));
        const double thdn = measure::thdn_db(y[0], 19200, fs, 1000.0);
        if (mode == punch::kClean) {
            s.check_le("THD+N clean, 1:1, -18 dBFS", thdn, s.bar("punch.thdn_db"), "dB");
        } else {
            const std::string what = mode == punch::kEven ? "even" : "odd";
            const double lo = s.bar("punch.colour_min_db"), hi = s.bar("punch.colour_max_db");
            s.check("THD+N " + what + " at -18 dBFS", thdn, hi, thdn >= lo && thdn <= hi, "dB");
        }
    }
    auto p = s.make();
    measure::apply(*p, {{"mix", 0.0f}, {"input", 24.0f}, {"ratio", 6.0f}});
    p->prepare(fs, 128, 2);
    const Chans x = measure::noise(fs, -6.0, 0.5, 3u);
    const Chans y = measure::render(*p, x);
    double worst = 0.0;
    for (std::size_t c = 0; c < 2; ++c) {
        for (std::size_t i = 0; i < x[c].size(); ++i) worst = std::fmax(worst, std::fabs(y[c][i] - x[c][i]));
    }
    s.check("mix 0 % equals the dry input", worst, 0.0, worst == 0.0, "abs");
}

// Reported, not held: what each quality aliases with the fastest timing.
void aliasing(Suite& s) {
    const double fs = 48000.0;
    for (float q : {0.0f, 1.0f, 2.0f}) {
        auto p = s.make();
        measure::apply(*p, {{"quality", q}, {"input", 12.0f}, {"ratio", 8.0f}, {"attack", 0.05f}, {"release", 50.0f},
                            {"distortion", 2.0f}});
        p->prepare(fs, 128, 2);
        const Chans y = measure::render(*p, measure::sine(fs, 5000.0, -6.0, 1.2));
        s.info("aliasing, 5 kHz, all buttons, fastest, quality " + std::to_string(static_cast<int>(q)),
               measure::alias_dbc(y[0], 19200, fs, 5000.0), "dBc");
    }
}

}  // namespace

// The golden configuration, shared with the host tests (sonora-dsp-measure
// --host-fixture).
measure::Config punch_golden_config() {
    return {{"input", 8.0f}, {"attack", 3.0f}, {"release", 150.0f}, {"ratio", 4.0f},
            {"output", -2.0f}, {"distortion", 1.0f}, {"sc_hpf", 1.0f}, {"mix", 85.0f}};
}

int punch(const measure::Args& args) {
    Suite s("punch", [] { return make_punch(); }, args);
    static_curve(s);
    attack_release(s);
    opto_memory(s);
    colour_and_mix(s);
    aliasing(s);
    const Config golden = punch_golden_config();
    measure::check_common(s, golden,
                          {{"eco", {}}, {"standard", {{"quality", 1.0f}}}, {"high", {{"quality", 2.0f}}}});
    return s.finish();
}

}  // namespace sonora::native::suites
