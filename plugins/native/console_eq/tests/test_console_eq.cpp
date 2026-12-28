// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Console EQ, control by control, where the harness suite (suite.cpp) does
// not reach: what is printed on the selectors, both ends of every gain knob at
// every position, the high pass's slope, output, polarity, EQ IN and bypass.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "sonora/native/console_eq.h"
#include "sonora/native/processor.h"

namespace {

using namespace sonora::native;
using namespace sonora::native::console_eq;

int g_failed = 0;

#define CHECK(cond, ...)                                                         \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond); \
            std::fprintf(stderr, " " __VA_ARGS__);                               \
            std::fprintf(stderr, "\n");                                          \
            ++g_failed;                                                          \
        }                                                                        \
    } while (0)

constexpr double kPi = 3.14159265358979323846;
constexpr double kFs = 48000.0;
constexpr std::size_t kSecond = 48000;

struct Setting {
    std::uint32_t index;
    float value;
};
using Settings = std::vector<Setting>;
using Signal = std::vector<float>;

Signal sine(double hz) {
    Signal x(2 * kSecond);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = static_cast<float>(0.01 * std::sin(2.0 * kPi * hz * static_cast<double>(i) / kFs));
    return x;
}

Signal run(const Settings& s, const Signal& in) {
    auto p = make_console_eq();
    for (const Setting& v : s) p->set_param(v.index, v.value);
    p->prepare(kFs, 128, 1);
    Signal out(in.size(), 0.0f);
    for (std::size_t pos = 0; pos < in.size(); pos += 128) {
        const auto m = static_cast<std::uint32_t>(std::min<std::size_t>(128, in.size() - pos));
        const float* i[1] = {in.data() + pos};
        float* o[1] = {out.data() + pos};
        p->process(AudioBuffers{i, o, nullptr, 1u, 0u, m}, nullptr, 0, Transport{});
    }
    return out;
}

// RMS over the last second: whole cycles of every integer frequency.
double level_db(const Settings& s, double hz) {
    const Signal y = run(s, sine(hz));
    double sum = 0.0;
    for (std::size_t i = kSecond; i < y.size(); ++i) sum += static_cast<double>(y[i]) * y[i];
    return 10.0 * std::log10(sum / kSecond + 1e-30);
}

// Against the flat unit, so the iron's corner divides out.
double gain_db(const Settings& s, double hz) { return level_db(s, hz) - level_db({}, hz); }

double printed_hz(const char* text) {
    if (std::strcmp(text, "off") == 0) return 0.0;
    return std::atof(text) * (std::strstr(text, "kHz") != nullptr ? 1000.0 : 1.0);
}

void selectors_read_what_they_do() {
    const auto p = make_console_eq();
    const struct {
        std::uint32_t id;
        const double* hz;
        int n;
    } kSelectors[] = {{kHighFreq, kHighFreqs, kHighSteps},
                      {kMidFreq, kMidFreqs, kMidSteps},
                      {kLowFreq, kLowFreqs, kLowSteps},
                      {kHpfFreq, kHpfFreqs, kHpfSteps}};
    for (const auto& s : kSelectors) {
        const ParamInfo& info = p->descriptor().params[s.id];
        CHECK(info.choice_count == static_cast<std::uint32_t>(s.n), "%s", info.id);
        for (int i = 0; i < s.n; ++i)
            CHECK(printed_hz(info.choices[i]) == s.hz[i], "%s: '%s' runs %.0f Hz", info.id, info.choices[i], s.hz[i]);
    }
}

// Each band at each position: the knob's whole travel, boost and cut. A bell
// is the knob at the mark, a shelf half of it.
void gains_at_every_position() {
    const struct {
        const char* name;
        std::uint32_t freq, gain, bell;
        const double* hz;
        int first, n;
        float range;
    } kBands[] = {{"high", kHighFreq, kHighGain, kHighBell, kHighFreqs, 0, kHighSteps, 16.0f},
                  {"mid", kMidFreq, kMidGain, kParamCount, kMidFreqs, 1, kMidSteps, 18.0f},
                  {"low", kLowFreq, kLowGain, kLowBell, kLowFreqs, 1, kLowSteps, 16.0f}};
    for (const auto& b : kBands) {
        const ParamInfo& info = make_console_eq()->descriptor().params[b.gain];
        CHECK(info.min == -b.range && info.max == b.range, "%s: %.0f to %.0f", b.name, info.min, info.max);
        for (int i = b.first; i < b.n; ++i) {
            for (const float g : {b.range, -b.range}) {
                Settings s = {{b.freq, float(i)}, {b.gain, g}};
                if (b.bell != kParamCount) {
                    const double shelf = gain_db(s, b.hz[i]);
                    CHECK(std::fabs(shelf - g / 2.0) < 0.15, "%s shelf %+.0f at %.0f Hz: %.2f", b.name, g, b.hz[i],
                          shelf);
                    s.push_back({b.bell, 1.0f});
                }
                const double bell = gain_db(s, b.hz[i]);
                CHECK(std::fabs(bell - g) < 0.15, "%s bell %+.0f at %.0f Hz: %.2f", b.name, g, b.hz[i], bell);
            }
        }
    }
}

// 18 dB per octave: 18.06 dB between two and three octaves under the corner.
void high_pass_slope() {
    const Settings s = {{kHpfFreq, 3.0f}};  // 160 Hz
    const double octave = gain_db(s, 40.0) - gain_db(s, 20.0);
    CHECK(std::fabs(octave - 18.06) < 0.5, "%.2f dB/oct", octave);
}

void output_phase_eq_in_and_bypass() {
    for (const float g : {18.0f, -18.0f}) {
        const double got = gain_db({{kOutput, g}}, 1000.0);
        CHECK(std::fabs(got - g) < 0.02, "output %+.0f: %.2f", g, got);
    }
    const Signal x = sine(700.0);
    const Signal flat = run({}, x), inverted = run({{kPhase, 1.0f}}, x);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) worst = std::max(worst, std::fabs(double(flat[i]) + inverted[i]));
    CHECK(worst < 1e-6, "phase: %.3g", worst);
    const Settings busy = {{kDrive, 10.0f}, {kMidFreq, 3.0f}, {kMidGain, 18.0f}, {kHpfFreq, 4.0f}};
    Settings out = busy;
    out.push_back({kEqIn, 0.0f});
    // Against the same drive: the iron stays in with the EQ out.
    const double left = level_db(out, 1600.0) - level_db({{kDrive, 10.0f}}, 1600.0);
    CHECK(std::fabs(left) < 0.05, "EQ out: %.3f", left);
    Settings bypassed = busy;
    bypassed.push_back({kBypass, 1.0f});
    CHECK(run(bypassed, x) == x, "bypass changes the input");
}

}  // namespace

int main() {
    selectors_read_what_they_do();
    gains_at_every_position();
    high_pass_slope();
    output_phase_eq_in_and_bypass();
    if (g_failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("dsp_console_eq: all checks passed\n");
    return 0;
}
