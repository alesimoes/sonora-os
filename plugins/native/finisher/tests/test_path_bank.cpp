// SPDX-License-Identifier: GPL-3.0-or-later
//
// The per-profile bank and the macros (plan finisher.role_rack S1, A.8):
//   - Classic adds nothing and runs no kernel, ever (the owner's rule: the
//     Modern stages run only when engine = Modern);
//   - Modern runs the selected profile's paths, at level x macro;
//   - every macro at 0 % is exactly the Modern base;
//   - an engine or profile switch fades over kActivationMs, then the old
//     paths sleep;
//   - path_gain's mapping, including non-finite macro values.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

#include "check.h"
#include "fake_path_factory.h"
#include "path_fixture.h"
#include "sonora/finisher/modern/path_bank.h"

using namespace path_test;
namespace m = sonora::finisher::modern;

namespace {

constexpr std::uint32_t kBudget = 64;
constexpr std::uint32_t kBlock = 128;
const m::MacroValues kAll100 = {100.0f, 100.0f, 100.0f, 100.0f};
const m::MacroValues kAll0 = {0.0f, 0.0f, 0.0f, 0.0f};

m::PathSpec spec(const std::string& kind, double level_db, m::Macro macro) {
    m::PathSpec p;
    p.id = kind;
    p.level_db = level_db;
    p.macro = macro;
    p.stages.push_back(m::StageSpec{kind, {}});
    return p;
}

// Profile 0: no paths. 1: a unity Body path. 2: a Smash path at -6 dB.
std::vector<m::PathSet> table() {
    std::vector<m::PathSet> t(3);
    t[1].paths.push_back(spec("fake.delay.10", 0.0, m::Macro::Body));
    t[2].paths.push_back(spec("fake.delay.20", -6.0, m::Macro::Smash));
    return t;
}

struct Bank {
    m::PathBank bank;
    finisher_test::FakePathFactory factory;
    std::size_t profile = 1;
    bool modern = true;
    m::MacroValues macros = kAll100;
    bool ever_ran = false;
    void process(const float* const* in, float* const* out, std::uint32_t n) {
        bank.process(in, out, n, profile, modern, macros);
        ever_ran = ever_ran || bank.ran();
    }
};

bool prepare(Bank& b) {
    std::string err;
    if (!b.bank.prepare(table(), b.factory, kRate, kBlock, 2, kBudget, err)) return false;
    b.bank.land(b.profile, b.modern, b.macros);
    return true;
}

int test_classic_adds_nothing() {
    for (std::size_t profile : {0u, 1u, 2u}) {
        Bank b;
        b.profile = profile;
        b.modern = false;
        CHECK(prepare(b));
        b.bank.reset(b.profile, b.modern, b.macros);
        const Planar x = noise(2, 24000, 0.5);
        CHECK(render_sum(b, x, kBudget, kBlock) == delayed(x, kBudget));
        CHECK(!b.ever_ran);
    }
    return 0;
}

int test_modern_level_times_macro() {
    for (float body : {100.0f, 50.0f, 200.0f}) {
        Bank b;
        b.macros = {body, 100.0f, 100.0f, 100.0f};
        CHECK(prepare(b));
        Planar x = zeros(2, 2048);
        x[0][100] = x[1][100] = 0.25f;
        const Planar y = render_sum(b, x, kBudget, kBlock);
        CHECK_LE(std::fabs(y[0][100 + kBudget] - 0.25f * (1.0f + body * 0.01f)), 1e-7, "base + level x macro");
        CHECK(b.ever_ran);
    }
    // The -6 dB Smash path: 0.25 x 10^(-6/20).
    Bank b;
    b.profile = 2;
    CHECK(prepare(b));
    Planar x = zeros(2, 2048);
    x[0][100] = 0.25f;
    const Planar y = render_sum(b, x, kBudget, kBlock);
    CHECK_LE(std::fabs(y[0][100 + kBudget] - 0.25f * (1.0f + 0.501187f)), 1e-6, "-6 dB path");
    return 0;
}

int test_macros_at_zero_are_the_base() {
    for (std::size_t profile : {1u, 2u}) {
        Bank b;
        b.profile = profile;
        b.macros = kAll0;
        CHECK(prepare(b));
        const Planar x = noise(2, 24000, 0.5);
        CHECK(render_sum(b, x, kBudget, kBlock) == delayed(x, kBudget));
        CHECK(!b.ever_ran);
    }
    return 0;
}

// Modern -> Classic: the paths fade over 50 ms (2400 samples), then sleep;
// the switch is a ramp, never a step.
int test_switch_fades_then_sleeps() {
    Bank b;
    CHECK(prepare(b));
    Planar x = zeros(2, 48000);
    for (auto& c : x)
        for (float& v : c) v = 0.5f;
    Planar y = delayed(x, kBudget);
    double worst = 0.0;
    bool ran_late = false;
    for (std::size_t at = 0; at < 48000; at += kBlock) {
        if (at == 9600) b.modern = false;
        const float* in[2] = {x[0].data() + at, x[1].data() + at};
        float* out[2] = {y[0].data() + at, y[1].data() + at};
        b.bank.process(in, out, kBlock, b.profile, b.modern, b.macros);
        if (at >= 9600 + 2400 + 4 * kBlock) ran_late = ran_late || b.bank.ran();
    }
    float last = y[0][4095];
    for (std::size_t i = 4096; i < 48000; ++i) {
        worst = std::fmax(worst, std::fabs(static_cast<double>(y[0][i]) - last));
        last = y[0][i];
    }
    CHECK(!ran_late);
    // 0.5 over a 2400-sample ramp, sampled per block: well under 1e-3.
    CHECK_LE(worst, 1e-3, "largest step across the switch");
    CHECK_LE(std::fabs(y[0][47999] - 0.5f), 0.0, "Classic again: the base alone");
    return 0;
}

int test_path_gain_mapping() {
    m::PathSpec p = spec("x", 0.0, m::Macro::Bite);
    CHECK(m::path_gain(p, {100.0f, 0.0f, 100.0f, 100.0f}) == 0.0f);
    CHECK(m::path_gain(p, {0.0f, 100.0f, 0.0f, 0.0f}) == 1.0f);
    CHECK(m::path_gain(p, {0.0f, 400.0f, 0.0f, 0.0f}) == 2.0f);  // clamped to 200 %
    CHECK(m::path_gain(p, {0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f}) == 0.0f);
    CHECK(m::path_gain(p, {0.0f, -50.0f, 0.0f, 0.0f}) == 0.0f);
    p.macro = m::Macro::None;
    CHECK(m::path_gain(p, kAll0) == 1.0f);
    p.level_db = -20.0;
    CHECK_LE(std::fabs(m::path_gain(p, kAll0) - 0.1f), 1e-7, "-20 dB");
    return 0;
}

int test_bad_profile_fails_prepare() {
    std::vector<m::PathSet> t = table();
    t[2].paths.push_back(spec("fake.delay.65", 0.0, m::Macro::Body));  // over the 64 budget
    m::PathBank bank;
    finisher_test::FakePathFactory f;
    std::string err;
    CHECK(!bank.prepare(t, f, kRate, kBlock, 2, kBudget, err));
    CHECK(err.find("profile 2") != std::string::npos && err.find("exceeds") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_classic_adds_nothing();
    failed += test_modern_level_times_macro();
    failed += test_macros_at_zero_are_the_base();
    failed += test_switch_fades_then_sleeps();
    failed += test_path_gain_mapping();
    failed += test_bad_profile_fails_prepare();
    if (failed == 0) std::printf("test_native_finisher_path_bank: pass\n");
    return failed == 0 ? 0 : 1;
}
