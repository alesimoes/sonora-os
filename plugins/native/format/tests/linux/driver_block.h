// SPDX-License-Identifier: GPL-3.0-or-later
//
// The buffers every scenario renders through, and the comparisons that
// prove a reset: the same render as a fresh instance, after a burst that
// left state.
#pragma once

#include "driver_vst3.h"

namespace bundle_driver {

// `inputs` input and `outputs` output buffers, `frames` long, and a VST3
// process call over the first `vst3_channels` of each (the main buses).
struct Block {
    std::vector<std::vector<float>> in, out;
    std::vector<float*> ins, outs;
    v3_audio_bus_buffers in_bus{};
    v3_audio_bus_buffers out_bus{};
    Changes out_changes{&kChangesVt, nullptr, 0};

    // The odd channels are inverted, so a swapped or summed pair shows, and
    // at half the level, so the pair's sum is not silence: with equal levels
    // a processor that works on the sum of its channels (a mono amplifier
    // model in a stereo bundle, a mid/side stage) heard nothing, and every
    // scenario that needs the signal to leave state proved nothing for it.
    static constexpr float kOddChannel = 0.5f;

    Block(int32_t frames, int32_t inputs, int32_t outputs)
        : in(static_cast<std::size_t>(inputs), std::vector<float>(static_cast<std::size_t>(frames))),
          out(static_cast<std::size_t>(outputs), std::vector<float>(static_cast<std::size_t>(frames), 7.0f)) {
        for (std::size_t c = 0; c < in.size(); ++c) {
            for (int32_t i = 0; i < frames; ++i)
                in[c][static_cast<std::size_t>(i)] =
                    (c & 1 ? -kOddChannel * 0.25f : 0.25f) * std::sin(0.01f * static_cast<float>(i));
            ins.push_back(in[c].data());
        }
        for (auto& o : out) outs.push_back(o.data());
        in_bus.num_channels = outputs;
        in_bus.channel_buffers_32 = ins.data();
        out_bus.num_channels = outputs;
        out_bus.channel_buffers_32 = outs.data();
    }
    // A VST3 block: main buses only, as wide as the plugin's.
    Block(int32_t frames, const struct Vst3& p);

    v3_result run(Vst3& p, int32_t frames, Changes* params) {
        v3_process_data d{};
        d.process_mode = V3_REALTIME;
        d.symbolic_sample_size = V3_SAMPLE_32;
        d.nframes = frames;
        d.num_input_buses = 1;
        d.num_output_buses = 1;
        d.inputs = &in_bus;
        d.outputs = &out_bus;
        d.input_params = reinterpret_cast<v3_param_changes**>(params);
        d.output_params = reinterpret_cast<v3_param_changes**>(&out_changes);
        return v3_cpp_obj(p.proc)->process(p.proc, &d);
    }

    bool finite() const {
        for (const auto& o : out) {
            for (float v : o) {
                if (!std::isfinite(v)) return false;
            }
        }
        return true;
    }
};

inline Block::Block(int32_t frames, const Vst3& p) : Block(frames, p.channels, p.channels) {}

// Block's input at another level. kQuiet is Block's own, so an instance fed
// nothing else hears exactly what a fresh one hears; kLoud is the burst whose
// tail (a delay line, a reverb, an envelope, a filter's memory) the options
// and setup scenarios expect a reset to clear.
constexpr float kQuiet = 0.25f;
constexpr float kLoud = 0.9f;
inline void drive(Block& b, float gain) {
    for (std::size_t c = 0; c < b.in.size(); ++c) {
        for (std::size_t i = 0; i < b.in[c].size(); ++i)
            b.in[c][i] = (c & 1 ? -Block::kOddChannel * gain : gain) * std::sin(0.01f * static_cast<float>(i));
    }
}

// Bit for bit, and finite. Says where the first difference is.
inline bool same_render(const std::vector<float>& got, const std::vector<float>& want, const char* what) {
    if (got.empty() || got.size() != want.size()) {
        std::fprintf(stderr, "%s: %zu values rendered, want %zu\n", what, got.size(), want.size());
        return false;
    }
    for (std::size_t i = 0; i < got.size(); ++i) {
        if (std::isfinite(got[i]) && got[i] == want[i]) continue;
        std::fprintf(stderr, "%s: differs from a fresh instance at value %zu: %.9g, want %.9g\n", what, i,
                     static_cast<double>(got[i]), static_cast<double>(want[i]));
        return false;
    }
    return true;
}

// The burst left state that a fresh instance does not have: without this a
// comparison with a fresh instance proves nothing about reset().
inline bool carries_state(const std::vector<float>& kept, const std::vector<float>& fresh, const char* what) {
    // --memoryless 1: the bundle's default sound has no signal memory (the
    // cabinet with no response loaded is a unit impulse), so a burst leaves
    // nothing for a reset to clear and the comparison cannot show one. The
    // processor's own suite tests reset() with a response loaded.
    if (g_memoryless) return !kept.empty() && kept.size() == fresh.size();
    std::size_t differ = 0;
    for (std::size_t i = 0; i < kept.size() && i < fresh.size(); ++i) differ += kept[i] != fresh[i];
    std::printf("%s: %zu of %zu value(s) differ from a fresh instance without a reset\n", what, differ,
                fresh.size());
    return !kept.empty() && kept.size() == fresh.size() && differ > 0;
}

// 128 blocks of 256 at 48 kHz, 0.68 s: longer than the delay's longest
// default time (500 ms), so its line is full of the burst at the change and
// an echo not cleared is heard at once, inside the short window compared
// after it. With 8 blocks the echo came after the window and a missing
// reset passed for the delay.
constexpr int kBurst = 128;
constexpr int kAfterChange = 16;

}  // namespace bundle_driver
