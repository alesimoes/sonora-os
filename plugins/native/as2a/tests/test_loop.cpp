// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loop between the audio path and the side chain (as2a.h): the plugin
// solves it in 16-sample sub-blocks, holding the photocell's resistance for
// one sub-block. The reference here closes it one sample at a time, the way
// the circuit does (the shunt of sample i is the side chain's answer to
// sample i - 1), straight on the dsp classes. The plugin's output must
// follow the reference's level within a tolerance across a loud burst and
// the release after it.
#include <algorithm>

#include "sonora/dsp/as2a_audio.h"
#include "sonora/dsp/as2a_sidechain.h"
#include "test_util.h"

using namespace as2a_test;
namespace m = sonora::measure;

namespace {

std::vector<float> per_sample_reference(const std::vector<float>& x, float pr_percent, bool limit_closed) {
    sonora::dsp::As2aAudioPath path;
    sonora::dsp::As2aSideChain sc;
    path.prepare(kFs, 1, 1);
    path.set_limit_closed(limit_closed);
    path.set_output_gain_db(0.0f);
    sc.prepare(kFs, 1);
    sc.set_peak_reduction(pr_percent * 0.01f);
    sc.set_limit_closed(limit_closed);
    sc.reset();  // the pot lands on its target, as the plugin's prepare does
    path.reset();
    std::vector<float> y(x.size());
    float shunt = sonora::dsp::As2aCellState{}.shunt_ohms;
    for (std::size_t i = 0; i < x.size(); ++i) {
        float node_a = 0.0f;
        path.process(&x[i], &y[i], 1, &shunt, &node_a);
        sc.process(&node_a, &shunt, 1, nullptr, nullptr);
    }
    return y;
}

// RMS in dB per window of `win` samples.
std::vector<double> windows_db(const std::vector<float>& v, std::size_t win) {
    std::vector<double> r;
    for (std::size_t i = 0; i + win <= v.size(); i += win) r.push_back(m::to_db(m::rms(v, i, i + win)));
    return r;
}

void sub_blocks_follow_the_per_sample_loop(bool limit_closed, float pr) {
    // A loud burst, then a quiet tail in which the cell releases.
    const Chans burst = m::sine(kFs, 1000.0, -6.0, 1.0, 1);
    const Chans tail = m::sine(kFs, 1000.0, -30.0, 1.5, 1);
    const Chans x = m::concat({burst, tail});
    const std::vector<float> ref = per_sample_reference(x[0], pr, limit_closed);
    auto p = make({{"peak_reduction", pr}, {"mode", limit_closed ? 0.0f : 1.0f}}, 1);
    const Chans y = run(*p, x);
    const std::vector<double> a = windows_db(y[0], 4800), b = windows_db(ref, 4800);
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) worst = std::fmax(worst, std::fabs(a[i] - b[i]));
    expect(worst < 0.5, std::string("plugin against per-sample reference, 100 ms windows, ") +
                            (limit_closed ? "compress" : "limit") + ": worst " + num(worst) + " dB");
    // The reference must actually be reducing, or the comparison says nothing.
    // The burst alone is -9 dBFS rms at unity; the reference must be below it.
    expect(b.size() > 9 && b[9] < -10.0, "the reference reduces the burst (" + num(b[9]) + " dBFS rms)");
}

void steady_state_reduction() {
    const Chans x = m::sine(kFs, 1000.0, -12.0, 4.0, 1);
    const std::vector<float> ref = per_sample_reference(x[0], 100.0f, true);
    auto p = make({{"peak_reduction", 100.0f}}, 1);
    const Chans y = run(*p, x);
    const double a = tail_rms_db(y[0]), b = tail_rms_db(ref);
    expect(std::fabs(a - b) < 0.3, "steady reduction: plugin " + num(a) + " dBFS, per-sample " + num(b) + " dBFS");
    // And it is a reduction: the dark circuit passes the tone at unity.
    expect(b < tail_rms_db(x[0]) - 1.0, "the loop is closed in the reference (it reduces by more than 1 dB)");
}

}  // namespace

int main() {
    steady_state_reduction();
    sub_blocks_follow_the_per_sample_loop(true, 100.0f);
    sub_blocks_follow_the_per_sample_loop(false, 100.0f);
    if (failures() == 0) std::printf("native_as2a_loop: all checks passed\n");
    return failures() == 0 ? 0 : 1;
}
