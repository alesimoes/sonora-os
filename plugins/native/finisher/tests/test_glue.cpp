// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's glue stage and the `dense` profile (plan finisher.role_rack
// S8; ADR-0356 section 12):
//   - the seed: dense is the Master's one role profile, its `glue` block is
//     read, no Track profile carries one;
//   - the stage alone: amount 0 leaves the input bit for bit, any amount
//     adds no latency, the output stays finite, a change of amount does not
//     click, the compressor's threshold follows the programme level, and the
//     tape's aliasing is measured and printed (a 1x tape: no oversampler,
//     so no latency; the figure is the price);
//   - the processor: role None and glue 0 are the Modern Master as before
//     the stage, Dense reports the same latency as None, and Classic never
//     sees `role` or `glue`.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "classic_render.h"
#include "sonora/finisher/modern/glue.h"
#include "sonora/finisher/modern/path_factory_native.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/native/finisher.h"
#include "sonora/native/state.h"

using namespace classic_test;
using namespace sonora::native::finisher_params;
namespace fin = sonora::finisher;
namespace m = sonora::finisher::modern;

namespace {

const m::SeedProfile* dense() {
    for (const m::SeedProfile& e : m::seed_entries(fin::Variant::Master))
        if (e.profile.id == "dense") return &e;
    return nullptr;
}

int test_seed() {
    const m::SeedProfile* d = dense();
    CHECK(d != nullptr && d->role && d->glue.present && d->glue.stages.size() == 2);
    CHECK(m::seed_generic_count(fin::Variant::Master) + 1 == m::seed_entries(fin::Variant::Master).size());
    CHECK(d->glue.stages[0].kind == "org.sonora.tape" && d->glue.stages[1].kind == "org.sonora.mixbus");
    for (const m::SeedProfile& e : m::seed_entries(fin::Variant::Track)) CHECK(!e.glue.present);
    // Section C2's rails hold for the folded sub boost: the HPF is at most half its frequency.
    for (const m::TasteEntry& t : d->tonal.taste)
        if (t.gain_db > 0.0 && t.hz < m::kSubHz) CHECK(d->tonal.hpf_hz > 0.0 && d->tonal.hpf_hz <= 0.5 * t.hz);
    return 0;
}

Planar sine(double hz, double amp, std::size_t n, std::uint32_t channels = 2) {
    Planar x(channels, std::vector<float>(n));
    for (auto& c : x)
        for (std::size_t i = 0; i < n; ++i) c[i] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * i / kRate));
    return x;
}

// Runs the stage over x in blocks; amounts[b] is the amount of block b.
Planar run(m::GlueStage& g, Planar x, const std::vector<float>& amounts) {
    const std::size_t n = x[0].size();
    for (std::size_t at = 0, b = 0; at < n; at += kBlock, ++b) {
        const std::uint32_t frames = static_cast<std::uint32_t>(std::min<std::size_t>(kBlock, n - at));
        float* io[2] = {x[0].data() + at, x[x.size() > 1 ? 1 : 0].data() + at};
        g.process(io, frames, amounts[std::min(b, amounts.size() - 1)]);
    }
    return x;
}

bool prepared(m::GlueStage& g, std::uint32_t channels = 2) {
    auto factory = m::make_native_path_factory();
    std::string error;
    const bool ok = g.prepare(dense()->glue, *factory, kRate, kBlock, channels, error);
    if (!ok) std::fprintf(stderr, "glue prepare: %s\n", error.c_str());
    return ok;
}

bool all_finite(const Planar& y) {
    for (const auto& c : y)
        for (float v : c)
            if (!std::isfinite(v)) return false;
    return true;
}

int test_off_is_identical_and_on_changes() {
    m::GlueStage g;
    CHECK(prepared(g) && g.active());
    const Planar x = make_signal(Signal::Noise, 2, static_cast<std::size_t>(0.5 * kRate));
    CHECK(run(g, x, {0.0f}) == x);
    m::GlueStage h;
    CHECK(prepared(h));
    const Planar y = run(h, x, {1.0f});
    CHECK(all_finite(y) && y != x);
    // A mono layout builds too.
    m::GlueStage mono;
    CHECK(prepared(mono, 1));
    const Planar xm = make_signal(Signal::Noise, 1, 4096);
    CHECK(all_finite(run(mono, xm, {1.0f})));
    // Inert without a block.
    m::GlueStage none;
    auto factory = m::make_native_path_factory();
    std::string error;
    CHECK(none.prepare(m::GlueSpec{}, *factory, kRate, kBlock, 2, error) && !none.active());
    return 0;
}

// A change of amount is a ramp across a block: the difference to the input
// moves in small steps, never a jump.
int test_no_click() {
    m::GlueStage g;
    CHECK(prepared(g));
    const Planar x = sine(220.0, 0.25, static_cast<std::size_t>(1.0 * kRate));
    std::vector<float> on(60, 1.0f), flip(60, 1.0f);
    for (std::size_t b = 0; b < 30; ++b) flip[b] = 0.0f;
    const Planar y = run(g, x, flip);
    const Planar z = [&] {
        m::GlueStage h;
        prepared(h);
        return run(h, x, on);
    }();
    CHECK(all_finite(y) && all_finite(z));
    double steady = 0.0, around = 0.0;
    const std::size_t flip_at = 30 * kBlock;
    for (std::size_t i = 1; i < x[0].size(); ++i) {
        const double step = std::fabs((y[0][i] - x[0][i]) - (y[0][i - 1] - x[0][i - 1]));
        if (i > flip_at + 4 * kBlock) steady = std::max(steady, step);
        else if (i >= flip_at - 1 && i < flip_at + 2 * kBlock) around = std::max(around, step);
    }
    std::printf("  glue switch: max step of (out - in) around the change %.6f, steady %.6f\n", around, steady);
    CHECK(around <= 2.0 * steady + 1e-4);
    return 0;
}

int test_threshold_follows_the_programme() {
    m::GlueStage g;
    CHECK(prepared(g));
    const Planar loud = sine(1000.0, 0.5, static_cast<std::size_t>(8.0 * kRate));
    run(g, loud, {1.0f});
    const double loud_db = g.programme_db();
    m::GlueStage q;
    CHECK(prepared(q));
    run(q, sine(1000.0, 0.05, static_cast<std::size_t>(8.0 * kRate)), {1.0f});
    // A sine's mean square is amp^2 / 2: -9.03 dB at 0.5, -29.03 dB at 0.05.
    std::printf("  glue programme level: %.2f dB (want -9.03), %.2f dB (want -29.03)\n", loud_db, q.programme_db());
    CHECK(std::fabs(loud_db + 9.03) < 0.5 && std::fabs(q.programme_db() + 29.03) < 0.5);
    return 0;
}

// Aliasing of the 1x tape: a 9 kHz sine at -6 dBFS has its third harmonic at
// 27 kHz, folded to 21 kHz. Measured with a Goertzel at the folded bin.
double goertzel_db(const std::vector<float>& x, std::size_t from, double hz) {
    double re = 0.0, im = 0.0;
    const std::size_t n = x.size() - from;
    for (std::size_t i = 0; i < n; ++i) {
        const double w = 2.0 * kPi * hz * i / kRate;
        const double win = 0.5 - 0.5 * std::cos(2.0 * kPi * i / n);
        re += win * x[from + i] * std::cos(w);
        im -= win * x[from + i] * std::sin(w);
    }
    return 20.0 * std::log10(2.0 * std::sqrt(re * re + im * im) / n * 2.0 + 1e-12);
}

int test_aliasing_is_measured() {
    m::GlueStage g;
    CHECK(prepared(g));
    const Planar y = run(g, sine(9000.0, 0.5, static_cast<std::size_t>(1.0 * kRate)), {1.0f});
    const double fund = goertzel_db(y[0], 4800, 9000.0), alias = goertzel_db(y[0], 4800, 21000.0);
    std::printf("  glue aliasing: fundamental %.1f dB, alias at 21 kHz %.1f dB (%.1f dBc), 1x tape, -6 dBFS 9 kHz\n",
                fund, alias, alias - fund);
    CHECK(alias - fund < -30.0);
    return 0;
}

int test_processor() {
    auto make = [](float role, float glue, float engine = 1.0f) {
        auto p = fin::make_processor(fin::Variant::Master);
        p->set_param(kMasterEngine, engine);
        p->set_param(kMasterRole, role);
        p->set_param(kMasterGlue, glue);
        return p;
    };
    const auto info = make(0, 0)->descriptor();
    CHECK(std::string(info.params[kMasterRole].id) == "role" && info.params[kMasterRole].choice_count == 2);
    CHECK(std::string(info.params[kMasterGlue].id) == "glue" && info.params[kMasterGlue].absent_value == 0.0f);
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(1.0 * kRate));
    auto none = make(0, 100);
    auto off = make(1, 0);
    auto on = make(1, 100);
    CHECK(none->prepare(kRate, kBlock, 2) && off->prepare(kRate, kBlock, 2) && on->prepare(kRate, kBlock, 2));
    // The stage adds no delay: the reported latency does not move.
    CHECK(none->latency() == on->latency() && off->latency() == on->latency());
    const Planar a = render(*none, x), b = render(*off, x), c = render(*on, x);
    CHECK(all_finite(a) && all_finite(b) && all_finite(c));
    // Dense is a profile; glue changes it unless the profile is gated (over
    // its plugin's class bar: ADR-0011 3.5), then the stage is not built.
    CHECK(a != b);
    // S8b: benched at q128 (p99.9, 48 kHz, quiet machine): tonal 287 us, with
    // the glue 324 us: the Master is class D (400 us), so Dense is on and the
    // glue runs (the 150 us bar is the Track's, class C). Measured at load
    // average 0.9-2.9, not under 1.0.
    CHECK(dense()->mode == m::PathMode::On && dense()->bench_us > 150.0 && dense()->bench_us <= m::kMasterCpuBarUs);
    CHECK(b != c);
    // Classic ignores role and glue.
    auto ref = fin::make_processor(fin::Variant::Master);
    auto cl = make(1, 100, 0.0f);
    CHECK(render(*ref, x) == render(*cl, x));
    return 0;
}

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream o;
    o << f.rdbuf();
    return o.str();
}

// A Master state saved before S8 has no `role` and no `glue`: it loads as the
// state with both at 0 (None, glue off) and renders the same.
int test_pre_s8_state() {
    const std::string old = read_file(std::string(FINISHER_GOLDEN_DIR) + "/classic_state_master_v3_pre_s8.json");
    const std::string zeros = read_file(std::string(FINISHER_GOLDEN_DIR) + "/classic_state_master_v3.json");
    CHECK(!old.empty() && old.find("\"glue\"") == std::string::npos && zeros.find("\"glue\"") != std::string::npos);
    auto a = fin::make_processor(fin::Variant::Master);
    auto b = fin::make_processor(fin::Variant::Master);
    std::string err;
    CHECK(sonora::native::load_state(*a, old, err) && sonora::native::load_state(*b, zeros, err));
    for (std::uint32_t i = 0; i < a->descriptor().param_count; ++i) CHECK(a->param(i) == b->param(i));
    CHECK(a->param(kMasterRole) == 0.0f && a->param(kMasterGlue) == 0.0f);
    const Planar x = make_signal(Signal::Transients, 2, static_cast<std::size_t>(0.5 * kRate));
    CHECK(render(*a, x) == render(*b, x));
    return 0;
}

}  // namespace

int main() {
    const int failed = test_seed() + test_off_is_identical_and_on_changes() + test_no_click() +
                       test_threshold_follows_the_programme() + test_aliasing_is_measured() + test_processor() +
                       test_pre_s8_state();
    if (failed == 0) std::printf("test_native_finisher_glue: pass\n");
    return failed == 0 ? 0 : 1;
}
