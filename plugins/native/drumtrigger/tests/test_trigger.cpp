// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS Drum Trigger's bars (plan dsp.drum_trigger section 7): the sample lands
// on the hit, anchor on anchor; strokes are found and a tail is not; leakage
// and the key's veto; the toms; mix 0 is the delayed input; the block size and the
// start point change nothing.
#include <chrono>

#include "support.h"

using namespace dttest;

namespace {

// The lag, in seconds, of `y` behind `x` delayed by `late`, over one hit.
double lag_of(const Signal& y, const Signal& x, std::size_t at, std::size_t late, double fs) {
    const int range = static_cast<int>(0.002 * fs);
    const auto window = static_cast<std::size_t>(0.02 * fs);
    std::vector<double> c(static_cast<std::size_t>(2 * range + 1), 0.0);
    int best = 0;
    for (int lag = -range; lag <= range; ++lag) {
        double sum = 0.0;
        const std::size_t from = at + late + static_cast<std::size_t>(range + lag) - static_cast<std::size_t>(range);
        for (std::size_t i = 0; i < window; ++i) sum += static_cast<double>(y[from + i]) * x[at + i];
        c[static_cast<std::size_t>(lag + range)] = sum;
        if (sum > c[static_cast<std::size_t>(best)]) best = lag + range;
    }
    double peak = static_cast<double>(best - range);
    if (best > 0 && best < 2 * range) {
        const double l = c[static_cast<std::size_t>(best - 1)], m = c[static_cast<std::size_t>(best)],
                     r = c[static_cast<std::size_t>(best + 1)];
        if (l - 2.0 * m + r < 0.0) peak += 0.5 * (l - r) / (l - 2.0 * m + r);
    }
    return peak / fs;
}

void lands_on_the_hit(const std::string& kit) {
    for (double fs : {44100.0, 48000.0, 96000.0}) {
        auto p = make(fs, 64, kit, {{dt::kReject, 0.0f}, {dt::kDynamics, 0.0f}});
        CHECK(p->latency() == dt::aligned_latency(fs));
        Signal x(static_cast<std::size_t>(2.0 * fs), 0.0f);
        const Signal hit = kick(fs);
        const std::size_t first = static_cast<std::size_t>(0.1 * fs), gap = static_cast<std::size_t>(0.5 * fs);
        for (int k = 0; k < 3; ++k) add(x, hit, first + static_cast<std::size_t>(k) * gap);
        const Result r = render(*p, x);
        CHECK(r.triggered == 3);
        for (int k = 0; k < 3; ++k) {
            const double lag = lag_of(r.out, x, first + static_cast<std::size_t>(k) * gap, p->latency(), fs);
            std::printf("lag at %.0f Hz, hit %d: %.4f ms\n", fs, k, lag * 1e3);
            CHECK(std::fabs(lag) <= 0.1e-3);
        }
    }
}

void strokes_and_tails(const std::string& kit) {
    const double fs = 48000.0;
    Signal x(static_cast<std::size_t>(6.0 * fs), 0.0f);
    for (int k = 0; k < 100; ++k) add(x, kick(fs, 0.054), 4800 + static_cast<std::size_t>(k) * 2640);
    auto p = make(fs, 64, kit, {{dt::kReject, 0.0f}});
    const Result r = render(*p, x);
    std::printf("55 ms strokes: %d of 100\n", r.triggered);
    CHECK(r.triggered >= 99 && r.triggered <= 101);

    Signal tail(static_cast<std::size_t>(1.0 * fs), 0.0f);
    add(tail, kick(fs, 0.4, 0.15), 4800);
    auto q = make(fs, 64, kit, {{dt::kReject, 0.0f}});
    CHECK(render(*q, tail).triggered == 1);
}

void leakage_and_veto(const std::string& kit) {
    const double fs = 48000.0;
    const std::size_t n = static_cast<std::size_t>(26.0 * fs);
    Signal track(n, 0.0f);
    for (int k = 0; k < 100; ++k) {
        const std::size_t at = 4800 + static_cast<std::size_t>(k) * 12000;
        add(track, kick(fs), at);
        add(track, snare(fs, 0.1f, static_cast<std::uint32_t>(k + 1)), at + 6000);  // 12 dB under
    }
    auto p = make(fs, 64, kit, {{dt::kThreshold, -36.0f}});
    const Result r = render(*p, track);
    std::printf("kick with snare 12 dB down: %d triggered, %d refused\n", r.triggered, r.leaked);
    CHECK(r.triggered >= 99 && r.triggered <= 101);

    Signal loud(n, 0.0f), snare_key(n, 0.0f);
    for (int k = 0; k < 100; ++k) {
        const std::size_t at = 4800 + static_cast<std::size_t>(k) * 12000;
        const Signal bleed = snare(fs, 0.28f, static_cast<std::uint32_t>(k + 1));  // 3 dB under
        add(loud, kick(fs), at);
        add(loud, bleed, at + 6000);
        add(snare_key, bleed, at + 6000, 3.0f);
    }
    auto off = make(fs, 64, kit, {{dt::kReject, 0.0f}, {dt::kThreshold, -36.0f}});
    const int without = render(*off, loud, &snare_key).triggered;
    auto veto = make(fs, 64, kit, {{dt::kReject, 0.0f}, {dt::kThreshold, -36.0f}, {dt::kKeyMode, 1.0f}});
    const int with = render(*veto, loud, &snare_key).triggered;
    std::printf("veto: %d without, %d with\n", without, with);
    CHECK(without >= 199);
    CHECK(with >= 99 && with <= 101);
}

// Each tom of one kit plays its own sample, once a stroke whatever its ring,
// on the hit; a kit without that tom leaves the track alone.
void toms() {
    const double fs = 48000.0;
    const struct {
        dk::Drum drum;
        double hz;
    } all[] = {{dk::Drum::HighTom, 180.0}, {dk::Drum::MidTom, 130.0}, {dk::Drum::FloorTom, 85.0}};
    std::vector<dk::Sample> samples;
    for (const auto& t : all) samples.push_back(sample_of(tom(fs, t.hz), t.drum));
    const std::string kit = kit_file("toms", samples);
    for (const auto& t : all) {
        Signal x(static_cast<std::size_t>(4.0 * fs), 0.0f);
        const Signal hit = tom(fs, t.hz);
        for (std::size_t k = 0; k < 6; ++k) add(x, hit, 4800 + k * 28800);
        const Setting drum = {dt::kDrum, static_cast<float>(dk::drum_index(t.drum))};
        auto p = make(fs, 64, kit, {drum, {dt::kDynamics, 0.0f}});
        const Result r = render(*p, x);
        const double lag = lag_of(r.out, x, 4800, p->latency(), fs);
        std::printf("%s: %d of 6, lag %.4f ms\n", dk::drum_name(t.drum), r.triggered, lag * 1e3);
        CHECK(r.triggered == 6);
        CHECK(std::fabs(lag) <= 0.1e-3);
    }
    Signal x(48000, 0.0f);
    add(x, tom(fs, 85.0), 4800);
    const std::string no_floor = kit_file("no_floor", {samples[0], samples[1]});
    auto p = make(fs, 64, no_floor, {{dt::kDrum, static_cast<float>(dk::drum_index(dk::Drum::FloorTom))}});
    const Result r = render(*p, x);
    const std::size_t late = p->latency();
    for (std::size_t i = 0; i < x.size(); ++i) CHECK(r.out[i] == (i < late ? 0.0f : x[i - late]));
}

void mix_zero_is_the_input(const std::string& kit) {
    const double fs = 48000.0;
    Signal x(48000, 0.0f);
    add(x, kick(fs), 4800);
    auto p = make(fs, 64, kit, {{dt::kMix, 0.0f}});
    const Result r = render(*p, x);
    const std::size_t late = p->latency();
    for (std::size_t i = 0; i < x.size(); ++i) CHECK(r.out[i] == (i < late ? 0.0f : x[i - late]));
}

// Hit k of a part with hits of different strengths, so the take depends on
// the hit and not on how many came before.
void part(Signal& x, int from_hit, std::size_t skip) {
    for (int k = from_hit; k < 12; ++k) {
        add(x, kick(48000.0), 2400 + static_cast<std::size_t>(k) * 7000 - skip,
            1.0f - 0.07f * static_cast<float>(k % 5));
    }
}

void block_and_start_change_nothing() {
    const double fs = 48000.0;
    std::vector<dk::Sample> takes;
    for (std::uint32_t t = 0; t < 3; ++t) {
        takes.push_back(sample_of(kick(fs, 0.2, 0.03 + 0.01 * t)));
        takes.back().round_robin = t;
    }
    const std::string kit = kit_file("takes", takes);
    Signal x(96000, 0.0f);
    part(x, 0, 0);
    auto ref = make(fs, 1024, kit, {});
    const Signal want = render(*ref, x, nullptr, 1024).out;
    for (std::uint32_t block : {1u, 64u, 128u}) {
        auto p = make(fs, 1024, kit, {});
        CHECK(render(*p, x, nullptr, block).out == want);
    }
    const std::size_t skip = 2400 + 7000 - 100;  // just before the second hit
    Signal cut(x.size() - skip, 0.0f);
    part(cut, 1, skip);
    auto p = make(fs, 1024, kit, {});
    const Signal got = render(*p, cut, nullptr, 128).out;
    // From the fourth hit on the two agree.
    for (std::size_t i = 2400 + 3 * 7000; i < x.size(); ++i) CHECK(std::fabs(got[i - skip] - want[i]) < 1e-3f);
}

// Printed, not asserted: a wall-clock figure is not a pass or a fail here.
void cpu_figure(const std::string& kit) {
    const double fs = 48000.0;
    Signal x(static_cast<std::size_t>(5.0 * fs), 0.0f);
    for (std::size_t at = 0; at < x.size(); at += 4000) add(x, kick(fs), at);
    auto p = make(fs, 128, kit, {});
    const auto t0 = std::chrono::steady_clock::now();
    render(*p, x, nullptr, 128);
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
    std::printf("mean time per 128-frame block: %.2f us\n", us / (static_cast<double>(x.size()) / 128.0));
}

}  // namespace

int main() {
    const std::string kit = kit_file("kick", {sample_of(kick(48000.0))});
    lands_on_the_hit(kit);
    strokes_and_tails(kit);
    leakage_and_veto(kit);
    toms();
    mix_zero_is_the_input(kit);
    block_and_start_change_nothing();
    cpu_figure(kit);
    std::printf("native_drumtrigger: ok\n");
    return 0;
}
