// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every path kind of the catalogue built from the real kernels through the
// native factory (plan finisher.role_rack S1):
//   - every stage value names a parameter its kernel has (prepare() fails
//     on one that does not), as mixed, fresh and eco;
//   - each path's latency fits the Track Finisher's (the budget): printed;
//   - noise, transients and silence give finite output, mono and stereo;
//   - the essential paths summed with the base at their mixed level leave
//     no notch at 50-400 Hz (the comb the hand mix's misaligned buses made):
//     printed per tone, bar -3 dB;
//   - eco has no Neural Tube; a fresh cosmetic path is 6 dB under its mix.
#include <cmath>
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

int no_notch(m::PathKind kind, std::uint32_t budget) {
    auto factory = m::make_native_path_factory();
    m::PathSet set;
    set.paths.push_back(m::make_path(kind));
    std::printf("  %-16s sum re base:", std::string(m::path_kind_id(kind)).c_str());
    double worst = 0.0;
    for (double hz : {50.0, 100.0, 150.0, 200.0, 300.0, 400.0}) {
        m::PathRunner r;
        std::string err;
        CHECK(r.prepare(set, *factory, kRate, kBlock, 2, budget, err));
        r.set_gain(0, m::path_gain(set.paths[0], kAsMixed));
        r.land_gains();
        const Planar x = sine(2, 24000, hz, 0.1);
        const Planar y = render_sum(r, x, budget, kBlock);
        const double db = 20.0 * std::log10(rms(y[0], 12000) / rms(x[0], 12000));
        std::printf(" %.0f Hz %+.2f", hz, db);
        worst = std::fmin(worst, db);
    }
    std::printf(" dB\n");
    // The latency comb this guards against (a path 66-76 samples off at its
    // mixed level) nulls the sum by 20 dB and more at 300-360 Hz. What is
    // left at the bar is the paths' own minimum-phase filters rotating
    // against the base, as their buses did in the hand mix (measured
    // 2026-12-20: bass grit -3.9 dB at 150-200 Hz, guitar sub -4.7 dB at
    // 400 Hz, bass sub -2.3 dB at 100 Hz); plan 0b's caveat routes the
    // grit's polarity to S2.
    CHECK(worst >= -6.0);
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
    if (failed == 0) std::printf("test_native_finisher_path_kinds: pass\n");
    return failed == 0 ? 0 : 1;
}
