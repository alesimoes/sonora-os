// SPDX-License-Identifier: GPL-3.0-or-later
//
// How a head sounds, in figures (Bulwark's are in its own file):
// aliasing (ADR-0011 section 6: -70 dBc), a clean channel that stays clean and
// a driven one that still follows the playing, little fizz, a recording's mains
// hum no nearer the playing than with the solved circuits, and no chopped tail.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "sound_harness.h"

#include "../../src/heads/head_engine.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"

namespace sonora::native::suites::head_sound {
namespace {

constexpr double kFs = 48000.0;
constexpr std::uint32_t kFft = 32768, kSettle = 24000;

int failures = 0;

void check(bool ok, const std::string& what, double value, double bar) {
    std::printf("%s %-58s %8.1f  bar %7.1f\n", ok ? "ok  " : "FAIL", what.c_str(), value, bar);
    failures += !ok;
}

// A sine on an exact bin of the transform, so no window is needed.
std::vector<float> sine(std::uint32_t bin, double dbfs, std::uint32_t frames = kSettle + kFft) {
    std::vector<float> x(frames);
    for (std::uint32_t n = 0; n < frames; ++n)
        x[n] = static_cast<float>(dsp::db_to_gain(dbfs) * std::sin(dsp::kTwoPi * bin * (n % kFft) / kFft));
    return x;
}

std::vector<double> spectrum(const std::vector<float>& y) {
    dsp::Fft fft;
    fft.prepare(kFft);
    std::vector<std::complex<double>> x(kFft);
    for (std::uint32_t n = 0; n < kFft; ++n) x[n] = y[kSettle + n];
    fft.forward(x.data());
    std::vector<double> p(kFft / 2);
    for (std::uint32_t k = 0; k < kFft / 2; ++k) p[k] = std::norm(x[k]);
    return p;
}

// Everything that is no harmonic of the tone (nor DC) against the tone.
double alias_dbc(const std::vector<float>& y, std::uint32_t bin) {
    const std::vector<double> p = spectrum(y);
    double other = 0.0;
    for (std::uint32_t k = 8; k < p.size(); ++k)
        if (k % bin != 0) other += p[k];
    return 10.0 * std::log10(other / p[bin] + 1e-30);
}

double rms_db(const std::vector<float>& y, std::size_t from, std::size_t to) {
    double e = 0.0;
    for (std::size_t n = from; n < to; ++n) e += static_cast<double>(y[n]) * y[n];
    return 10.0 * std::log10(e / static_cast<double>(to - from) + 1e-30);
}

// Every gain pot of the head at `gain`, every master at `master`; the rest at
// noon.
std::vector<float> play(const Mode& m, HeadQuality q, double gain, std::vector<float> x, double master = 0.5) {
    const std::uint32_t voice = kFirstHead + m.head;
    const char* why = "";
    const HeadSpec spec = loaded_head(voice, m.s, cabinets::rig(voice, {}), &why);
    HeadEngine e;
    if (!e.prepare(spec, q, kFs, 1)) {
        std::printf("FAIL prepare %s: %s %s\n", m.name, why, e.error());
        ++failures;
        return x;
    }
    HeadKnobs k;
    for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3}) k.pos[at(g)] = gain;
    for (HeadKnob g : {HeadKnob::Master, HeadKnob::Master2, HeadKnob::Master3}) k.pos[at(g)] = master;
    if (m.bright) k.pos[at(HeadKnob::Bright)] = 1.0;
    e.set_knobs(k, true);
    e.reset();
    x.resize((x.size() + HeadEngine::kChunk - 1) / HeadEngine::kChunk * HeadEngine::kChunk);
    for (std::size_t p = 0; p < x.size(); p += HeadEngine::kChunk) {
        float* io[2] = {x.data() + p, nullptr};
        e.process(io, HeadEngine::kChunk);
    }
    return x;
}

// Standard, the default, is held to the bar at Gain 2, 5 and 10 with the
// Master at noon, then at Master 2 and 10 (the power end's own curves) with the
// Gain at noon and at the top. Eco, the usual factor, is held where it was
// (eco_gains); elsewhere its figure is recorded, not judged.
void aliasing(const Mode& m) {
    constexpr double kSettings[][2] = {{0.2, 0.5}, {0.5, 0.5}, {1.0, 0.5}, {0.5, 0.2}, {0.5, 1.0}, {1.0, 1.0}};
    for (HeadQuality q : {HeadQuality::Eco, HeadQuality::Standard})
        for (const auto& [gain, master] : kSettings) {
            const bool eco = q == HeadQuality::Eco;
            const bool held =
                !eco || (master == 0.5 && std::find(m.eco_gains.begin(), m.eco_gains.end(), gain) != m.eco_gains.end());
            for (std::uint32_t bin : {851u, 3415u}) {  // 1246 and 5002 Hz
                const double db = alias_dbc(play(m, q, gain, sine(bin, -18.0), master), bin);
                const std::string what = std::string(m.name) + (eco ? " eco" : " standard") + ", gain " +
                                         std::to_string(static_cast<int>(gain * 10.0 + 0.5)) + ", master " +
                                         std::to_string(static_cast<int>(master * 10.0 + 0.5)) + ", " +
                                         std::to_string(static_cast<int>(bin * kFs / kFft)) + " Hz: aliasing, dBc";
                if (held) check(db <= -70.0, what, db, -70.0);
                else std::printf("info %-58s %8.1f\n", what.c_str(), db);
            }
        }
}

// A clean channel at a low Gain gives back most of 24 dB; a driven one less,
// but never none of it.
void follows_the_playing(const Mode& m) {
    const auto level = [&](double dbfs) {
        const std::vector<float> y = play(m, HeadQuality::Eco, m.clean ? 0.3 : 0.6, sine(150, dbfs));
        return rms_db(y, kSettle, kSettle + kFft);
    };
    const double drop = level(-18.0) - level(-42.0);
    const double lo = m.clean ? 17.0 : 3.0, hi = m.clean ? 26.0 : 17.0;
    check(drop >= lo && drop <= hi, std::string(m.name) + ": 24 dB less in, dB less out", drop, lo);
}

std::vector<float> power_chord() {
    std::vector<float> x(kSettle + kFft, 0.0f);
    for (std::size_t n = 0; n < x.size(); ++n)
        for (std::uint32_t bin : {56u, 84u, 112u})  // E2, B2, E3
            x[n] += static_cast<float>(0.08 * std::sin(dsp::kTwoPi * bin * (n % kFft) / kFft));
    return x;
}

void not_fizzy(const Mode& m) {
    const std::vector<double> p = spectrum(play(m, HeadQuality::Eco, 0.6, power_chord()));
    const auto band = [&](double lo, double hi) {
        double e = 0.0;
        for (std::size_t k = 0; k < p.size(); ++k)
            if (k * kFs / kFft >= lo && k * kFs / kFft < hi) e += p[k];
        return 10.0 * std::log10(e + 1e-30);
    };
    const double over = band(120, 500) - band(6000, 24000);
    check(over >= 15.0, std::string(m.name) + ": body over the fizz, dB", over, 15.0);
}

// A DI's 120 and 240 Hz mains lines (-80 and -83 dBFS, raised 15 dB by the
// input control) against a played chord, at a high Gain.
void hum_margin(const Mode& m) {
    std::vector<float> hum(kSettle + kFft);
    for (std::size_t n = 0; n < hum.size(); ++n) {
        const double t = dsp::kTwoPi * static_cast<double>(n % kFft) / kFft;
        hum[n] = static_cast<float>(dsp::db_to_gain(-65.0) * std::sin(82 * t) +
                                    dsp::db_to_gain(-68.0) * std::sin(164 * t));
    }
    const double margin = rms_db(play(m, HeadQuality::Eco, 0.8, power_chord()), kSettle, kSettle + kFft) -
                          rms_db(play(m, HeadQuality::Eco, 0.8, hum), kSettle, kSettle + kFft);
    check(margin >= m.hum_bar, std::string(m.name) + ": hum under the playing, dB", margin, m.hum_bar);
}

// A dying note fades with no step down, and silence after it is silence.
void tail(const Mode& m) {
    constexpr std::uint32_t kWin = 4800;
    std::vector<float> x(48 * kWin, 0.0f);
    for (std::size_t n = 0; n < 40 * kWin; ++n)
        x[n] = static_cast<float>(0.2 * std::exp(-static_cast<double>(n) / (0.5 * kFs)) *
                                  std::sin(dsp::kTwoPi * 110.0 * n / kFs));
    const std::vector<float> y = play(m, HeadQuality::Eco, 0.5, x);
    double worst = 0.0;
    for (std::uint32_t w = 2; w < 40; ++w)
        worst = std::max(worst, rms_db(y, (w - 1) * kWin, w * kWin) - rms_db(y, w * kWin, (w + 1) * kWin));
    check(worst <= 6.0, std::string(m.name) + ": worst fall of a fading note, dB", worst, 6.0);
    const double quiet = rms_db(y, 46 * kWin, 48 * kWin);
    check(quiet <= -100.0, std::string(m.name) + ": 0.6 s after it, dBFS", quiet, -100.0);
}

}  // namespace

int run(const std::vector<Mode>& modes) {
    for (const Mode& m : modes) {
        aliasing(m);
        if (m.alias_only) continue;
        follows_the_playing(m);
        not_fizzy(m);
        hum_margin(m);
        tail(m);
    }
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}

}  // namespace sonora::native::suites::head_sound
