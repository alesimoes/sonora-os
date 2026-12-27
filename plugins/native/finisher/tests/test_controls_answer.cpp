// SPDX-License-Identifier: GPL-3.0-or-later
//
// The controls the 2026-12-27 audit measured as doing nothing, each on the
// signal it is for and through its parameter id (the audit's 3 s of pink
// noise is shorter than the correctors' own 3 s memory and neither muffled
// nor bursty, so it could not move them):
//   1. `open` (Master): a muffled source gets its top lifted; Open at 0 does
//      not lift it;
//   2. `dynamics` (Master): a burst over the programme is held; at 0 it is
//      not;
//   3. the Track's macros answer to the roles that have a path for them and
//      to no other. Which role has which is the seed's data; the table here
//      is the one the faceplate greys by (ui/qt/src/plugin_face_racks_rest.cpp),
//      so a path added to a role fails this test until both agree;
//   4. on a role with no path for a macro, and with no role, the macro leaves
//      the render bit for bit alone.
// `ceiling_dbtp` is held by the harness suite (suite.cpp, guard_over_db) and
// `ceiling` is retired: see finisher.h.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "fin_signals.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/native/finisher.h"

using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;
using classic_test::Planar;

namespace {

constexpr double kRate = classic_test::kRate;

double rms_db(const std::vector<float>& x, std::size_t from, std::size_t to) {
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i) s += static_cast<double>(x[i]) * x[i];
    return 10.0 * std::log10(s / static_cast<double>(to - from) + 1e-30);
}

// 10 kHz against 1 kHz in the second half of the Master's render of `x`.
int top_against_mids(const Planar& x, float open, double& db) {
    auto p = fin::make_processor(fin::Variant::Master);
    CHECK(p->set_param(kOpen, open));
    const Planar y = classic_test::render(*p, x);
    CHECK(!y.empty());
    const std::size_t from = y[0].size() / 2;
    db = fin_test::band_power_db(y[0], 10000.0, from) - fin_test::band_power_db(y[0], 1000.0, from);
    return 0;
}

int test_open_lifts_a_muffled_source() {
    // Pink through two one-poles at 2 kHz: about 25 dB down at 10 kHz, far
    // past the 1.5 dB dead zone whatever the profile's target.
    fin_test::Stereo s = fin_test::pink_ms(10.0, -12.0, 0.3);
    fin_test::muffle(s, 2000.0);
    fin_test::muffle(s, 2000.0);
    const Planar x = {s.l, s.r};
    double closed = 0.0, opened = 0.0;
    CHECK(top_against_mids(x, 0.0f, closed) == 0);
    CHECK(top_against_mids(x, 100.0f, opened) == 0);
    std::printf("open: 10 kHz against 1 kHz, Open 0 %% %.2f dB, Open 100 %% %.2f dB (lift %.2f dB)\n", closed, opened,
                opened - closed);
    // The Balanced profile's air is 3 dB; 1 dB is the least that counts.
    CHECK(opened - closed >= 1.0);
    return 0;
}

// Level of the bursts in the Master's render, from 30 ms into each burst
// (past the compressor's attack) to its end, over the bursts from 6 s on.
int burst_level(const Planar& x, float dynamics, double& db) {
    auto p = fin::make_processor(fin::Variant::Master);
    CHECK(p->set_param(kDynamics, dynamics));
    // The level match would give back, slowly, what the compressor takes.
    CHECK(p->set_param(kLevelMatch, 0.0f));
    const Planar y = classic_test::render(*p, x);
    CHECK(!y.empty());
    const std::size_t latency = p->latency();
    double sum = 0.0;
    int count = 0;
    for (double t : {6.0, 8.0, 10.0}) {
        const auto a = static_cast<std::size_t>((t + 0.03) * kRate) + latency;
        const auto b = static_cast<std::size_t>((t + 0.10) * kRate) + latency;
        CHECK(b <= y[0].size());
        sum += rms_db(y[0], a, b);
        ++count;
    }
    db = sum / count;
    return 0;
}

int test_dynamics_holds_a_burst() {
    // A floor at about -35 dBFS and a 100 ms burst 20 dB over it every 2 s:
    // the burst stands some 12 dB over the 3 s programme level, 6 dB past
    // the Balanced profile's threshold.
    const auto n = static_cast<std::size_t>(12.0 * kRate);
    Planar x(2, std::vector<float>(n));
    for (std::size_t c = 0; c < 2; ++c) {
        classic_test::Lcg rng(91u + 7u * static_cast<unsigned>(c));
        for (std::size_t i = 0; i < n; ++i) {
            const double t = static_cast<double>(i) / kRate;
            const bool burst = std::fmod(t, 2.0) < 0.1;
            x[c][i] = static_cast<float>((burst ? 0.3 : 0.03) * rng.next());
        }
    }
    double loose = 0.0, held = 0.0;
    CHECK(burst_level(x, 0.0f, loose) == 0);
    CHECK(burst_level(x, 100.0f, held) == 0);
    std::printf("dynamics: burst level, Dynamics 0 %% %.2f dB, 100 %% %.2f dB (held %.2f dB)\n", loose, held,
                loose - held);
    // Balanced: ratio 2, at most 3 dB; half a decibel is the least that counts.
    CHECK(loose - held >= 0.5);
    return 0;
}

// The `role` choice's index (param_tables.cpp, kRoleChoices).
enum Role : std::uint32_t { kNone = 0, kVocalLead = 1, kVocalBacks = 2, kBass = 3, kSnare = 5, kKick = 6, kDrumBus = 7, kVocalBus = 17 };
constexpr std::uint32_t kRoleCount = 19;
constexpr std::uint32_t kMacroParams[] = {kTrackBody, kTrackBite, kTrackSmash, kTrackSpace};
const char* const kMacroNames[] = {"body", "bite", "smash", "space"};

// The roles each macro answers to: what the faceplate greys by.
bool answers(std::size_t macro, std::uint32_t role) {
    switch (macro) {
        case 0: return role == kBass;
        case 1: return role == kBass || role == kSnare;
        case 2: return role == kVocalLead || role == kVocalBacks || role == kDrumBus || role == kVocalBus;
        default: return role == kSnare;
    }
}

int test_macro_table_is_the_seed() {
    const auto& paths = m::seed_paths(fin::Variant::Track);
    const std::size_t generic = m::seed_generic_count(fin::Variant::Track);
    CHECK(paths.size() == generic + kRoleCount - 1);
    for (std::uint32_t role = 1; role < kRoleCount; ++role) {
        bool has[m::kMacroCount] = {};
        for (const m::PathSpec& p : paths[generic + role - 1].paths)
            if (p.macro != m::Macro::None) has[static_cast<std::size_t>(p.macro) - 1] = true;
        for (std::size_t k = 0; k < m::kMacroCount; ++k) {
            if (has[k] != answers(k, role))
                std::fprintf(stderr, "role %u, macro %s: the seed %s a path for it\n", role, kMacroNames[k],
                             has[k] ? "has" : "has not");
            CHECK(has[k] == answers(k, role));
        }
    }
    return 0;
}

Planar render_macro(const Planar& x, std::uint32_t role, std::size_t macro, float percent) {
    auto p = fin::make_processor(fin::Variant::Track);
    p->set_param(kTrackEngine, static_cast<float>(Engine::Modern));
    p->set_param(kTrackRole, static_cast<float>(role));
    p->set_param(kTrackPathsOn, 1.0f);
    p->set_param(kMacroParams[macro], percent);
    return classic_test::render(*p, x);
}

int test_macros_move_their_roles_only() {
    const Planar x = classic_test::make_signal(classic_test::Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    for (std::uint32_t role : {static_cast<std::uint32_t>(kNone), static_cast<std::uint32_t>(kVocalLead),
                               static_cast<std::uint32_t>(kBass), static_cast<std::uint32_t>(kSnare),
                               static_cast<std::uint32_t>(kKick), static_cast<std::uint32_t>(kDrumBus)}) {
        for (std::size_t k = 0; k < m::kMacroCount; ++k) {
            const Planar off = render_macro(x, role, k, 0.0f), full = render_macro(x, role, k, 200.0f);
            CHECK(!off.empty() && !full.empty());
            const bool moved = off != full;
            if (moved != answers(k, role))
                std::fprintf(stderr, "role %u, macro %s: 0 %% and 200 %% %s\n", role, kMacroNames[k],
                             moved ? "differ" : "are the same render");
            CHECK(moved == answers(k, role));
        }
    }
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_open_lifts_a_muffled_source();
    failed += test_dynamics_holds_a_burst();
    failed += test_macro_table_is_the_seed();
    failed += test_macros_move_their_roles_only();
    if (failed == 0) std::printf("test_native_finisher_controls_answer: pass\n");
    return failed == 0 ? 0 : 1;
}
