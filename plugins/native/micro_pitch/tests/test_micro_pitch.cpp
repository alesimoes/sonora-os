// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Micro Pitch's behaviour (ADR-0407): the two shifts, the delays, the mono
// sum, the voice low cut, the splices and no heap call in process().
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>

#include "sonora/measure/measure.h"
#include "sonora/native/micro_pitch.h"

namespace {
std::atomic<long> g_allocs{0};
}
void* operator new(std::size_t n) {
    ++g_allocs;
    void* p = std::malloc(n ? n : 1);
    if (p == nullptr) throw std::bad_alloc();
    return p;
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

using namespace sonora;
using measure::Chans;
using measure::Config;

namespace {

int failed = 0;

void expect(bool ok, const char* what, double measured) {
    std::printf("%s %s: %g\n", ok ? "ok  " : "FAIL", what, measured);
    if (!ok) ++failed;
}

Chans run(const Config& c, const Chans& x, double fs = 48000.0) {
    auto p = native::make_micro_pitch();
    measure::apply(*p, c);
    p->prepare(fs, 128, static_cast<std::uint32_t>(x.size()));
    return measure::render(*p, x);
}

// The frequency near `around` with the largest Hann-windowed DFT magnitude.
double peak_hz(const std::vector<float>& y, double fs, double around) {
    const std::size_t from = static_cast<std::size_t>(0.5 * fs), n = y.size() - from;
    double best = 0.0, at = 0.0;
    for (double f = around - 25.0; f <= around + 25.0; f += 0.2) {
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            const double w = 0.5 - 0.5 * std::cos(6.283185307179586 * i / n);
            const double a = 6.283185307179586 * f * i / fs;
            re += w * y[from + i] * std::cos(a);
            im += w * y[from + i] * std::sin(a);
        }
        const double m = re * re + im * im;
        if (m > best) {
            best = m;
            at = f;
        }
    }
    return at;
}

const Config kWetPair = {{"mix", 100.0f}, {"mono_safety", 0.0f}, {"width", 100.0f}, {"low_cut_on", 0.0f}};

Config with(Config c, const Config& more) {
    c.insert(c.end(), more.begin(), more.end());
    return c;
}

// Left is the copy shifted up, right the copy shifted down.
void shifts() {
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 1000.0, -12.0, 2.5);
    const Chans y = run(with(kWetPair, {{"detune_a", 20.0f}, {"detune_b", 30.0f}}), x);
    const double up = peak_hz(y[0], fs, 1000.0), down = peak_hz(y[1], fs, 1000.0);
    expect(std::fabs(up - 1000.0 * std::exp2(20.0 / 1200.0)) < 1.0, "1 kHz up 20 ct, Hz", up);
    expect(std::fabs(down - 1000.0 * std::exp2(-30.0 / 1200.0)) < 1.0, "1 kHz down 30 ct, Hz", down);
}

// Matched splices leave no hole in a periodic signal: the level of every
// 20 ms of the wet stays near the input's.
void splices() {
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 220.0, -12.0, 3.0);
    const Chans y = run(with(kWetPair, {{"detune_a", 50.0f}, {"detune_b", 50.0f}}), x);
    const std::size_t win = static_cast<std::size_t>(0.020 * fs);
    double worst = 0.0;
    for (std::size_t a = static_cast<std::size_t>(0.2 * fs); a + win <= y[0].size(); a += win) {
        for (const auto& ch : y) {
            worst = std::max(worst, std::fabs(measure::to_db(measure::rms(ch, a, a + win) / measure::rms(x[0], a, a + win))));
        }
    }
    expect(worst < 1.5, "220 Hz, 50 ct: largest level change in 20 ms, dB", worst);
}

// Detune 0: each knob is the delay, to the sample, at every rate. The dry is
// direct (latency 0).
void delays() {
    for (double fs : measure::kRates) {
        for (float mode : {0.0f, 1.0f}) {
            Chans x = measure::silence(fs, 0.2);
            x[0][100] = x[1][100] = 1.0f;
            const Config c = with(kWetPair, {{"mode", mode}, {"detune_a", 0.0f}, {"detune_b", 0.0f},
                                             {"delay_a", 20.0f}, {"delay_b", 40.0f}});
            const Chans y = run(c, x, fs);
            for (int ch = 0; ch < 2; ++ch) {
                std::size_t pk = 0;
                for (std::size_t i = 0; i < y[ch].size(); ++i) {
                    if (std::fabs(y[ch][i]) > std::fabs(y[ch][pk])) pk = i;
                }
                const double want = (ch == 0 ? 0.020 : 0.040) * fs;
                expect(std::fabs(static_cast<double>(pk) - 100.0 - want) <= 1.0, "delay error, samples",
                       static_cast<double>(pk) - 100.0 - want);
            }
            const Chans d = run({}, x, fs);
            expect(d[0][100] == 1.0f && d[1][100] == 1.0f, "dry impulse not delayed", d[0][100]);
        }
    }
    expect(native::make_micro_pitch()->latency() == 0, "latency, samples", 0);
}

// Mono safety 100 %: the mono sum is the dry signal. At 0 % it is not.
void mono_sum() {
    const double fs = 48000.0;
    const Chans x = measure::noise(fs, -12.0, 2.0, 7u);
    for (float mode : {0.0f, 1.0f}) {
        for (float safe : {100.0f, 0.0f}) {
            const Chans y = run({{"mode", mode}, {"mono_safety", safe}, {"mix", 50.0f}, {"detune_a", 20.0f}}, x);
            double error = 0.0, wet = 0.0;
            for (std::size_t i = 0; i < y[0].size(); ++i) {
                const double dry = 0.5 * (static_cast<double>(x[0][i]) + x[1][i]);
                const double out = 0.5 * (static_cast<double>(y[0][i]) + y[1][i]);
                error = std::max(error, std::fabs(out - dry));
                wet = std::max(wet, static_cast<double>(std::fabs(y[0][i] - x[0][i])));
            }
            expect(wet > 0.01, "the voices are heard, peak", wet);
            if (safe == 100.0f) expect(error < 1e-6, "mono safety 100 %: mono sum - dry, peak", error);
            else expect(error > 0.01, "mono safety 0 %: mono sum - dry, peak", error);
        }
    }
}

// The low cut takes a bass note out of the copies and leaves the dry alone.
void low_cut() {
    const double fs = 48000.0;
    const Chans x = measure::sine(fs, 100.0, -12.0, 1.0);
    const auto from = x[0].size() / 2;
    const Chans off = run(kWetPair, x);
    const Chans on = run(with(kWetPair, {{"low_cut_on", 1.0f}, {"low_cut", 300.0f}}), x);
    const double cut = measure::to_db(measure::rms(off[0], from) / measure::rms(on[0], from));
    expect(cut > 15.0, "100 Hz in the voices with the 300 Hz cut, dB down", cut);
}

void no_heap_and_finite() {
    auto p = native::make_micro_pitch();
    measure::apply(*p, {{"detune_a", 50.0f}, {"detune_b", 50.0f}});
    p->prepare(96000.0, 128, 2);
    std::vector<float> l(128, 0.1f), r(128, -0.2f);
    l[3] = std::nanf("");
    const float* in[2] = {l.data(), r.data()};
    float* out[2] = {l.data(), r.data()};  // in place
    const native::AudioBuffers io{in, out, nullptr, 2, 0, 128};
    const long before = g_allocs.load();
    bool finite = true;
    for (int b = 0; b < 2000; ++b) {
        // In place: the input is written again, or the output would recirculate and grow.
        if (b != 0) {
            std::fill(l.begin(), l.end(), 0.1f);
            std::fill(r.begin(), r.end(), -0.2f);
        }
        p->process(io, nullptr, 0, native::Transport{});
        for (float v : l) finite = finite && std::isfinite(v);
    }
    const long calls = g_allocs.load() - before;
    expect(calls == 0, "heap calls in process()", static_cast<double>(calls));
    expect(finite, "output finite", finite ? 1 : 0);
}

}  // namespace

int main() {
    shifts();
    splices();
    delays();
    mono_sum();
    low_cut();
    no_heap_and_finite();
    return failed == 0 ? 0 : 1;
}
