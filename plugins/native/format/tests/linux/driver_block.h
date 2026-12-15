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

    // --burst-tone: the continuous tone drive() set up (gain 0 = the default
    // burst). The phase moves on by a block before each run after the first.
    float tone_gain = 0.0f;
    double tone_phase = 0.0;
    bool tone_fresh = false;
    void fill_tone() {
        constexpr double kTwoPi = 6.283185307179586;
        for (std::size_t c = 0; c < in.size(); ++c) {
            const float g = c & 1 ? -kOddChannel * tone_gain : tone_gain;
            for (std::size_t i = 0; i < in[c].size(); ++i)
                in[c][i] = g * static_cast<float>(std::sin(kTwoPi * g_burst_tone_hz * (tone_phase + static_cast<double>(i)) / 48000.0));
        }
    }
    // `ran`: the frames the previous run consumed, which may be fewer than
    // the block holds (a VST3 block sized for the larger of two setups).
    void step_tone(std::size_t ran) {
        if (tone_gain == 0.0f) return;
        if (tone_fresh) {
            tone_fresh = false;
            return;
        }
        tone_phase += static_cast<double>(ran);
        fill_tone();
    }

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
        // With --burst-tone, drive(kQuiet) feeds the tone; a fresh instance
        // that is never driven must hear the same, or the reset proofs
        // compare a tone against the default burst.
        if (g_burst_tone_hz > 0.0) {
            tone_gain = 0.25f;
            tone_fresh = true;
            fill_tone();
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
        step_tone(static_cast<std::size_t>(frames));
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
    b.tone_gain = 0.0f;
    if (g_burst_tone_hz > 0.0 && gain != 0.0f) {
        b.tone_gain = gain;
        b.tone_phase = 0.0;
        b.tone_fresh = true;
        b.fill_tone();
        return;
    }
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

// The default burst is untouched without --burst-tone, and --burst-tone
// carries its phase across blocks. Needs no bundle.
inline int burst_selftest() {
    int bad = 0;
    Block b(256, 2, 2);
    drive(b, kLoud);
    for (std::size_t c = 0; c < 2; ++c)
        for (std::size_t i = 0; i < 256; ++i) {
            const float want = (c & 1 ? -Block::kOddChannel * kLoud : kLoud) * std::sin(0.01f * static_cast<float>(i));
            bad += b.in[c][i] != want;
        }
    const std::vector<float> first = b.in[0];
    b.step_tone(256);
    b.step_tone(256);
    bad += b.in[0] != first;  // the default burst is the same block every time
    g_burst_tone_hz = 82.0;
    drive(b, kLoud);
    const float a255 = b.in[0][255];
    b.step_tone(256);  // the first run uses the block as drive() left it
    bad += b.in[0][255] != a255;
    b.step_tone(256);
    const double want0 = kLoud * std::sin(6.283185307179586 * 82.0 * 256.0 / 48000.0);
    bad += std::fabs(b.in[0][0] - want0) > 1e-5;  // block 2 starts where block 1 ended
    g_burst_tone_hz = 0.0;
    if (bad != 0) std::fprintf(stderr, "burst selftest: %d mismatches\n", bad);
    return bad == 0 ? 0 : 1;
}

// 128 blocks of 256 at 48 kHz, 0.68 s: longer than the delay's longest
// default time (500 ms), so its line is full of the burst at the change and
// an echo not cleared is heard at once, inside the short window compared
// after it. With 8 blocks the echo came after the window and a missing
// reset passed for the delay.
constexpr int kBurst = 128;
constexpr int kAfterChange = 16;

}  // namespace bundle_driver
