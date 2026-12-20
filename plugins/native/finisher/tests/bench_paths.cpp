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
#include <cstring>
#include <string>
#include <vector>

#include "path_fixture.h"
#include "sonora/finisher/modern/macros.h"
#include "sonora/finisher/modern/path_factory_native.h"
#include "sonora/finisher/modern/path_kinds.h"
#include "sonora/finisher/processor.h"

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

}  // namespace

int main(int argc, char** argv) {
    const bool smoke = argc > 1 && std::strcmp(argv[1], "--smoke") == 0;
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
