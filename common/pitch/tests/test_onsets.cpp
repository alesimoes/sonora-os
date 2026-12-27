// SPDX-License-Identifier: GPL-3.0-or-later
// The note starts of a reference track (ADR-0398 section 4).
#include <cmath>
#include <vector>

#include "sonora/pitch/onsets.h"
#include "synth.h"

using namespace sonora::pitch;

namespace {

constexpr uint32_t kRate = 48000;

int test_plucks_are_found() {
    const std::vector<double> at{0.25, 0.75, 1.10, 1.60};
    std::vector<float> x = pitchtest::noise(2.0, kRate, 0.0005);
    for (const double t0 : at) {
        for (std::size_t i = std::size_t(t0 * kRate); i < x.size(); ++i) {
            const double t = double(i) / kRate - t0;
            x[i] += float(0.4 * std::exp(-t / 0.12) * std::sin(2.0 * pitchtest::kPi * 196.0 * t));
        }
    }
    const std::vector<uint64_t> found = find_onsets(x, kRate);
    CHECK(found.size() == at.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        CHECK(std::fabs(double(found[i]) / kRate - at[i]) < 0.010);
    }
    return 0;
}

int test_a_held_note_is_one_onset() {
    const std::vector<float> x =
        pitchtest::tone(2.0, kRate, [](double t) { return 30.0 * std::sin(2.0 * pitchtest::kPi * 5.5 * t); },
                        0.4, [](double t) { return t > 0.5; });
    CHECK(find_onsets(x, kRate).size() == 1);
    return 0;
}

int test_silence() {
    CHECK(find_onsets(std::vector<float>(kRate, 0.0f), kRate).empty());
    CHECK(find_onsets({}, kRate).empty() && find_onsets({0.5f}, 0).empty());
    return 0;
}

}  // namespace

int main() {
    if (int r = test_plucks_are_found()) return r;
    if (int r = test_a_held_note_is_one_onset()) return r;
    if (int r = test_silence()) return r;
    std::printf("pitch_onsets: ok\n");
    return 0;
}
