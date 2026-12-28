// SPDX-License-Identifier: GPL-3.0-or-later
//
// What AS Exciter does to a sound (ADR-0411 section 5).
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <utility>
#include <vector>

#include "sonora/measure/measure.h"
#include "sonora/native/exciter.h"

namespace {
thread_local bool t_counting = false;
std::atomic<long> g_allocations{0};
}  // namespace

void* operator new(std::size_t n) {
    if (t_counting) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace sonora;
using measure::Chans;

constexpr double kFs = 48000.0;
constexpr std::size_t kSettle = 24000;  // half a second in: filters at rest

int failed = 0;

void expect(bool ok, const char* what, double got = 0.0) {
    if (ok) return;
    std::fprintf(stderr, "FAIL %s (got %g)\n", what, got);
    ++failed;
}

using Settings = std::vector<std::pair<const char*, float>>;

std::unique_ptr<native::Processor> make(const Settings& s, double fs = kFs) {
    auto p = native::make_exciter();
    for (const auto& [id, v] : s) measure::set(*p, id, v);
    expect(p->prepare(fs, 512, 2), "prepare");
    return p;
}

Chans run(const Settings& s, const Chans& in, std::uint32_t block = 128, bool offline = false) {
    auto p = make(s);
    measure::RenderOptions opt;
    opt.block = block;
    opt.transport.offline = offline;
    return measure::render(*p, in, {}, opt);
}

double worst_difference(const Chans& a, const Chans& b, std::size_t delay_b = 0) {
    double worst = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = delay_b; i < a[c].size(); ++i)
            worst = std::fmax(worst, std::fabs(static_cast<double>(a[c][i]) - b[c][i - delay_b]));
    return worst;
}

// The level of one frequency in y, dB re full scale, over half a second.
double level_db(const Chans& y, double hz) {
    const auto [db, deg] = measure::response_db_deg(
        std::vector<float>(y[0].begin() + kSettle, y[0].begin() + 2 * kSettle), hz, kFs);
    (void)deg;
    return db - 20.0 * std::log10(static_cast<double>(kSettle) / 2.0);
}

void mix_zero_is_the_input() {
    const Chans in = measure::noise(kFs, -6.0, 0.5, 7);
    for (float q : {3.0f, 1.0f}) {
        const Settings s = {{"high_mix", 0.0f}, {"low_mix", 0.0f}, {"quality", q}};
        const std::uint32_t latency = make(s)->latency();
        expect(worst_difference(run(s, in), in, latency) == 0.0, "mix 0 is the input, delayed by the latency");
    }
}

void silence_stays_silent() {
    const Chans out = run({{"high_mix", 100.0f}, {"low_mix", 100.0f}, {"high_drive", 100.0f}},
                          measure::silence(kFs, 0.5));
    expect(measure::peak(out[0]) == 0.0, "silence in, silence out", measure::peak(out[0]));
}

void each_side_adds_its_harmonics() {
    const Settings high = {{"listen", 1.0f}, {"high_tune", 2000.0f}, {"high_drive", 80.0f},
                           {"high_mix", 100.0f}, {"quality", 1.0f}};
    const Chans y = run(high, measure::sine(kFs, 3000.0, -12.0, 1.0));
    const double fund = level_db(y, 3000.0);
    expect(level_db(y, 6000.0) - fund > -30.0, "high side: second harmonic", level_db(y, 6000.0) - fund);
    expect(level_db(y, 9000.0) - fund > -30.0, "high side: third harmonic", level_db(y, 9000.0) - fund);
    const Chans below = run(high, measure::sine(kFs, 200.0, -12.0, 1.0));
    expect(measure::to_db(measure::peak(below[0], kSettle)) < -40.0, "high side leaves 200 Hz alone",
           measure::to_db(measure::peak(below[0], kSettle)));

    const Settings low = {{"listen", 1.0f}, {"high_mix", 0.0f}, {"low_tune", 100.0f},
                          {"low_drive", 80.0f}, {"low_mix", 100.0f}, {"quality", 1.0f}};
    const Chans z = run(low, measure::sine(kFs, 70.0, -12.0, 1.0));
    expect(level_db(z, 140.0) - level_db(z, 70.0) > -30.0, "low side: second harmonic",
           level_db(z, 140.0) - level_db(z, 70.0));
    const Chans above = run(low, measure::sine(kFs, 3000.0, -12.0, 1.0));
    expect(measure::to_db(measure::peak(above[0], kSettle)) < -40.0, "low side leaves 3 kHz alone",
           measure::to_db(measure::peak(above[0], kSettle)));
}

// A small signal, no drive: a parallel high-pass that lifts above Tune and
// does not notch at it (exciter_core.cpp, the second filter's place).
void no_hole_at_tune() {
    const Settings s = {{"high_tune", 1000.0f}, {"high_drive", 0.0f}, {"high_mix", 100.0f}, {"quality", 1.0f}};
    const double at = level_db(run(s, measure::sine(kFs, 1000.0, -60.0, 1.0)), 1000.0) + 60.0;
    const double over = level_db(run(s, measure::sine(kFs, 4000.0, -60.0, 1.0)), 4000.0) + 60.0;
    expect(at > -1.0 && at < 1.0, "level at Tune, dB", at);
    expect(over > 4.0 && over < 7.0, "lift two octaves above Tune, dB", over);
}

void aliasing() {
    const double f0 = 5101.0;
    const Chans in = measure::sine(kFs, f0, -6.0, 1.5);
    const struct {
        const char* name;
        float quality;
        double bar_dbc;
    } rows[] = {{"eco (2x)", 0.0f, -35.0}, {"standard (4x)", 1.0f, -60.0},
                {"high (8x)", 2.0f, -70.0}, {"off", 3.0f, 0.0}};
    for (const auto& r : rows) {
        const Chans y = run({{"listen", 1.0f}, {"high_tune", 2000.0f}, {"high_drive", 100.0f},
                             {"high_mix", 100.0f}, {"quality", r.quality}}, in);
        const double a = measure::alias_dbc(y[0], static_cast<std::size_t>(0.6 * kFs), kFs, f0);
        std::printf("aliasing of the added signal, %s: %.1f dBc\n", r.name, a);
        expect(a < r.bar_dbc, r.name, a);
    }
}

void listen_never_prints_in_a_bounce() {
    const Chans in = measure::noise(kFs, -12.0, 0.5, 11);
    const Settings off = {{"high_mix", 60.0f}, {"low_mix", 60.0f}, {"quality", 1.0f}};
    Settings added = off;
    added.push_back({"listen", 1.0f});
    expect(worst_difference(run(added, in, 128, true), run(off, in, 128, true)) == 0.0,
           "a bounce ignores Listen");
    // Live, Listen is exactly what was added: the whole output less the input.
    const std::uint32_t latency = make(off)->latency();
    const Chans whole = run(off, in);
    Chans only = run(added, in);
    for (std::size_t c = 0; c < only.size(); ++c)
        for (std::size_t i = latency; i < only[c].size(); ++i) only[c][i] += in[c][i - latency];
    expect(worst_difference(only, whole) < 1e-6, "Listen plays what is added", worst_difference(only, whole));
}

// The added signal's gain at `hz` on a quiet tone, dB.
double added_gain_db(Settings s, double hz, double dbfs) {
    s.push_back({"listen", 1.0f});
    s.push_back({"quality", 2.0f});
    return level_db(run(s, measure::sine(kFs, hz, dbfs, 1.0)), hz) - dbfs;
}

// The default quality runs at the session rate. What it adds must not lose its
// top there: the curve's anti-aliasing alone is 3 dB down at 12 kHz at 48 kHz.
void default_quality_keeps_the_top() {
    for (const auto& [hz, bar] : {std::pair{4000.0, 0.1}, {8000.0, 0.2}, {12000.0, 0.3}, {16000.0, 0.6}}) {
        const Settings s = {{"listen", 1.0f}, {"high_tune", 600.0f}, {"high_drive", 0.0f}, {"high_mix", 100.0f}};
        const double got = level_db(run(s, measure::sine(kFs, hz, -40.0, 1.0)), hz) + 40.0;
        std::printf("added signal at the default quality, %.0f Hz: %+.2f dB\n", hz, got);
        expect(std::fabs(got) < bar, "default quality: level of the added top, dB", got);
    }
}

// Output is flat gain in dB over the whole signal.
void output_is_decibels() {
    const Chans in = measure::noise(kFs, -18.0, 0.25, 5);
    for (float db : {-12.0f, 6.0f, 12.0f}) {
        Chans want = in;
        const float g = static_cast<float>(std::pow(10.0, db / 20.0));
        for (auto& c : want)
            for (float& v : c) v *= g;
        const Chans got = run({{"high_mix", 0.0f}, {"low_mix", 0.0f}, {"output", db}}, in);
        expect(worst_difference(got, want) < 1e-6, "output dB", db);
    }
}

// With no drive and well above Tune, Mix is the added level: 100 % is as loud
// as the input. Drive raises quiet material by half its 24 dB range.
void mix_and_drive_are_percentages() {
    for (float mix : {100.0f, 50.0f, 25.0f}) {
        const double got = added_gain_db({{"high_tune", 600.0f}, {"high_drive", 0.0f}, {"high_mix", mix}},
                                         4000.0, -40.0);
        expect(std::fabs(got - 20.0 * std::log10(mix * 0.01)) < 0.1, "high mix percent", got);
    }
    for (float drive : {50.0f, 100.0f}) {
        const double got = added_gain_db({{"high_tune", 600.0f}, {"high_drive", drive}, {"high_mix", 100.0f}},
                                         4000.0, -60.0);
        expect(std::fabs(got - 0.12 * drive) < 0.15, "high drive percent", got);
    }
    for (float mix : {100.0f, 50.0f}) {
        // At Tune the low side is 3.04 dB down (its three filters).
        const double got = added_gain_db({{"high_mix", 0.0f}, {"low_tune", 100.0f}, {"low_drive", 0.0f},
                                          {"low_mix", mix}}, 100.0, -40.0);
        expect(std::fabs(got - (20.0 * std::log10(mix * 0.01) - 3.04)) < 0.2, "low mix percent", got);
    }
    const double driven = added_gain_db({{"high_mix", 0.0f}, {"low_tune", 100.0f}, {"low_drive", 100.0f},
                                         {"low_mix", 100.0f}}, 100.0, -60.0);
    expect(std::fabs(driven - (12.0 - 3.04)) < 0.2, "low drive percent", driven);
}

// Tune is each side's -3 dB corner.
void tune_is_the_corner() {
    for (float hz : {600.0f, 1000.0f, 5000.0f}) {
        const double got = added_gain_db({{"high_tune", hz}, {"high_drive", 0.0f}, {"high_mix", 100.0f}}, hz, -40.0);
        expect(std::fabs(got + 3.03) < 0.2, "high tune is the corner", got);
    }
    for (float hz : {50.0f, 100.0f, 200.0f}) {
        const double got = added_gain_db({{"high_mix", 0.0f}, {"low_tune", hz}, {"low_drive", 0.0f},
                                          {"low_mix", 100.0f}}, hz, -40.0);
        expect(std::fabs(got + 3.04) < 0.2, "low tune is the corner", got);
    }
}

void block_size_does_not_matter() {
    const Chans in = measure::noise(kFs, -12.0, 0.5, 3);
    const Settings s = {{"high_mix", 80.0f}, {"low_mix", 80.0f}, {"quality", 1.0f}};
    expect(worst_difference(run(s, in, 512), run(s, in, 37)) < 1e-6, "block size");
}

void process_does_not_allocate() {
    auto p = make({{"low_mix", 50.0f}, {"quality", 2.0f}});
    std::vector<float> l(512, 0.25f), r(512, -0.25f);
    float* io[] = {l.data(), r.data()};
    const native::AudioBuffers buffers{io, io, nullptr, 2, 0, 512};
    const native::ParamEvent events[] = {{0, native::exciter::kHighTune, 900.0f},
                                         {64, native::exciter::kHighDrive, 90.0f},
                                         {128, native::exciter::kListen, 1.0f}};
    t_counting = true;
    p->process(buffers, events, 3, native::Transport{});
    t_counting = false;
    expect(g_allocations.load() == 0, "heap calls in process()", static_cast<double>(g_allocations.load()));
}

}  // namespace

int main() {
    mix_zero_is_the_input();
    silence_stays_silent();
    each_side_adds_its_harmonics();
    no_hole_at_tune();
    output_is_decibels();
    mix_and_drive_are_percentages();
    tune_is_the_corner();
    default_quality_keeps_the_top();
    aliasing();
    listen_never_prints_in_a_bounce();
    block_size_does_not_matter();
    process_does_not_allocate();
    if (failed != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failed);
        return 1;
    }
    std::printf("AS Exciter: all checks passed\n");
    return 0;
}
