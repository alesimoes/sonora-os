// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ADR-0011 3.5 CPU figure of the Modern paths (plan finisher.role_rack
// S1, A.6): per 128-sample block at 48 kHz, stereo, single thread, with the
// Track Finisher (class C: p99.9 <= 150 us, max <= 300 us) under it. Each
// kind alone, as mixed and eco, then the first role profiles' path sets
// (S2 writes them; the sets here are plan 0b's) on top of the processor.
// A tool, like bench_finisher: ctest runs only --smoke (no bar); the
// figures go in the report with the machine and its load.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "path_fixture.h"
#include "sonora/finisher/modern/glue.h"
#include "sonora/finisher/modern/loudness.h"
#include "sonora/finisher/modern/macros.h"
#include "sonora/finisher/modern/path_factory_native.h"
#include "sonora/finisher/modern/path_kinds.h"
#include "sonora/finisher/modern/seed.h"
#include "sonora/finisher/modern/tone.h"
#include "sonora/finisher/processor.h"
#include "sonora/native/finisher.h"

using namespace path_test;
namespace m = sonora::finisher::modern;
namespace fin = sonora::finisher;

namespace {

constexpr std::uint32_t kBlock = 128;

struct Stats {
    double p50 = 0.0, p999 = 0.0, max = 0.0;
};

template <typename F>
Stats measure(const Planar& x, F&& f) {
    Planar y = zeros(2, x[0].size());
    std::vector<double> us;
    us.reserve(x[0].size() / kBlock);
    for (std::size_t at = 0; at + kBlock <= x[0].size(); at += kBlock) {
        const float* in[2] = {x[0].data() + at, x[1].data() + at};
        float* out[2] = {y[0].data() + at, y[1].data() + at};
        const auto t0 = std::chrono::steady_clock::now();
        f(in, out);
        const auto t1 = std::chrono::steady_clock::now();
        us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }
    std::sort(us.begin(), us.end());
    const auto q = [&us](double p) { return us[static_cast<std::size_t>(p * static_cast<double>(us.size() - 1))]; };
    return {q(0.5), q(0.999), us.back()};
}

void print(const std::string& what, const Stats& s) {
    std::printf("%-40s p50 %7.1f, p99.9 %7.1f, max %7.1f us\n", what.c_str(), s.p50, s.p999, s.max);
}

struct Profile {
    const char* name;
    std::vector<m::PathKind> kinds;
};

// --roles: the plan's bench policy (finisher.role_rack S2b): per role the
// whole Track Finisher in Modern with the role's tonal stage (recording
// entries on: the costliest), plus the role's paths as mixed and eco, at
// 48 kHz and 128 frames (q128, ADR-0011 section 4; 64 informative), 1000 warm-up blocks then 10000 measured; p50, p99,
// p99.9. The gate is p99.9 against class C (150 us). Run it on a quiet
// machine (load < 1.0 before and after, checked by the operator).
int bench_roles(bool smoke, std::uint32_t frames) {
    namespace nf = sonora::native::finisher_params;
    const std::size_t warm = smoke ? 10 : 1000, blocks = smoke ? 50 : 10000;
    Planar x = noise(2, (warm + blocks) * frames, 0.3);
    for (std::size_t i = 0; i < x[0].size(); ++i)
        if ((i / 12000) % 3 == 0) x[0][i] *= 2.5f, x[1][i] *= 2.5f;
    const auto& seed = m::seed_entries(fin::Variant::Track);
    const std::size_t first = m::seed_generic_count(fin::Variant::Track);
    auto factory = m::make_native_path_factory();
    const sonora::native::Transport tr;
    std::printf("roles, 48 kHz, %u frames, stereo, %zu blocks after %zu warm-up (class C: p99.9 <= 150 us)\n",
                frames, blocks, warm);
    for (std::size_t r = first; r < seed.size(); ++r) {
        for (bool eco : {false, true}) {
            auto track = fin::make_processor(fin::Variant::Track);
            track->set_param(nf::kTrackEngine, 1.0f);
            track->set_param(nf::kTrackRole, static_cast<float>(r - first + 1));
            track->set_param(nf::kTrackLearnTaste, 1.0f);
            track->set_param(nf::kTrackPathsOn, 0.0f);  // the runner below runs them, even when gated
            if (!track->prepare(kRate, frames, 2)) return 1;
            m::PathSet set;
            for (const m::RolePath& rp : seed[r].role_paths) {
                m::PathSpec spec = m::make_path(rp.kind, m::PathUse::AsMixed, eco);
                if (rp.has_level) spec.level_db = rp.level_db;
                set.paths.push_back(std::move(spec));
            }
            m::PathRunner runner;
            std::string err;
            if (!runner.prepare(set, *factory, kRate, frames, 2, track->latency(), err)) {
                std::fprintf(stderr, "%s\n", err.c_str());
                return 1;
            }
            const m::MacroValues as_mixed = {100.0f, 100.0f, 100.0f, 100.0f};
            for (std::size_t p = 0; p < set.paths.size(); ++p) runner.set_gain(p, m::path_gain(set.paths[p], as_mixed));
            runner.land_gains();
            Planar y = zeros(2, x[0].size());
            std::vector<double> us;
            us.reserve(blocks);
            for (std::size_t b = 0; b < warm + blocks; ++b) {
                const std::size_t at = b * frames;
                const float* in[2] = {x[0].data() + at, x[1].data() + at};
                float* out[2] = {y[0].data() + at, y[1].data() + at};
                const auto t0 = std::chrono::steady_clock::now();
                track->process(sonora::native::AudioBuffers{in, out, nullptr, 2, 0, frames}, nullptr, 0, tr);
                runner.process(in, out, frames);
                const auto t1 = std::chrono::steady_clock::now();
                if (b >= warm) us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
            }
            std::sort(us.begin(), us.end());
            const auto q = [&us](double p) { return us[static_cast<std::size_t>(p * static_cast<double>(us.size() - 1))]; };
            std::printf("  %-18s %-9s p50 %6.1f  p99 %6.1f  p99.9 %6.1f  max %6.1f us  %s\n",
                        seed[r].profile.id.c_str(), eco ? "eco" : "as mixed", q(0.5), q(0.99), q(0.999), us.back(),
                        q(0.999) <= 150.0 ? "fits C" : "OVER C");
        }
    }
    return 0;
}

// The Master with role Dense (S8b): the Modern Master with the dense tonal
// stage, plus the glue stage (tape + bus compressor, zero latency) at 100 %.
// While the profile is gated the processor builds no glue, so the stage runs
// beside it here, as the paths do for a gated Track role; once the profile
// is on the processor runs it and nothing is added. Class D is 400 us for
// the Master (ADR-0011 3.5); the plan's S8b bar is the stricter 150 us.
int bench_master_dense(bool smoke, std::uint32_t frames) {
    namespace nf = sonora::native::finisher_params;
    const m::SeedProfile* dense = nullptr;
    for (const m::SeedProfile& e : m::seed_entries(fin::Variant::Master))
        if (e.profile.id == "dense") dense = &e;
    if (dense == nullptr) return 1;
    const std::size_t warm = smoke ? 10 : 1000, blocks = smoke ? 50 : 10000;
    Planar x = noise(2, (warm + blocks) * frames, 0.3);
    for (std::size_t i = 0; i < x[0].size(); ++i)
        if ((i / 12000) % 3 == 0) x[0][i] *= 2.5f, x[1][i] *= 2.5f;
    auto factory = m::make_native_path_factory();
    const sonora::native::Transport tr;
    for (bool with_glue : {false, true}) {
        auto master = fin::make_processor(fin::Variant::Master);
        master->set_param(nf::kMasterEngine, 1.0f);
        master->set_param(nf::kMasterRole, 1.0f);
        master->set_param(nf::kMasterGlue, 100.0f);
        if (!master->prepare(kRate, frames, 2)) return 1;
        m::GlueStage extra;
        const bool beside = with_glue && dense->mode == m::PathMode::Gated;
        std::string err;
        if (beside && !extra.prepare(dense->glue, *factory, kRate, frames, 2, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        Planar y = zeros(2, x[0].size());
        std::vector<double> us;
        us.reserve(blocks);
        for (std::size_t b = 0; b < warm + blocks; ++b) {
            const std::size_t at = b * frames;
            const float* in[2] = {x[0].data() + at, x[1].data() + at};
            float* out[2] = {y[0].data() + at, y[1].data() + at};
            const auto t0 = std::chrono::steady_clock::now();
            master->process(sonora::native::AudioBuffers{in, out, nullptr, 2, 0, frames}, nullptr, 0, tr);
            if (beside) extra.process(out, frames, 1.0f);
            const auto t1 = std::chrono::steady_clock::now();
            if (b >= warm) us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        }
        std::sort(us.begin(), us.end());
        const auto q = [&us](double p) { return us[static_cast<std::size_t>(p * static_cast<double>(us.size() - 1))]; };
        std::printf("  master dense %-14s p50 %6.1f  p99 %6.1f  p99.9 %6.1f  max %6.1f us  %s\n",
                    with_glue ? "(glue 100 %)" : "(tonal only)", q(0.5), q(0.99), q(0.999), us.back(),
                    q(0.999) <= 150.0 ? "fits 150" : "OVER 150");
    }
    return 0;
}

// The Master's Loudness stage (ADR-0356 section 16): the Modern Master,
// role None (Dense off: the stage's own delta) and role Dense (the costliest
// Master), at `loud` 0 and 100, class D (p99.9 <= 400 us,
// max <= 800 us at q128). While the seed's curve is gated the processor
// builds no stage, so it runs beside it here forced on; once it is on the
// processor runs it. The delta (100 minus 0) is the stage's own cost.
int bench_master_loud(bool smoke, std::uint32_t frames) {
    namespace nf = sonora::native::finisher_params;
    const std::size_t warm = smoke ? 10 : 1000, blocks = smoke ? 50 : 10000;
    Planar x = noise(2, (warm + blocks) * frames, 0.3);
    for (std::size_t i = 0; i < x[0].size(); ++i)
        if ((i / 12000) % 3 == 0) x[0][i] *= 2.5f, x[1][i] *= 2.5f;
    const m::LoudCurve& seed = m::seed_loud_curve(fin::Variant::Master);
    m::LoudCurve forced = seed;
    forced.gated = false;
    auto factory = m::make_native_path_factory();
    const sonora::native::Transport tr;
    std::printf("master loudness, 48 kHz, %u frames, stereo, %zu blocks after %zu warm-up (class D: p99.9 <= 400, "
                "max <= 800 us), seed %s\n", frames, blocks, warm, seed.gated ? "gated" : "on");
    for (int role : {0, 1}) {
        double p999[2] = {0.0, 0.0};
        for (int loud : {0, 100}) {
            auto master = fin::make_processor(fin::Variant::Master);
            master->set_param(nf::kMasterEngine, 1.0f);
            master->set_param(nf::kMasterRole, static_cast<float>(role));
            master->set_param(nf::kMasterLoud, static_cast<float>(loud));
            if (!master->prepare(kRate, frames, 2)) return 1;
            m::LoudnessStage extra;
            const bool beside = loud > 0 && seed.gated;
            std::string err;
            if (beside && !extra.prepare(forced, *factory, kRate, frames, 2, err)) {
                std::fprintf(stderr, "%s\n", err.c_str());
                return 1;
            }
            Planar y = zeros(2, x[0].size());
            std::vector<double> us;
            us.reserve(blocks);
            for (std::size_t b = 0; b < warm + blocks; ++b) {
                const std::size_t at = b * frames;
                const float* in[2] = {x[0].data() + at, x[1].data() + at};
                float* out[2] = {y[0].data() + at, y[1].data() + at};
                const auto t0 = std::chrono::steady_clock::now();
                master->process(sonora::native::AudioBuffers{in, out, nullptr, 2, 0, frames}, nullptr, 0, tr);
                if (beside) extra.process(out, frames, static_cast<float>(loud));
                const auto t1 = std::chrono::steady_clock::now();
                if (b >= warm) us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
            }
            std::sort(us.begin(), us.end());
            const auto q = [&us](double p) { return us[static_cast<std::size_t>(p * static_cast<double>(us.size() - 1))]; };
            p999[loud > 0 ? 1 : 0] = q(0.999);
            std::printf("  master %-5s loud %3d %%  p50 %6.1f  p99 %6.1f  p99.9 %6.1f  max %6.1f us  %s\n",
                        role ? "dense" : "none", loud, q(0.5),
                        q(0.99), q(0.999), us.back(), q(0.999) <= 400.0 && us.back() <= 800.0 ? "fits D" : "OVER D");
        }
        std::printf("  %s: loudness stage delta (p99.9, loud 100 - loud 0): %+.1f us\n", role ? "dense" : "none",
                    p999[1] - p999[0]);
    }
    return 0;
}

// The Master's Tone and Trim (ADR-0356 section 17), the same way: Modern
// Master, role None and Dense, `loud` 100 (the s.16 baseline's costliest),
// tilt 0 / trim 0 against tilt -100 / trim -3 and tilt +100 / trim +3. While
// the seed's `tone_curve` is gated the processor builds no Tone, so the stage
// runs beside it forced on; the Trim is never gated, the processor runs it.
int bench_master_tone(bool smoke, std::uint32_t frames) {
    namespace nf = sonora::native::finisher_params;
    const std::size_t warm = smoke ? 10 : 1000, blocks = smoke ? 50 : 10000;
    Planar x = noise(2, (warm + blocks) * frames, 0.3);
    for (std::size_t i = 0; i < x[0].size(); ++i)
        if ((i / 12000) % 3 == 0) x[0][i] *= 2.5f, x[1][i] *= 2.5f;
    const m::ToneCurve& seed = m::seed_tone_curve(fin::Variant::Master);
    m::ToneCurve forced = seed;
    forced.gated = false;
    const sonora::native::Transport tr;
    std::printf("master tone + trim, 48 kHz, %u frames, stereo, loud 100, %zu blocks after %zu warm-up (class D: "
                "p99.9 <= 400, max <= 800 us), seed %s\n", frames, blocks, warm, seed.gated ? "gated" : "on");
    const std::pair<float, float> cases[] = {{0.0f, 0.0f}, {-100.0f, -3.0f}, {100.0f, 3.0f}};
    for (int role : {0, 1}) {
        double base = 0.0;
        for (const auto& [tilt, trim] : cases) {
            auto master = fin::make_processor(fin::Variant::Master);
            master->set_param(nf::kMasterEngine, 1.0f);
            master->set_param(nf::kMasterRole, static_cast<float>(role));
            master->set_param(nf::kMasterLoud, 100.0f);
            master->set_param(nf::kMasterTilt, tilt);
            master->set_param(nf::kMasterTrim, trim);
            if (!master->prepare(kRate, frames, 2)) return 1;
            const bool beside = tilt != 0.0f && seed.gated;
            m::ToneStage tone;
            if (beside && !tone.prepare(forced, kRate, 2)) return 1;
            Planar y = zeros(2, x[0].size());
            std::vector<double> us;
            us.reserve(blocks);
            for (std::size_t b = 0; b < warm + blocks; ++b) {
                const std::size_t at = b * frames;
                const float* in[2] = {x[0].data() + at, x[1].data() + at};
                float* out[2] = {y[0].data() + at, y[1].data() + at};
                const auto t0 = std::chrono::steady_clock::now();
                master->process(sonora::native::AudioBuffers{in, out, nullptr, 2, 0, frames}, nullptr, 0, tr);
                if (beside) tone.process(out, frames, tilt);
                const auto t1 = std::chrono::steady_clock::now();
                if (b >= warm) us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
            }
            std::sort(us.begin(), us.end());
            const auto q = [&us](double p) { return us[static_cast<std::size_t>(p * static_cast<double>(us.size() - 1))]; };
            if (tilt == 0.0f) base = q(0.999);
            std::printf("  master %-5s tilt %+4.0f trim %+2.0f  p50 %6.1f  p99 %6.1f  p99.9 %6.1f  max %6.1f us  %s"
                        "  (delta p99.9 %+.1f)\n", role ? "dense" : "none", tilt, trim, q(0.5), q(0.99), q(0.999),
                        us.back(), q(0.999) <= 400.0 && us.back() <= 800.0 ? "fits D" : "OVER D", q(0.999) - base);
        }
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const bool smoke = argc > 1 && std::strcmp(argv[1], "--smoke") == 0;
    // --roles [frames]: 128 by default, ADR-0011's q128 (the gate); 64 informative.
    if (argc > 1 && std::strcmp(argv[1], "--master-loud") == 0) {
        const std::uint32_t frames = argc > 2 ? static_cast<std::uint32_t>(std::atoi(argv[2])) : 128u;
        return bench_master_loud(false, frames);
    }
    if (argc > 1 && std::strcmp(argv[1], "--master-tone") == 0) {
        const std::uint32_t frames = argc > 2 ? static_cast<std::uint32_t>(std::atoi(argv[2])) : 128u;
        return bench_master_tone(false, frames);
    }
    if (argc > 1 && std::strcmp(argv[1], "--roles") == 0) {
        const std::uint32_t frames = argc > 2 ? static_cast<std::uint32_t>(std::atoi(argv[2])) : 128u;
        return bench_roles(false, frames) != 0 ? 1 : bench_master_dense(false, frames);
    }
    if (smoke && (bench_roles(true, 64) != 0 || bench_master_dense(true, 64) != 0 || bench_master_loud(true, 64) != 0 ||
                  bench_master_tone(true, 64) != 0))
        return 1;
    const auto n = static_cast<std::size_t>((smoke ? 0.3 : 20.0) * kRate);
    // Noise with level steps every 250 ms: the compressors and the gates of
    // the paths move, the saturators see both quiet and loud input.
    Planar x = noise(2, n, 0.3);
    for (std::size_t i = 0; i < n; ++i)
        if ((i / 12000) % 3 == 0) x[0][i] *= 2.5f, x[1][i] *= 2.5f;

    auto track = fin::make_processor(fin::Variant::Track);
    if (!track->prepare(kRate, kBlock, 2)) return 1;
    const std::uint32_t budget = track->latency();
    const sonora::native::Transport tr;
    auto run_track = [&](const float* const* in, float* const* out) {
        const sonora::native::AudioBuffers io = {in, out, nullptr, 2, 0, kBlock};
        track->process(io, nullptr, 0, tr);
    };
    print("Track Finisher (base), stereo", measure(x, run_track));

    auto factory = m::make_native_path_factory();
    const m::MacroValues as_mixed = {100.0f, 100.0f, 100.0f, 100.0f};
    auto runner_for = [&](const std::vector<m::PathKind>& kinds, bool eco, m::PathRunner& r) {
        m::PathSet set;
        for (m::PathKind k : kinds) set.paths.push_back(m::make_path(k, m::PathUse::AsMixed, eco));
        std::string err;
        if (!r.prepare(set, *factory, kRate, kBlock, 2, budget, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return false;
        }
        for (std::size_t p = 0; p < set.paths.size(); ++p) r.set_gain(p, m::path_gain(set.paths[p], as_mixed));
        r.land_gains();
        return true;
    };
    for (std::size_t i = 0; i < m::kPathKindCount; ++i) {
        for (bool eco : {false, true}) {
            m::PathRunner r;
            if (!runner_for({static_cast<m::PathKind>(i)}, eco, r)) return 1;
            print(std::string("  path ") + std::string(m::path_kind_id(static_cast<m::PathKind>(i))) +
                      (eco ? " (eco)" : ""),
                  measure(x, [&](const float* const* in, float* const* out) { r.process(in, out, kBlock); }));
        }
    }
    const Profile profiles[] = {
        {"vocal_lead", {m::PathKind::VoiceSmash}},
        {"bass", {m::PathKind::BassSub, m::PathKind::BassGrit}},
        {"guitar_base", {m::PathKind::GuitarSub, m::PathKind::GuitarPunch, m::PathKind::GuitarPresence,
                         m::PathKind::GuitarBody}},
        {"snare", {m::PathKind::SnarePunch, m::PathKind::SnareVerb}},
        {"drum_bus", {m::PathKind::DrumSmash}},
    };
    for (const Profile& p : profiles) {
        for (bool eco : {false, true}) {
            m::PathRunner r;
            if (!runner_for(p.kinds, eco, r)) return 1;
            print(std::string("Track Modern ") + p.name + (eco ? " (eco)" : "") + ", class C",
                  measure(x, [&](const float* const* in, float* const* out) {
                      run_track(in, out);
                      r.process(in, out, kBlock);
                  }));
        }
    }
    return 0;
}
