// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Brass sounds, in figures. A mode: name, row of kHeads, switches,
// clean, and the hum margin of the solved circuit (never to fall below).
//
// And its balance against that circuit (brass.cpp), the reference the voicing
// is fitted to: the same playing, knobs and cabinet, compared in level and in
// the share of each band. A voicing that goes boomy, dull or, with Gain low,
// near silent fails.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <utility>
#include <vector>

#include "cab_stage.h"
#include "sound_harness.h"
#include "../../src/heads/head_engine.h"
#include "sonora/cabinets/rig.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora;
using namespace sonora::native;
using namespace sonora::native::amp;
using sonora::native::suites::head_sound::sw;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kVoice = kFirstHead + 1, kFft = 4096;
constexpr int kBandCount = 6;
constexpr double kBands[kBandCount][2] = {{40, 120},    {120, 300},   {300, 1000},
                                          {1000, 3000}, {3000, 6000}, {6000, 12000}};

struct Setting {
    const char* name;
    bool cascade;
    std::vector<std::pair<HeadKnob, double>> knobs;  // panel divisions, else noon
    double level_bar;                                // dB either way
    double band_bar[kBandCount];
};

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

bool render(const Setting& c, const HeadEntry* table, std::vector<float>& x) {
    const cabinets::Rig r = cabinets::rig(kVoice, {});
    const char* why = "";
    HeadEngine head;
    cab::CabStage cabinet;
    if (!head.prepare(loaded_head(kVoice, sw(0, false, c.cascade), r, &why, table), HeadQuality::Eco, kFs, 1) ||
        !cabinet.prepare(cab_setup(r, 1, cabinets::kDefaultDistanceCm), kFs, 1))
        return false;
    HeadKnobs k;
    for (const auto& [knob, division] : c.knobs) k.pos[at(knob)] = 0.1 * division;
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

int balance() {
    using K = HeadKnob;
    const std::vector<Setting> settings = {
        {"noon", true, {}, 3.0, {6, 6, 6, 4, 6, 10}},
        // Gain all but shut: known short of the circuit (voicing_brass.cpp).
        {"gain 0.3", true, {{K::Gain, 0.3}}, 13.0, {6, 6, 6, 6, 8, 12}},
        {"gain 3", true, {{K::Gain, 3}}, 4.0, {6, 6, 6, 4, 6, 15}},
        {"jumpered noon", false, {}, 6.0, {8, 8, 6, 8, 10, 20}},
    };
    int failures = 0;
    for (const Setting& c : settings) {
        std::vector<float> circuit = playing(), played = circuit;
        if (!render(c, kCircuits, circuit) || !render(c, kHeads, played)) {
            std::printf("FAIL %s: prepare\n", c.name);
            return 1;
        }
        const Figures a = figures(circuit), b = figures(played);
        const auto check = [&](const char* what, double off, double bar) {
            const bool ok = std::fabs(off) <= bar;
            std::printf("%s %-16s %-14s %+6.1f dB  bar %.0f\n", ok ? "ok  " : "FAIL", c.name, what, off, bar);
            failures += !ok;
        };
        check("level", b.level_db - a.level_db, c.level_bar);
        const char* names[] = {"40-120 Hz", "120-300 Hz", "300-1000 Hz", "1-3 kHz", "3-6 kHz", "6-12 kHz"};
        for (int i = 0; i < kBandCount; ++i) check(names[i], b.band_db[i] - a.band_db[i], c.band_bar[i]);
    }
    std::printf("%d balance failures\n", failures);
    return failures == 0 ? 0 : 1;
}

}  // namespace

int main() {
    using namespace sonora::native::suites::head_sound;
    const int sound = run({
        {"brass jumpered", 1, sw(0), false, 19.7},
        {"brass cascade", 1, sw(0, false, true), false, 2.0},
    });
    return balance() + sound == 0 ? 0 : 1;
}
