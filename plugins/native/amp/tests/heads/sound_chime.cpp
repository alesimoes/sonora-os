// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Chime sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
// Then its balance: the head as played against its printed circuit, the
// reference its voicing is fitted to. The same playing, knobs and cabinet,
// compared in level and in the share of each band.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "sound_harness.h"

#include "cab_stage.h"
#include "heads/head_engine.h"
#include "sonora/cabinets/rig.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora;
using namespace sonora::native;
using namespace sonora::native::amp;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kVoice = kFirstHead + 4, kFft = 4096;
constexpr double kBands[][2] = {{120, 300}, {300, 1000}, {1000, 3000}, {3000, 6000}, {6000, 12000}};
constexpr int kBandCount = 5;
constexpr double kLevelBar = 2.0;                           // dB either way
constexpr double kBandBar[kBandCount] = {3, 3, 3, 4, 4};  // dB either way
// What the Bright switch adds in each band, against what the print's adds.
constexpr double kBrightBar = 2.5;  // dB either way

// A power chord struck twice a second, ringing off.
std::vector<float> playing() {
    std::vector<float> x(static_cast<std::size_t>(3.0 * kFs));
    double peak = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n) {
        const double t = static_cast<double>(n) / kFs;
        double v = 0.0;
        for (double f0 : {82.4, 123.5, 164.8})
            for (int k = 1; k <= 30; ++k) v += std::sin(dsp::kTwoPi * f0 * k * t + k * k) / (k * k < 36 ? k : k * k / 6.0);
        x[n] = static_cast<float>(v * std::exp(-std::fmod(t, 0.5) / 0.2));
        peak = std::max(peak, std::fabs(static_cast<double>(x[n])));
    }
    for (float& s : x) s = static_cast<float>(s * dsp::db_to_gain(-8.0) / peak);
    return x;
}

bool render(double gain, bool bright, const HeadEntry* table, std::vector<float>& x) {
    const cabinets::Rig r = cabinets::rig(kVoice, {});
    const char* why = "";
    HeadEngine head;
    cab::CabStage cabinet;
    if (!head.prepare(loaded_head(kVoice, {}, r, &why, table), HeadQuality::Eco, kFs, 1) ||
        !cabinet.prepare(cab_setup(r, 1, cabinets::kDefaultDistanceCm), kFs, 1))
        return false;
    HeadKnobs k;
    k.pos[at(HeadKnob::Gain)] = gain;
    k.pos[at(HeadKnob::Bright)] = bright ? 1.0 : 0.0;
    head.set_knobs(k, true);
    head.reset();
    for (std::size_t p = 0; p + HeadEngine::kChunk <= x.size(); p += HeadEngine::kChunk) {
        float* io[2] = {x.data() + p, nullptr};
        head.process(io, HeadEngine::kChunk);
        cabinet.process(io, HeadEngine::kChunk);
    }
    return true;
}

struct Figures {
    double level_db;
    double band_db[kBandCount];  // each against the whole
};

Figures figures(const std::vector<float>& y) {
    dsp::Fft fft;
    fft.prepare(kFft);
    std::vector<std::complex<double>> z(kFft);
    std::vector<double> p(kFft / 2, 0.0);
    for (std::size_t from = 0; from + kFft <= y.size(); from += kFft / 2) {
        for (std::uint32_t n = 0; n < kFft; ++n) z[n] = y[from + n] * (0.5 - 0.5 * std::cos(dsp::kTwoPi * n / kFft));
        fft.forward(z.data());
        for (std::uint32_t k = 0; k < kFft / 2; ++k) p[k] += std::norm(z[k]);
    }
    double energy = 0.0, all = 0.0, band[kBandCount] = {};
    for (float v : y) energy += static_cast<double>(v) * v;
    for (std::uint32_t k = 0; k < kFft / 2; ++k) {
        const double hz = k * kFs / kFft;
        if (hz < 20.0) continue;
        all += p[k];
        for (int b = 0; b < kBandCount; ++b)
            if (hz >= kBands[b][0] && hz < kBands[b][1]) band[b] += p[k];
    }
    Figures f;
    f.level_db = 10.0 * std::log10(energy / static_cast<double>(y.size()) + 1e-30);
    for (int b = 0; b < kBandCount; ++b) f.band_db[b] = 10.0 * std::log10(band[b] / (all + 1e-30) + 1e-30);
    return f;
}

// Failures of the balance at a low Gain, noon and a high one, Bright off.
int balance() {
    const struct {
        const char* name;
        double gain;
    } settings[] = {{"gain 2", 0.2}, {"noon", 0.5}, {"gain 8", 0.8}};
    int failures = 0;
    for (const auto& c : settings) {
        std::vector<float> circuit = playing(), played = circuit;
        if (!render(c.gain, false, kCircuits, circuit) || !render(c.gain, false, kHeads, played)) {
            std::printf("FAIL %s: prepare\n", c.name);
            return 1;
        }
        const Figures a = figures(circuit), b = figures(played);
        const auto check = [&](const char* what, double off, double bar) {
            const bool ok = std::fabs(off) <= bar;
            std::printf("%s %-8s against the circuit, %-12s %+6.1f dB  bar %.0f\n", ok ? "ok  " : "FAIL", c.name,
                        what, off, bar);
            failures += !ok;
        };
        check("level", b.level_db - a.level_db, kLevelBar);
        const char* names[] = {"120-300 Hz", "300-1000 Hz", "1-3 kHz", "3-6 kHz", "6-12 kHz"};
        for (int i = 0; i < kBandCount; ++i) check(names[i], b.band_db[i] - a.band_db[i], kBandBar[i]);
    }
    return failures;
}

// Failures of what Bright adds, band by band: the switch thrown on the head
// against the switch thrown on its printed circuit.
int bright_switch() {
    int failures = 0;
    for (const double gain : {0.2, 0.5, 0.8}) {
        Figures f[2][2];
        for (int table = 0; table < 2; ++table)
            for (int on = 0; on < 2; ++on) {
                std::vector<float> y = playing();
                if (!render(gain, on != 0, table ? kHeads : kCircuits, y)) return failures + 1;
                f[table][on] = figures(y);
            }
        const char* names[] = {"120-300 Hz", "300-1000 Hz", "1-3 kHz", "3-6 kHz", "6-12 kHz"};
        for (int i = 0; i < kBandCount; ++i) {
            const auto adds = [&](int table) {
                return f[table][1].level_db + f[table][1].band_db[i] - f[table][0].level_db - f[table][0].band_db[i];
            };
            const double off = adds(1) - adds(0);
            const bool ok = std::fabs(off) <= kBrightBar;
            std::printf("%s gain %.0f Bright adds %+5.1f dB, the circuit's %+5.1f, %-12s bar %.1f\n", ok ? "ok  " : "FAIL",
                        gain * 10.0, adds(1), adds(0), names[i], kBrightBar);
            failures += !ok;
        }
    }
    return failures;
}

}  // namespace

int main() {
    using namespace sonora::native::suites::head_sound;
    const int sound = run({
        {"chime", 4, sw(0), true, 36.5},
        {"chime bright", 4, sw(0), true, 0.0, true, true, {}},
    });
    const int off = balance() + bright_switch();
    std::printf("%d balance failures\n", off);
    return sound == 0 && off == 0 ? 0 : 1;
}
