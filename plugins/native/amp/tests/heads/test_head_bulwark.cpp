// SPDX-License-Identifier: GPL-3.0-or-later
//
// Bulwark's voicing (src/heads/bulwark.cpp): what each switch changes, that
// every control of its panel changes the sound and no other does, and that its
// latency is the measured one. How it sounds: test_head_bulwark_sound.cpp.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "../../src/heads/head_engine.h"
#include "../../src/heads/head_rig.h"

namespace {

using namespace sonora::native;
using namespace sonora::native::amp;

int failures = 0;

void check(bool ok, const std::string& what) {
    if (ok) return;
    std::printf("FAIL %s\n", what.c_str());
    ++failures;
}

HeadSpec head(std::uint32_t channel, bool boost = false, bool half = false) {
    HeadSwitches s;
    s.channel = channel;
    s.boost = boost;
    s.half_power = half;
    return bulwark(s);
}

void switches() {
    for (std::uint32_t ch = 0; ch < 3; ++ch) {
        const HeadSpec h = head(ch, true);
        const std::string where = "channel " + std::to_string(ch);
        check(h.cells == 0 && h.cascade.on && !h.empty(), where + ": a cascade");
        check(h.cascade.voicing.stages == (ch == 0 ? 2u : 5u), where + ": stages");
        check(head(ch).cascade.voicing.stages == (ch == 0 ? 2u : 4u), where + ": boost on rhythm and lead only");
    }
    const auto drive = [](std::uint32_t ch) { return head(ch).cascade.voicing.gain_at_noon; };
    check(head(7).cascade.voicing.snub_hz == head(2).cascade.voicing.snub_hz && drive(7) == drive(2),
          "a channel past the last");
    check(drive(1) != drive(2), "rhythm and lead differ");
    check(head(1).cascade.voicing.power.r_plate_to_plate > head(1, false, true).cascade.voicing.power.r_plate_to_plate,
          "half power");
}

std::vector<float> noise(std::size_t frames) {
    std::vector<float> x(frames);
    std::uint32_t s = 1;
    for (float& v : x) {
        s = s * 1664525u + 1013904223u;
        v = 0.1f * (static_cast<float>(s >> 8) / 8388608.0f - 1.0f);
    }
    return x;
}

std::vector<float> play(const HeadSpec& spec, const HeadKnobs& k, std::vector<float> x, double rate,
                        std::uint32_t* latency = nullptr) {
    HeadEngine e;
    HeadSpec loaded = spec;
    loaded.power.load = {};
    loaded.power.load.nominal_ohms = sonora::dsp::assumed(16);
    check(e.prepare(loaded, HeadQuality::Eco, rate, 1), std::string("prepare: ") + e.error());
    e.set_knobs(k, true);
    e.reset();
    for (std::size_t p = 0; p + HeadEngine::kChunk <= x.size(); p += HeadEngine::kChunk) {
        float* io[2] = {x.data() + p, nullptr};
        e.process(io, HeadEngine::kChunk);
    }
    if (latency != nullptr) *latency = e.latency();
    return x;
}

void every_control_is_heard() {
    using K = HeadKnob;
    const std::set<K> want[3] = {
        {K::Gain, K::Bass, K::Middle, K::Treble, K::Master, K::Presence, K::Depth},
        {K::Gain2, K::Bass2, K::Middle2, K::Treble2, K::Master2, K::Presence, K::Depth},
        {K::Gain3, K::Bass2, K::Middle2, K::Treble2, K::Master3, K::Presence, K::Depth},
    };
    const std::vector<float> x = noise(1024);
    for (std::uint32_t ch = 0; ch < 3; ++ch)
        for (std::uint32_t i = 0; i < kHeadKnobCount; ++i) {
            HeadKnobs low, high;
            low.pos[i] = 0.2;
            high.pos[i] = 0.8;
            const bool heard = play(head(ch), low, x, 48000.0) != play(head(ch), high, x, 48000.0);
            check(heard == (want[ch].count(static_cast<K>(i)) != 0),
                  "channel " + std::to_string(ch) + ": knob " + std::to_string(i) + (heard ? " heard" : " not heard"));
        }
}

// A click comes out where the reported latency says, within the filters' own
// group delay (200 us, as the voices' test), at every rate and channel.
void latency_is_reported() {
    for (double rate : {44100.0, 48000.0, 96000.0})
        for (std::uint32_t ch = 0; ch < 3; ++ch) {
            std::vector<float> x(2048, 0.0f);
            x[256] = 1e-3f;
            std::uint32_t latency = 0;
            const std::vector<float> y = play(head(ch), HeadKnobs{}, x, rate, &latency);
            std::size_t first = 0;
            float peak = 0.0f;
            for (float v : y) peak = std::fmax(peak, std::fabs(v));
            while (first < y.size() && std::fabs(y[first]) < 0.5f * peak) ++first;
            const long off = static_cast<long>(first) - 256 - static_cast<long>(latency);
            check(off >= -1 && off <= static_cast<long>(200e-6 * rate), "channel " + std::to_string(ch) + " at " + std::to_string(rate) +
                                             ": click " + std::to_string(off) + " samples from the latency");
        }
}

// One channel plays both inputs while they are the same; when they part, the
// right one must go on from all of the shared one's state.
void channels_part_without_a_seam() {
    const std::vector<float> x = noise(4096);
    std::vector<float> l = x, r = x, alone = x;
    for (std::size_t i = 2048; i < r.size(); ++i) r[i] = alone[i] = 0.5f * x[i];
    HeadSpec spec = head(2, true);
    spec.power.load.nominal_ohms = sonora::dsp::assumed(16);
    HeadEngine two, one;
    check(two.prepare(spec, HeadQuality::Eco, 48000.0, 2) && one.prepare(spec, HeadQuality::Eco, 48000.0, 1),
          "parting: prepare");
    two.set_knobs(HeadKnobs{}, true);
    one.set_knobs(HeadKnobs{}, true);
    two.reset();
    one.reset();
    for (std::size_t p = 0; p + HeadEngine::kChunk <= x.size(); p += HeadEngine::kChunk) {
        float* a[2] = {l.data() + p, r.data() + p};
        float* b[2] = {alone.data() + p, nullptr};
        two.process(a, HeadEngine::kChunk);
        one.process(b, HeadEngine::kChunk);
    }
    // The input stage is per channel and was not shared, so this is exact.
    check(r == alone, "parting: the right channel is what it would be alone");
}

}  // namespace

int main() {
    channels_part_without_a_seam();
    switches();
    every_control_is_heard();
    latency_is_reported();
    std::printf("%d failures\n", failures);
    return failures == 0 ? 0 : 1;
}
