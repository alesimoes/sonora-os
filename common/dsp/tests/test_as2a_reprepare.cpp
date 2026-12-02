// SPDX-License-Identifier: GPL-3.0-or-later
//
// prepare() again, at another rate and block size, leaves the AS-2A audio
// path and side chain exactly as a fresh instance prepared with those
// values: a host's setupProcessing() on a running instance re-prepares it
// (native_format_setup_vst3_as2a compared the two and found a difference).
// Sample for sample, at every factor.
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "as2a_util.h"
#include "check.h"
#include "sonora/dsp/as2a_sidechain.h"

namespace {

using sonora::dsp::As2aAudioPath;
using sonora::dsp::As2aSideChain;

std::vector<float> noise(int n, double rms, unsigned seed) {
    std::mt19937 g(seed);
    std::normal_distribution<double> d(0.0, rms);
    std::vector<float> x(static_cast<std::size_t>(n));
    for (float& v : x) v = static_cast<float>(d(g));
    return x;
}

bool same(const std::vector<float>& a, const std::vector<float>& b, const char* what) {
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] != b[i]) {
            std::fprintf(stderr, "%s: differs at %zu: %.9g, want %.9g\n", what, i, a[i], b[i]);
            return false;
        }
    }
    return true;
}

int test_audio_path() {
    const std::vector<float> loud = noise(4096, 2.0, 3), quiet = noise(2048, 1e-3, 4);
    for (unsigned f : {1u, 4u, 8u}) {
        As2aAudioPath again, fresh;
        CHECK(again.prepare(48000.0, f, 256));
        again.set_output_gain_db(9.0f);
        again.set_limit_closed(false);
        std::vector<float> y(loud.size());
        again.process(loud.data(), y.data(), static_cast<int>(loud.size()), nullptr, nullptr);
        CHECK(again.prepare(44100.0, f, 128));
        CHECK(fresh.prepare(44100.0, f, 128));
        CHECK(again.latency() == fresh.latency());
        CHECK(again.input_trim() == fresh.input_trim());
        // The controls the host sets after prepare(), the same on both.
        for (As2aAudioPath* p : {&again, &fresh}) {
            p->set_output_gain_db(-3.0f);
            p->set_limit_closed(true);
            p->snap_controls();
        }
        std::vector<float> a(quiet.size()), b(quiet.size());
        again.process(quiet.data(), a.data(), static_cast<int>(quiet.size()), nullptr, nullptr);
        fresh.process(quiet.data(), b.data(), static_cast<int>(quiet.size()), nullptr, nullptr);
        CHECK(same(a, b, "audio path after prepare()"));
    }
    return 0;
}

int test_side_chain() {
    const std::vector<float> loud = noise(4096, 0.5, 5), quiet = noise(2048, 1e-3, 6);
    As2aSideChain again, fresh;
    again.prepare(48000.0, 64, {});
    again.set_peak_reduction(0.9f);
    again.set_hp_150(true);
    std::vector<float> s(loud.size());
    again.process(loud.data(), s.data(), static_cast<int>(loud.size()), nullptr, nullptr);
    again.prepare(44100.0, 64, {});
    fresh.prepare(44100.0, 64, {});
    for (As2aSideChain* p : {&again, &fresh}) {
        p->set_peak_reduction(0.7f);
        p->set_hp_150(false);
        p->set_limit_closed(true);
        p->reset();
    }
    std::vector<float> a(quiet.size()), b(quiet.size());
    again.process(quiet.data(), a.data(), static_cast<int>(quiet.size()), nullptr, nullptr);
    fresh.process(quiet.data(), b.data(), static_cast<int>(quiet.size()), nullptr, nullptr);
    CHECK(same(a, b, "side chain after prepare()"));
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    failed += test_audio_path();
    failed += test_side_chain();
    if (failed != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    std::printf("as2a_reprepare: all checks passed\n");
    return 0;
}
