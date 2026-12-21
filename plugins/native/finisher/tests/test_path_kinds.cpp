// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every path kind of the catalogue built from the real kernels through the
// native factory (plan finisher.role_rack S1):
//   - every stage value names a parameter its kernel has (prepare() fails
//     on one that does not), as mixed, fresh and eco;
//   - each path's latency fits the Track Finisher's (the budget): printed;
//   - noise, transients and silence give finite output, mono and stereo;
//   - the essential paths summed with the base leave no notch: at 0 dB
//     path level 200-400 Hz stays within -3 dB, at the mixed level 50-150 Hz
//     within -6 dB (the comb the hand mix's misaligned buses made); printed
//     per tone;
//   - the guitar sub is band-limited to 20-150 Hz: >= 30 dB under its 80 Hz
//     level from 400 Hz, and no notch deeper than 1 dB in the sum at 200-420 Hz;
//   - eco has no Neural Tube; a fresh cosmetic path is 6 dB under its mix.
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <string>

#include "check.h"
#include "path_fixture.h"
#include "sonora/finisher/modern/macros.h"
#include "sonora/finisher/modern/path_factory_native.h"
#include "sonora/finisher/modern/path_kinds.h"
#include "sonora/finisher/processor.h"

using namespace path_test;
namespace m = sonora::finisher::modern;
namespace fin = sonora::finisher;

namespace {

constexpr std::uint32_t kBlock = 256;
const m::MacroValues kAsMixed = {100.0f, 100.0f, 100.0f, 100.0f};

std::uint32_t track_latency(double rate) {
    auto p = fin::make_processor(fin::Variant::Track);
    return p->prepare(rate, kBlock, 2) ? p->latency() : 0;
}

bool essential(m::PathKind k) { return m::make_path(k).priority == m::Priority::Essential; }

Planar transients(std::uint32_t ch, std::size_t n) {
    Planar x = zeros(ch, n);
    for (std::uint32_t c = 0; c < ch; ++c)
        for (std::size_t i = 0; i < n; ++i) {
            const double t = std::fmod(static_cast<double>(i) / kRate, 0.25);
            x[c][i] = static_cast<float>(0.7 * std::exp(-t * 30.0) * std::sin(2.0 * kPi * 70.0 * t));
        }
    return x;
}

int build_and_run(m::PathKind kind, bool eco, double rate, std::uint32_t budget) {
    auto factory = m::make_native_path_factory();
    m::PathSet set;
    set.paths.push_back(m::make_path(kind, m::PathUse::AsMixed, eco));
    for (std::uint32_t ch : {1u, 2u}) {
        m::PathRunner r;
        std::string err;
        if (!r.prepare(set, *factory, rate, kBlock, ch, budget, err)) std::fprintf(stderr, "%s\n", err.c_str());
        CHECK(err.empty());
        if (ch == 2)
            std::printf("  %-16s %s %6.0f Hz: latency %u of %u\n", std::string(m::path_kind_id(kind)).c_str(),
                        eco ? "eco  " : "mixed", rate, r.path_latency(0), budget);
        r.set_gain(0, m::path_gain(set.paths[0], kAsMixed));
        r.land_gains();
        const auto n = static_cast<std::size_t>(0.5 * kRate);
        CHECK(all_finite(render_sum(r, noise(ch, n, 0.5), budget, kBlock)));
        CHECK(all_finite(render_sum(r, transients(ch, n), budget, kBlock)));
        CHECK(all_finite(render_sum(r, zeros(ch, n), budget, kBlock)));
    }
    return 0;
}

// One tone through base + a single path at `gain` (linear, 1.0 = 0 dB):
// the sum's level re the base's.
double sum_db(m::PathKind kind, float gain, double hz, std::uint32_t budget) {
    auto factory = m::make_native_path_factory();
    m::PathSet set;
    set.paths.push_back(m::make_path(kind));
    m::PathRunner r;
    std::string err;
    if (!r.prepare(set, *factory, kRate, kBlock, 2, budget, err)) return -999.0;
    r.set_gain(0, gain);
    r.land_gains();
    const Planar x = sine(2, 24000, hz, 0.1);
    const Planar y = render_sum(r, x, budget, kBlock);
    return 20.0 * std::log10(rms(y[0], 12000) / rms(x[0], 12000));
}

// The path alone (a zero base), one tone: its output level.
double path_only_rms(m::PathKind kind, double hz, std::uint32_t budget) {
    auto factory = m::make_native_path_factory();
    m::PathSet set;
    set.paths.push_back(m::make_path(kind));
    m::PathRunner r;
    std::string err;
    if (!r.prepare(set, *factory, kRate, kBlock, 2, budget, err)) return -999.0;
    r.set_gain(0, 1.0f);
    r.land_gains();
    const Planar x = sine(2, 24000, hz, 0.1);
    Planar y = zeros(2, x[0].size());
    for (std::size_t at = 0; at < x[0].size(); at += kBlock) {
        const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, x[0].size() - at));
        const float* in[2] = {x[0].data() + at, x[1].data() + at};
        float* out[2] = {y[0].data() + at, y[1].data() + at};
        r.process(in, out, n);
    }
    return rms(y[0], 12000);
}

// The sum with the base, each essential path at 0 dB (the worst case: the
// hand-made levels are 0 to -8 dB, and the bar must hold wherever a profile
// puts the level) and at its mixed level.
//   - 200-400 Hz, 0 dB: no notch deeper than 3 dB, every essential path
//     (plan S2, the S1 review: a bar at -8 dB was too weak);
//   - 50-150 Hz, mixed level: the paths' own minimum-phase filters rotating
//     against the base, as their buses did in the hand mix; bar -6 dB.
// The latency comb this guards against (a path 66-76 samples off) nulls the
// sum by 20 dB and more at 300-360 Hz.
int no_notch(m::PathKind kind, std::uint32_t budget) {
    const std::string id(m::path_kind_id(kind));
    const float mixed = m::path_gain(m::make_path(kind), kAsMixed);
    std::printf("  %-16s sum re base, 0 dB path:", id.c_str());
    double worst_mid = 0.0, worst_low = 0.0;
    for (double hz : {200.0, 250.0, 300.0, 350.0, 400.0}) {
        const double db = sum_db(kind, 1.0f, hz, budget);
        std::printf(" %.0f Hz %+.2f", hz, db);
        worst_mid = std::fmin(worst_mid, db);
    }
    std::printf(" dB; mixed level:");
    for (double hz : {50.0, 100.0, 150.0, 200.0, 300.0, 400.0}) {
        const double db = sum_db(kind, mixed, hz, budget);
        std::printf(" %.0f Hz %+.2f", hz, db);
        if (hz <= 150.0) worst_low = std::fmin(worst_low, db);
    }
    std::printf(" dB\n");
    CHECK(worst_mid >= -3.0);
    CHECK(worst_low >= -6.0);
    return 0;
}

// Owner finding, 2026-12-20 (brain/research/2026-12-20-gtr-sub-delay.md): the
// guitar sub is band-limited to 20-150 Hz by construction. Tones: the path
// alone is >= 30 dB under its level at 80 Hz from 400 Hz up, and its sum
// with the dry guitar has no notch deeper than 1 dB across 200-420 Hz at
// 0 dB path level (the hand mix's bus lost 1.0-1.4 dB there).
int guitar_sub_band_limit(std::uint32_t budget) {
    const double ref = path_only_rms(m::PathKind::GuitarSub, 80.0, budget);
    CHECK(ref > 1e-4);
    std::printf("  guitar_sub alone re 80 Hz:");
    for (double hz : {400.0, 600.0, 1000.0, 2000.0, 5000.0}) {
        const double db = 20.0 * std::log10(std::fmax(path_only_rms(m::PathKind::GuitarSub, hz, budget), 1e-9) / ref);
        std::printf(" %.0f Hz %+.1f", hz, db);
        CHECK(db <= -30.0);
    }
    std::printf(" dB\n  guitar_sub + dry, 0 dB path:");
    double worst = 0.0;
    for (double hz : {200.0, 220.0, 250.0, 300.0, 350.0, 420.0}) {
        const double db = sum_db(m::PathKind::GuitarSub, 1.0f, hz, budget);
        std::printf(" %.0f Hz %+.2f", hz, db);
        worst = std::fmin(worst, db);
    }
    std::printf(" dB\n");
    CHECK(worst >= -1.0);
    return 0;
}

int test_catalogue() {
    auto factory = m::make_native_path_factory();
    for (std::size_t i = 0; i < m::kPathKindCount; ++i) {
        const auto k = static_cast<m::PathKind>(i);
        m::PathKind back{};
        CHECK(m::find_path_kind(m::path_kind_id(k), back) && back == k);
        const m::PathSpec mixed = m::make_path(k), fresh = m::make_path(k, m::PathUse::Fresh);
        const m::PathSpec eco = m::make_path(k, m::PathUse::AsMixed, true);
        CHECK(!mixed.stages.empty() && mixed.stages.size() <= m::kMaxStages && mixed.macro != m::Macro::None);
        const double drop = mixed.priority == m::Priority::Cosmetic ? m::kCosmeticFreshDb : 0.0;
        CHECK(fresh.level_db == mixed.level_db + drop);
        for (const auto& s : mixed.stages) CHECK(factory->knows(s.kind));
        for (const auto& s : eco.stages) CHECK(s.kind != "org.sonora.tubeneural");
    }
    m::PathKind none{};
    CHECK(!m::find_path_kind("Voz Smash", none));
    // Plan 0b: five essential kinds.
    int count = 0;
    for (std::size_t i = 0; i < m::kPathKindCount; ++i) count += essential(static_cast<m::PathKind>(i)) ? 1 : 0;
    CHECK(count == 5);
    return 0;
}

}  // namespace

int main() {
    int failed = test_catalogue();
    const std::vector<double> rates = dsp_quick() ? std::vector<double>{48000.0}
                                                  : std::vector<double>{44100.0, 48000.0, 96000.0};
    for (double rate : rates) {
        const std::uint32_t budget = track_latency(rate);
        if (budget == 0) return 1;
        for (std::size_t i = 0; i < m::kPathKindCount; ++i)
            for (bool eco : {false, true}) failed += build_and_run(static_cast<m::PathKind>(i), eco, rate, budget);
    }
    const std::uint32_t budget = track_latency(kRate);
    for (std::size_t i = 0; i < m::kPathKindCount; ++i)
        if (essential(static_cast<m::PathKind>(i))) failed += no_notch(static_cast<m::PathKind>(i), budget);
    failed += guitar_sub_band_limit(budget);
    if (failed == 0) std::printf("test_native_finisher_path_kinds: pass\n");
    return failed == 0 ? 0 : 1;
}
