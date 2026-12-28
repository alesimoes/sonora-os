// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0272's control-thread reader: the spectrum of a known sine lands in
// the right bin at the right level, a watch sets the plugin's wanted flag
// and an unwatch clears it, the ballistics fall at their rate, and the gain
// reduction history keeps the newest kGrHistoryPoints in order.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <new>
#include <set>
#include <vector>

#include "sonora/api/telemetry_throttle.h"
#include "sonora/curve_repeat.h"
#include "sonora/plugin_graphs.h"

using namespace sonora;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

constexpr double kRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;

struct Block {
    Block() {
        mem = static_cast<plugin::TelemetryBlock*>(::operator new(sizeof(plugin::TelemetryBlock),
                                                                  std::align_val_t(plugin::kCacheLine)));
        new (mem) plugin::TelemetryBlock{};
    }
    ~Block() { ::operator delete(mem, std::align_val_t(plugin::kCacheLine)); }
    plugin::TelemetryBlock* mem;
};

uint32_t nearest_bin(double hz) {
    const double t = std::log(hz / api::kSpectrumMinHz) / std::log(api::kSpectrumMaxHz / api::kSpectrumMinHz);
    return static_cast<uint32_t>(std::lround(t * (api::kSpectrumBins - 1)));
}

void feed_sine(plugin::SpectrumRing& ring, double hz, double amp, uint32_t frames, uint32_t& phase) {
    std::vector<float> x(frames);
    for (uint32_t i = 0; i < frames; ++i) x[i] = float(amp * std::sin(2.0 * kPi * hz * double(phase + i) / kRate));
    phase += frames;
    const float* ch[1] = {x.data()};
    ring.push(ch, 1, frames);
}

void sine_level() {
    SpectrumAnalyzer a;
    std::vector<float> w(plugin::kSpectrumRingSamples);
    for (uint32_t i = 0; i < w.size(); ++i) w[i] = float(0.5 * std::sin(2.0 * kPi * 1000.0 * i / kRate));
    float bins[api::kSpectrumBins];
    a.analyse(w.data(), kRate, bins);
    const uint32_t k = nearest_bin(1000.0);
    float peak = -200.0f;
    uint32_t at = 0;
    for (uint32_t j = 0; j < api::kSpectrumBins; ++j) {
        if (bins[j] > peak) {
            peak = bins[j];
            at = j;
        }
    }
    // A sine of amplitude 0.5 is -6.02 dB full scale; the band containing
    // it reads that within half a dB.
    CHECK(std::abs(int(at) - int(k)) <= 1);
    CHECK(std::fabs(peak - (-6.02f)) < 0.5f);
    CHECK(bins[nearest_bin(100.0)] < -60.0f && bins[nearest_bin(10000.0)] < -60.0f);
    // Silence is the floor, never -inf.
    std::vector<float> zero(plugin::kSpectrumRingSamples, 0.0f);
    a.analyse(zero.data(), kRate, bins);
    for (float b : bins) CHECK(b == kSpectrumFloorDb);
}

void watch_and_ballistics() {
    Block b;
    PluginGraphs g;
    api::PluginTelemetry f;
    f.insert = 5;
    g.fill(5, b.mem, false, kRate, 0, f);
    CHECK(b.mem->spectrum_wanted.load() == 0 && f.spectrum_pre.empty());
    g.watch(5, true);
    CHECK(g.watched(5));
    g.fill(5, b.mem, false, kRate, 0, f);
    CHECK(b.mem->spectrum_wanted.load() == 1);
    CHECK(f.spectrum_post.empty());  // no full window yet
    uint32_t phase = 0;
    feed_sine(b.mem->spectrum_post, 1000.0, 1.0, plugin::kSpectrumRingSamples, phase);
    g.fill(5, b.mem, false, kRate, 1'000'000, f);
    CHECK(f.spectrum_post.size() == api::kSpectrumBins && f.spectrum_pre.empty());
    const uint32_t k = nearest_bin(1000.0);
    CHECK(std::fabs(f.spectrum_post[k]) < 0.5f);
    // The sine stops: the bin falls at kSpectrumFallDbPerS, not at once.
    std::vector<float> zero(plugin::kSpectrumRingSamples, 0.0f);
    const float* ch[1] = {zero.data()};
    b.mem->spectrum_post.push(ch, 1, plugin::kSpectrumRingSamples);
    g.fill(5, b.mem, false, kRate, 1'000'000 + 100'000'000, f);  // 0.1 s later
    CHECK(std::fabs(f.spectrum_post[k] - (-0.1f * kSpectrumFallDbPerS)) < 0.6f);
    // The progress key moves with the ring while watched, not otherwise.
    const uint32_t p1 = PluginGraphs::progress(3, b.mem, true);
    b.mem->spectrum_post.push(ch, 1, 16);
    CHECK(PluginGraphs::progress(3, b.mem, true) != p1);
    CHECK(PluginGraphs::progress(3, b.mem, false) == 3);
    // Unwatched: the plugin is told to stop, the spectrum goes.
    g.watch(5, false);
    api::PluginTelemetry h;
    g.fill(5, b.mem, false, kRate, 2'000'000'000, h);
    CHECK(b.mem->spectrum_wanted.load() == 0 && h.spectrum_post.empty());
    // A new session forgets the watch.
    g.watch(5, true);
    g.clear();
    CHECK(!g.watched(5));
}

void history() {
    GrHistory h;
    std::vector<float> out;
    h.copy(out);
    CHECK(out.empty());
    for (int i = 0; i < 150; ++i) h.push(float(i));
    h.copy(out);
    CHECK(out.size() == api::kGrHistoryPoints && out.front() == 30.0f && out.back() == 149.0f);
    h.push(std::nanf(""));
    h.copy(out);
    CHECK(out.back() == 0.0f);

    PluginGraphs g;
    api::PluginTelemetry f;
    f.meters = {3.0f};
    f.meter_mask = 1;
    g.fill(9, nullptr, true, kRate, 0, f);
    g.fill(9, nullptr, true, kRate, 1, f);
    CHECK(f.gr_history.size() == 2 && f.gr_history[1] == 3.0f);
    api::PluginTelemetry level;  // meter 0 is not a gain reduction: no history
    level.meters = {-12.0f};
    level.meter_mask = 1;
    g.fill(10, nullptr, false, kRate, 0, level);
    CHECK(level.gr_history.empty());
    g.forget_except(std::set<uint64_t>{});
    api::PluginTelemetry again = f;
    again.gr_history.clear();
    g.fill(9, nullptr, true, kRate, 2, again);
    CHECK(again.gr_history.size() == 1);
}

// A curve that does not change still reaches a client before the second after
// which it takes the plug-in for stopped, and no more often than it must.
void unchanged_curve_repeats() {
    constexpr uint64_t kStale = 1'000'000'000ull;  // ui/qt insert_controller.h, kTelemetryStaleNs
    api::TelemetryThrottle throttle;
    CurveRepeat repeat;
    uint64_t last = 0, longest = 0;
    int sent = 0;
    for (uint64_t now = 1; now < 10 * kStale; now += 20'000'000ull) {
        if (repeat.due(7, now)) throttle.forget(7);
        if (!throttle.admit(7, 1, now)) continue;
        if (sent++ > 0) longest = std::max(longest, now - last);
        last = now;
    }
    CHECK(sent >= 20 && sent <= 26);
    CHECK(longest < kStale / 2);
}

}  // namespace

int main() {
    sine_level();
    watch_and_ballistics();
    history();
    unchanged_curve_repeats();
    if (failures == 0) std::printf("plugin_graphs: all passed\n");
    return failures == 0 ? 0 : 1;
}
