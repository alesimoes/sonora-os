// SPDX-License-Identifier: GPL-3.0-or-later
//
// How Bulwark sounds, in figures: aliasing (ADR-0011 section 6: -70 dBc, in
// Standard everywhere and in Eco where it was held before), that the playing level still changes what comes out, and that it is
// thick rather than fizzy. Through HeadEngine alone, so no circuit or table is
// assumed and the same file judges any way of playing the head.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../../src/heads/head_engine.h"
#include "../../src/heads/head_rig.h"
#include "sonora/dsp/fft.h"
#include "sonora/dsp/math.h"

namespace {

using namespace sonora;
using namespace sonora::native::amp;

constexpr double kFs = 48000.0;
constexpr std::uint32_t kFft = 32768, kSettle = 24000;
constexpr std::uint32_t kBulwark = static_cast<std::uint32_t>(10);  // Voice::Bulwark

int failures = 0;

void check(bool ok, const std::string& what, double value, double bar) {
    std::printf("%s %-58s %8.1f  bar %7.1f\n", ok ? "ok  " : "FAIL", what.c_str(), value, bar);
    failures += !ok;
}

std::vector<float> play(std::uint32_t channel, HeadQuality q, double gain, std::vector<float> x,
                        double depth = 0.5, double master = 0.5) {
    HeadSwitches s;
    s.channel = channel;
    s.boost = true;
    const char* why = "";
    const HeadSpec spec = loaded_head(kBulwark, s, cabinets::rig(kBulwark, {}), &why);
    HeadEngine e;
    if (!e.prepare(spec, q, kFs, 1)) {
        std::printf("FAIL prepare: %s %s\n", why, e.error());
        ++failures;
        return x;
    }
    HeadKnobs k;
    for (HeadKnob g : {HeadKnob::Gain, HeadKnob::Gain2, HeadKnob::Gain3}) k.pos[at(g)] = gain;
    for (HeadKnob g : {HeadKnob::Master, HeadKnob::Master2, HeadKnob::Master3}) k.pos[at(g)] = master;
    k.pos[at(HeadKnob::Depth)] = depth;
    e.set_knobs(k, true);
    e.reset();
    x.resize((x.size() + HeadEngine::kChunk - 1) / HeadEngine::kChunk * HeadEngine::kChunk);
    for (std::size_t p = 0; p < x.size(); p += HeadEngine::kChunk) {
        float* io[2] = {x.data() + p, nullptr};
        e.process(io, HeadEngine::kChunk);
    }
    return x;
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

// Standard is held everywhere; Eco at rhythm's and lead's noon, its other
// figures recorded.
void aliasing() {
    constexpr double kSettings[][2] = {{0.2, 0.5}, {0.5, 0.5}, {1.0, 0.5}, {0.5, 0.2}, {0.5, 1.0}, {1.0, 1.0}};
    for (std::uint32_t channel : {0u, 1u, 2u})
        for (HeadQuality q : {HeadQuality::Eco, HeadQuality::Standard})
            for (const auto& [gain, master] : kSettings)
                for (std::uint32_t bin : {851u, 3415u}) {  // 1246 and 5002 Hz
                    const bool eco = q == HeadQuality::Eco;
                    const double db = alias_dbc(play(channel, q, gain, sine(bin, -18.0), 0.5, master), bin);
                    const std::string what = "aliasing, channel " + std::to_string(channel) +
                                             (eco ? " eco, gain " : " standard, gain ") +
                                             std::to_string(static_cast<int>(gain * 10.0 + 0.5)) + ", master " +
                                             std::to_string(static_cast<int>(master * 10.0 + 0.5)) + ", " +
                                             std::to_string(static_cast<int>(bin * kFs / kFft)) + " Hz, dBc";
                    if (!eco || (channel > 0 && gain == 0.5 && master == 0.5)) check(db <= -70.0, what, db, -70.0);
                    else std::printf("info %-58s %8.1f\n", what.c_str(), db);
                }
}

// 24 dB softer in must come out softer: the old cascade gave back 0.3 dB.
void follows_the_playing() {
    for (std::uint32_t channel : {1u, 2u}) {
        const auto level = [&](double dbfs) {
            const std::vector<float> y = play(channel, HeadQuality::Eco, 0.5, sine(150, dbfs));
            return rms_db(y, kSettle, kSettle + kFft);
        };
        const double drop = level(-18.0) - level(-42.0);
        check(drop >= 4.0 && drop <= 16.0,
              "channel " + std::to_string(channel) + ": 24 dB less in, dB less out (4 to 16)", drop, 4.0);
    }
}

// Low chord at guitar level: the body (120 to 500 Hz) stands up to the edge
// (2.5 to 5 kHz), and above 6 kHz there is little.
void thick_not_fizzy() {
    std::vector<float> x(kSettle + kFft, 0.0f);
    for (std::size_t n = 0; n < x.size(); ++n)
        for (std::uint32_t bin : {56u, 84u, 112u})  // E2, B2, E3
            x[n] += static_cast<float>(0.08 * std::sin(dsp::kTwoPi * bin * (n % kFft) / kFft));
    const std::vector<double> p = spectrum(play(2, HeadQuality::Eco, 0.6, x));
    const auto band = [&](double lo, double hi) {
        double e = 0.0;
        for (std::size_t k = 0; k < p.size(); ++k)
            if (k * kFs / kFft >= lo && k * kFs / kFft < hi) e += p[k];
        return 10.0 * std::log10(e + 1e-30);
    };
    const double body = band(120, 500);
    check(body - band(2500, 5000) >= 6.0, "body over the edge, dB", body - band(2500, 5000), 6.0);
    check(body - band(6000, 24000) >= 15.0, "body over the fizz, dB", body - band(6000, 24000), 15.0);
}

// A recording's mains lines must not stand up in the pauses: a DI with 120 Hz
// at -80 dBFS and 240 Hz at -83, raised 15 dB by the input control, at a
// high-gain setting. Each line against the level of a played chord.
void mains_hum_stays_down() {
    std::vector<float> hum(kSettle + kFft), chord(hum.size(), 0.0f);
    for (std::size_t n = 0; n < hum.size(); ++n) {
        const double t = dsp::kTwoPi * static_cast<double>(n % kFft) / kFft;
        hum[n] = static_cast<float>(dsp::db_to_gain(-65.0) * std::sin(82 * t) +
                                    dsp::db_to_gain(-68.0) * std::sin(164 * t));  // 120 and 240 Hz
        for (std::uint32_t bin : {56u, 84u, 112u}) chord[n] += static_cast<float>(0.08 * std::sin(bin * t));
    }
    const double playing = rms_db(play(2, HeadQuality::Eco, 0.64, chord, 0.8), kSettle, kSettle + kFft);
    const std::vector<double> p = spectrum(play(2, HeadQuality::Eco, 0.64, hum, 0.8));
    // A bin's power as the rms of its sine.
    const auto line = [&](std::uint32_t bin) {
        return 10.0 * std::log10(2.0 * p[bin] + 1e-30) - 20.0 * std::log10(static_cast<double>(kFft));
    };
    check(playing - line(82) >= 24.0, "120 Hz in the pause under the playing, dB", playing - line(82), 24.0);
    check(playing - line(164) >= 24.0, "240 Hz in the pause under the playing, dB", playing - line(164), 24.0);
}

// A dying note fades with no step down (no gate at its default), and silence
// after it is silence.
void the_tail_is_not_chopped() {
    constexpr std::uint32_t kWin = 4800;
    std::vector<float> x(48 * kWin, 0.0f);
    for (std::size_t n = 0; n < 40 * kWin; ++n)
        x[n] = static_cast<float>(0.2 * std::exp(-static_cast<double>(n) / (0.5 * kFs)) *
                                  std::sin(dsp::kTwoPi * 110.0 * n / kFs));
    const std::vector<float> y = play(2, HeadQuality::Eco, 0.5, x);
    double worst = 0.0;
    for (std::uint32_t w = 2; w < 40; ++w)
        worst = std::max(worst, rms_db(y, (w - 1) * kWin, w * kWin) - rms_db(y, w * kWin, (w + 1) * kWin));
    check(worst <= 6.0, "a note fading 1.7 dB per 0.1 s: worst fall out, dB", worst, 6.0);
    const double quiet = rms_db(y, 46 * kWin, 48 * kWin);
    check(quiet <= -100.0, "0.6 s after it, dBFS", quiet, -100.0);
}

}  // namespace

int main() {
    aliasing();
    follows_the_playing();
    thick_not_fizzy();
    the_tail_is_not_chopped();
    mains_hum_stays_down();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
