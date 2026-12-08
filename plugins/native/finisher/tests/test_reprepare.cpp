// SPDX-License-Identifier: GPL-3.0-or-later
//
// The processors forget: what a host's bundle driver checks (options:set,
// setupProcessing while active, a second instance from saved state), held
// here at the processor so a failure names the stage.
//   1. prepare() again, at another rate and block, after a loud burst:
//      the output equals a fresh instance prepared the same way;
//   2. reset() after a loud burst: the output equals a fresh instance.
//   3. values set before the first block (state restore) are where the
//      instance starts: the same output as values set before prepare().
// Both variants, mono and stereo, the driver's own stimulus (a sine
// restarted every block, as driver_block.h writes it).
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

using Chans = std::vector<std::vector<float>>;

// `blocks` blocks of `block` frames of the driver's tone at `gain`.
Chans run(Processor& p, std::uint32_t channels, std::uint32_t block, int blocks, float gain) {
    Chans y(channels);
    std::vector<std::vector<float>> in(channels, std::vector<float>(block)), out = in;
    for (std::uint32_t c = 0; c < channels; ++c)
        for (std::uint32_t i = 0; i < block; ++i)
            in[c][i] = (c & 1 ? -0.5f * gain : gain) * std::sin(0.01f * static_cast<float>(i));
    const Transport tr;
    for (int b = 0; b < blocks; ++b) {
        const float* ip[2] = {in[0].data(), in[channels - 1].data()};
        float* op[2] = {out[0].data(), out[channels - 1].data()};
        p.process(AudioBuffers{ip, op, nullptr, channels, 0, block}, nullptr, 0, tr);
        for (std::uint32_t c = 0; c < channels; ++c) y[c].insert(y[c].end(), out[c].begin(), out[c].end());
    }
    return y;
}

int first_difference(const Chans& a, const Chans& b, const char* what) {
    for (std::size_t c = 0; c < a.size(); ++c)
        for (std::size_t i = 0; i < a[c].size(); ++i)
            if (a[c][i] != b[c][i]) {
                std::printf("%s: channel %zu sample %zu: %.9g, fresh %.9g\n", what, c, i, a[c][i], b[c][i]);
                return 1;
            }
    return 0;
}

// The bundle tests' state: Amount at 100 %, a profile other than the
// default, Target on File with a file loaded (a steep tilt, far from the
// profile). The restore then moves the target from the profile's shape to
// the file's; an instance that glided there instead of jumping sounded
// unlike one prepared with the same values. File with no file is the
// profile itself (test_target_file) and could no longer show that.
std::string g_target_file;

void set_state(Processor& p) {
    std::string error;
    if (!p.files()->load(0, g_target_file, error)) std::printf("target file: %s\n", error.c_str());
    p.set_param(1, 100.0f);
    p.set_param(10, 3.0f);
    p.set_param(9, 1.0f);
}

std::unique_ptr<Processor> make(fin::Variant v) {
    auto p = fin::make_processor(v);
    set_state(*p);
    return p;
}

// As a format adapter starts one: prepared on the defaults, the restored
// values handed over by set_param() before the first block. Those are where
// the instance starts, never a glide from the defaults.
std::unique_ptr<Processor> make_restored(fin::Variant v, double rate, std::uint32_t max_frames,
                                         std::uint32_t channels) {
    auto p = fin::make_processor(v);
    if (!p->prepare(rate, max_frames, channels)) return nullptr;
    set_state(*p);
    return p;
}

int test_variant(fin::Variant v, std::uint32_t channels) {
    const char* name = v == fin::Variant::Master ? "master" : "track";
    {
        auto moved = make(v);
        CHECK(moved->prepare(48000.0, 256, channels));
        run(*moved, channels, 256, 64, 0.9f);
        CHECK(moved->prepare(44100.0, 256, channels));
        const Chans after = run(*moved, channels, 256, 64, 0.25f);
        // The fresh one is told a shorter block than the host then runs
        // (an LV2 nominal length): the base cuts each block in chunks.
        auto fresh = make_restored(v, 44100.0, 64, channels);
        CHECK(fresh != nullptr);
        const Chans want = run(*fresh, channels, 256, 64, 0.25f);
        std::printf("%s, %u ch, prepare again: ", name, channels);
        const int d = first_difference(after, want, "differs");
        if (d == 0) std::printf("same\n");
        CHECK(d == 0);
    }
    {
        auto used = make(v);
        CHECK(used->prepare(48000.0, 256, channels));
        run(*used, channels, 256, 64, 0.9f);
        used->reset();
        const Chans after = run(*used, channels, 256, 32, 0.25f);
        auto fresh = make(v);
        CHECK(fresh->prepare(48000.0, 256, channels));
        const Chans want = run(*fresh, channels, 256, 32, 0.25f);
        std::printf("%s, %u ch, reset: ", name, channels);
        const int d = first_difference(after, want, "differs");
        if (d == 0) std::printf("same\n");
        CHECK(d == 0);
    }
    return 0;
}

}  // namespace

int main() {
    g_target_file = fin_test::write_tilted_target("reprepare");
    int r = 0;
    for (fin::Variant v : {fin::Variant::Master, fin::Variant::Track})
        for (std::uint32_t ch : {2u, 1u}) r |= test_variant(v, ch);
    std::remove(g_target_file.c_str());
    if (r == 0) std::printf("test_native_finisher_reprepare: pass\n");
    return r;
}
