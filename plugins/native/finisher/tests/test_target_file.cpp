// SPDX-License-Identifier: GPL-3.0-or-later
//
// Target on File with no file loaded steers to the chosen profile (owner
// report, 2026-12-08: a session saved on File with an empty slot was held
// on the slot's neutral pink shape, not on its profile's curve).
//   1. a fresh instance on File, no file, sounds exactly like one on Profile;
//   2. a live instance switched from Profile to File mid-run, no file, does
//      too: no glide toward another shape;
//   3. a file loaded and then cleared (load("")) before the first block is
//      the profile again, bit for bit;
//   4. the positive case: a loaded file on File is steered to, and differs
//      from the profile (so cases 1-3 are not met by ignoring the target).
// Both variants, stereo, every profile index the test reaches cheaply
// (the Master's Rock, the session's choice, and the first).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "fin_target_file.h"
#include "sonora/finisher/processor.h"
#include "sonora/native/processor.h"

using namespace sonora::native;
namespace fin = sonora::finisher;

namespace {

constexpr std::uint32_t kDepth = 1, kTarget = 9, kProfile = 10;  // descriptor order
constexpr std::uint32_t kBlock = 256;
constexpr double kPi = 3.14159265358979323846;
constexpr int kBlocks = 600;  // 3.2 s at 48 kHz: past the corrector's first decisions

using Chans = std::vector<std::vector<float>>;

// A dark programme (more low end than any profile asks): the File and the
// Profile targets then want different corrections, so the test can fail.
float programme(std::uint64_t n, std::uint32_t c) {
    const double t = static_cast<double>(n) / 48000.0;
    return static_cast<float>(0.4 * std::sin(2.0 * kPi * 70.0 * t + c) + 0.05 * std::sin(2.0 * kPi * 1500.0 * t) +
                              0.02 * std::sin(2.0 * kPi * 6000.0 * t + 0.5 * c));
}

// `file`: loaded into the slot before prepare(); `clear`: then unloaded.
std::unique_ptr<Processor> make(fin::Variant v, float target, float profile, const std::string& file = {},
                                bool clear = false) {
    auto p = fin::make_processor(v);
    std::string error;
    if (!file.empty() && !p->files()->load(0, file, error)) return nullptr;
    if (clear && !p->files()->load(0, "", error)) return nullptr;
    p->set_param(kDepth, 100.0f);
    p->set_param(kProfile, profile);
    p->set_param(kTarget, target);
    if (!p->prepare(48000.0, kBlock, 2)) return nullptr;
    return p;
}

// `switch_at` >= 0: Target goes to File before that block.
Chans run(Processor& p, int switch_at) {
    Chans y(2);
    std::vector<float> in[2] = {std::vector<float>(kBlock), std::vector<float>(kBlock)};
    std::vector<float> out[2] = {in[0], in[1]};
    const Transport tr;
    std::uint64_t n = 0;
    for (int b = 0; b < kBlocks; ++b) {
        if (b == switch_at) p.set_param(kTarget, 1.0f);
        for (std::uint32_t c = 0; c < 2; ++c)
            for (std::uint32_t i = 0; i < kBlock; ++i) in[c][i] = programme(n + i, c);
        n += kBlock;
        const float* ip[2] = {in[0].data(), in[1].data()};
        float* op[2] = {out[0].data(), out[1].data()};
        p.process(AudioBuffers{ip, op, nullptr, 2, 0, kBlock}, nullptr, 0, tr);
        for (std::uint32_t c = 0; c < 2; ++c) y[c].insert(y[c].end(), out[c].begin(), out[c].end());
    }
    return y;
}

double worst_db(const Chans& a, const Chans& b) {
    double worst = 0.0;
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = 0; i < a[c].size(); ++i) worst = std::fmax(worst, std::fabs(a[c][i] - b[c][i]));
    return worst > 0.0 ? 20.0 * std::log10(worst) : -999.0;
}

int test(fin::Variant v, float profile, const std::string& file) {
    const char* name = v == fin::Variant::Master ? "master" : "track";
    auto on_profile = make(v, 0.0f, profile);
    auto on_file = make(v, 1.0f, profile);
    auto switched = make(v, 0.0f, profile);
    CHECK(on_profile && on_file && switched);
    const Chans want = run(*on_profile, -1);
    const double fresh = worst_db(run(*on_file, -1), want);
    const double live = worst_db(run(*switched, kBlocks / 2), want);
    std::printf("%s profile %.0f: File with no file vs Profile, worst difference fresh %.1f dBFS, live %.1f dBFS\n",
                name, profile, fresh, live);
    auto cleared = make(v, 1.0f, profile, file, true);
    auto loaded = make(v, 1.0f, profile, file);
    CHECK(cleared && loaded);
    const double after_clear = worst_db(run(*cleared, -1), want);
    const double with_file = worst_db(run(*loaded, -1), want);
    std::printf("%s profile %.0f: file loaded then cleared %.1f dBFS; file loaded %.1f dBFS\n", name, profile,
                after_clear, with_file);
    // Bit for bit: the same profile and the same values give the same output.
    CHECK(fresh == -999.0);
    CHECK(live == -999.0);
    CHECK(after_clear == -999.0);
    // The tilt is 24 dB across the band: steering to it moves the output
    // far more than this (measured -25 dBFS and louder against a profile).
    CHECK(with_file > -60.0);
    return 0;
}

}  // namespace

int main() {
    const std::string file = fin_test::write_tilted_target("target_file");
    int r = 0;
    for (float profile : {0.0f, 5.0f}) r |= test(fin::Variant::Master, profile, file);
    r |= test(fin::Variant::Track, 3.0f, file);
    std::remove(file.c_str());
    if (r == 0) std::printf("test_native_finisher_target_file: pass\n");
    return r;
}
