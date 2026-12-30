// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Razor sounds, in figures, and how near it stays to its printed
// circuit: the same playing, knobs and cabinet, compared in level and in the
// share of each band, on both channels and with crunch out and in. A mode:
// name, row of kHeads, switches, clean, and the hum margin of the solved
// circuit (never to fall below).
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include "cab_stage.h"
#include "heads/head_engine.h"
#include "sonora/cabinets/rig.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"
#include "sound_harness.h"

namespace {

using namespace sonora;
using namespace sonora::native;
using namespace sonora::native::amp;
using sonora::native::suites::head_sound::sw;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kVoice = kFirstHead, kFft = 4096;
constexpr double kBands[][2] = {{40, 120}, {120, 300}, {300, 1000}, {1000, 3000}, {3000, 6000}, {6000, 12000}};
constexpr const char* kBandNames[] = {"40-120 Hz", "120-300 Hz", "300-1000 Hz", "1-3 kHz", "3-6 kHz", "6-12 kHz"};
constexpr int kBandCount = 6;

struct Setting {
    const char* name;
    double gain, master;  // the channel's own; the rest at noon
    double level_bar;     // dB either way
    double band_bar[kBandCount];
};

constexpr Setting kSettings[] = {
    {"noon", 0.5, 0.5, 2.0, {3, 3, 3, 3, 3, 3}},
    {"low gain", 0.2, 0.7, 2.5, {3, 3, 3, 3, 3, 4}},
    {"high gain", 0.8, 0.5, 3.0, {3, 3, 3, 3, 3, 3}},
};

struct Play {
    const char* name;
    std::uint32_t channel;
    bool crunch;
};

constexpr Play kPlays[] = {{"lead", 1, false}, {"crunch", 0, true}, {"clean", 0, false}};

// A power chord struck twice a second, ringing off.
std::vector<float> playing() {
    std::vector<float> x(static_cast<std::size_t>(2.0 * kFs));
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

bool render(const Play& play, const Setting& c, const HeadEntry* table, std::vector<float>& x) {
    const cabinets::Rig r = cabinets::rig(kVoice, {});
    const char* why = "";
    HeadEngine head;
    cab::CabStage cabinet;
    if (!head.prepare(loaded_head(kVoice, sw(play.channel, play.crunch), r, &why, table), HeadQuality::Eco, kFs, 1) ||
        !cabinet.prepare(cab_setup(r, 1, cabinets::kDefaultDistanceCm), kFs, 1))
        return false;
    HeadKnobs k;
    k.pos[at(channel_knob(HeadKnob::Gain, play.channel))] = c.gain;
    k.pos[at(channel_knob(HeadKnob::Master, play.channel))] = c.master;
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
    int failures = 0;
    for (const Play& play : kPlays) {
        for (const Setting& c : kSettings) {
            std::vector<float> circuit = playing(), played = circuit;
            if (!render(play, c, kCircuits, circuit) || !render(play, c, kHeads, played)) {
                std::printf("FAIL %s %s: prepare\n", play.name, c.name);
                return 1;
            }
            const Figures a = figures(circuit), b = figures(played);
            const auto check = [&](const char* what, double off, double bar) {
                const bool ok = std::fabs(off) <= bar;
                std::printf("%s %-7s %-10s %-14s %+6.1f dB  bar %.0f\n", ok ? "ok  " : "FAIL", play.name, c.name, what,
                            off, bar);
                failures += !ok;
            };
            check("level", b.level_db - a.level_db, c.level_bar);
            for (int i = 0; i < kBandCount; ++i) check(kBandNames[i], b.band_db[i] - a.band_db[i], c.band_bar[i]);
        }
    }
    std::printf("%d balance failures\n", failures);
    return failures;
}

}  // namespace

int main() {
    using namespace sonora::native::suites::head_sound;
    const int sound = run({
        {"razor clean", 0, sw(0), true, 3.1},
        {"razor crunch", 0, sw(0, true), false, -0.3},
        {"razor lead", 0, sw(2), false, 0.9, false, false, {0.2, 0.5, 1.0}},
        {"razor clean bright", 0, sw(0), true, 0.0, true, true, {}},
        {"razor crunch bright", 0, sw(0, true), false, 0.0, true, true, {}},
    });
    return balance() == 0 && sound == 0 ? 0 : 1;
}
