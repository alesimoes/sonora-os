// SPDX-License-Identifier: GPL-3.0-or-later
//
// The launcher's voices (ADR-0224 section 1): a start and a stop land on the
// frame the transition names whatever the block size, a loop wraps at the
// cell length, a re-trigger hands over with no edge, a source frame the
// reader lacks is silence and a counted underrun, and 8000 blocks of
// starts, stops and renders reach the heap zero times.
#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include "sonora/launch_voice_mixer.h"

namespace {

using namespace playback_test;
using sonora::LaunchClipReader;
using sonora::LaunchVoiceClip;
using sonora::LaunchVoiceConfig;
using sonora::LaunchVoiceMixer;

constexpr std::uint32_t kChannels = 2;
constexpr std::int64_t kSourceFrames = 20000;

// Stands in for the disk reader's pool: spans end at chunk edges, as the
// pool's buffers do, and [miss_from, miss_to) is not resident.
class FakeReader : public LaunchClipReader {
public:
    explicit FakeReader(bool dc) : data_(kChannels * kSourceFrames) {
        for (std::uint32_t c = 0; c < kChannels; ++c)
            for (std::int64_t f = 0; f < kSourceFrames; ++f)
                data_[c * kSourceFrames + f] = dc ? 1.0f : source_value(0, c, f);
    }

    Span read(std::uint32_t, std::uint64_t, std::uint32_t channel, std::int64_t frame,
              std::uint32_t max_frames) noexcept SONORA_RT override {
        const std::int64_t to_edge = kChunk - frame % kChunk;
        const std::uint32_t n = static_cast<std::uint32_t>(
            to_edge < static_cast<std::int64_t>(max_frames) ? to_edge : max_frames);
        Span s;
        s.frames = n;
        if (frame >= miss_from && frame < miss_to) return s;
        s.data = &data_[channel * kSourceFrames + frame];
        return s;
    }

    static constexpr std::int64_t kChunk = 100;
    std::int64_t miss_from = 0;
    std::int64_t miss_to = 0;

private:
    std::vector<float> data_;
};

LaunchVoiceClip clip_at(std::int64_t offset, std::int64_t loop, float gain_db = 0.0f) {
    LaunchVoiceClip c;
    c.clip = 7;
    c.source_offset = offset;
    c.loop_frames = loop;
    c.gain_db = gain_db;
    return c;
}

// One transition at an absolute frame; stop when clip.loop_frames is 0.
struct Cue {
    std::int64_t frame;
    LaunchVoiceClip clip;
};

struct Played {
    std::vector<float> out;  // channel c's frame f at c * total + f
    std::unique_ptr<LaunchVoiceMixer> mixer;
};

// Plays `cues` on track 0 over `total` frames in blocks of `block`, each cue
// handed over in the block that holds its frame, as Session::process does.
Played play(const std::vector<Cue>& cues, std::int64_t total, std::uint32_t block,
            std::uint32_t ramp, FakeReader& reader) {
    LaunchVoiceConfig cfg;
    cfg.tracks = 1;
    cfg.ramp_frames = ramp;
    Played p;
    p.mixer = std::make_unique<LaunchVoiceMixer>(cfg, reader);
    p.out.assign(static_cast<std::size_t>(total) * kChannels, 0.0f);
    std::vector<float> buf(static_cast<std::size_t>(block) * kChannels);
    std::size_t next = 0;
    for (std::int64_t at = 0; at < total; at += block) {
        const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::int64_t>(block, total - at));
        p.mixer->begin_block(n);
        for (; next < cues.size() && cues[next].frame < at + n; ++next) {
            const std::uint32_t off = static_cast<std::uint32_t>(cues[next].frame - at);
            if (cues[next].clip.loop_frames > 0)
                p.mixer->start(0, cues[next].clip, off);
            else
                p.mixer->stop(0, off);
        }
        std::fill(buf.begin(), buf.end(), 0.0f);
        float* chans[kChannels] = {buf.data(), buf.data() + block};
        p.mixer->render(0, chans, kChannels);
        for (std::uint32_t c = 0; c < kChannels; ++c)
            for (std::uint32_t i = 0; i < n; ++i)
                p.out[c * total + at + i] = chans[c][i];
    }
    return p;
}

Cue stop_at(std::int64_t f) { return Cue{f, LaunchVoiceClip{}}; }

// A start and a stop inside a block, on the last frame of one and the first
// of the next: the output is the same sample for sample whatever the block.
int test_sample_exact_across_block_edges() {
    FakeReader reader(false);
    const std::vector<Cue> cues = {
        {100, clip_at(1000, 700)}, stop_at(1000), {1000, clip_at(3000, 333)},
        stop_at(2559),             {2560, clip_at(5000, 900)}, stop_at(3199),
        {3263, clip_at(42, 64)},   stop_at(3900)};
    const std::vector<float> whole = play(cues, 4000, 4000, 64, reader).out;
    for (std::uint32_t block : {64u, 37u, 1u, 128u}) {
        const std::vector<float> split = play(cues, 4000, block, 64, reader).out;
        for (std::size_t i = 0; i < whole.size(); ++i) {
            if (whole[i] != split[i]) {
                std::fprintf(stderr, "block %u differs at %zu\n", block, i);
                CHECK(whole[i] == split[i]);
            }
        }
    }
    return 0;
}

int test_start_and_stop_frames() {
    FakeReader reader(true);
    const std::uint32_t r = 16;
    // Start on the last frame of a 64-frame block, stop on the first of one.
    const std::vector<float> out =
        play({{63, clip_at(0, 5000)}, stop_at(640)}, 1000, 64, r, reader).out;
    CHECK(out[62] == 0.0f);
    CHECK(out[63] == 1.0f / r);
    CHECK(out[64] == 2.0f / r);
    CHECK(out[63 + r - 1] == 1.0f);
    CHECK(out[639] == 1.0f);
    CHECK(out[640] == static_cast<float>(r - 1) / r);
    CHECK(out[640 + r - 2] == 1.0f / r);
    for (std::int64_t f = 640 + r - 1; f < 1000; ++f) CHECK(out[f] == 0.0f);
    CHECK(out[1000 + 63] == 1.0f / r);  // the second channel lands with it
    return 0;
}

int test_loop_wraps_at_cell_length() {
    FakeReader reader(false);
    const std::vector<float> out = play({{10, clip_at(500, 50)}}, 400, 32, 0, reader).out;
    for (std::int64_t j = 0; j < 390; ++j) {
        CHECK(out[10 + j] == source_value(0, 0, 500 + j % 50));
        CHECK(out[400 + 10 + j] == source_value(0, 1, 500 + j % 50));
    }
    return 0;
}

int test_retrigger_hands_over_without_edge() {
    FakeReader reader(true);
    const std::vector<float> out =
        play({{0, clip_at(0, 5000)}, stop_at(300), {300, clip_at(0, 5000)}}, 600, 64, 32, reader).out;
    for (std::int64_t f = 31; f < 600; ++f) CHECK(std::fabs(out[f] - 1.0f) < 1e-6f);
    return 0;
}

int test_gain() {
    FakeReader reader(true);
    const std::vector<float> out = play({{0, clip_at(0, 100, -20.0f)}}, 64, 64, 0, reader).out;
    CHECK(std::fabs(out[10] - 0.1f) < 1e-6f);
    return 0;
}

int test_underrun_is_silence_and_counted() {
    FakeReader reader(true);
    reader.miss_from = 200;
    reader.miss_to = 300;
    const Played played = play({{0, clip_at(0, 5000)}}, 500, 64, 0, reader);
    const std::vector<float>& out = played.out;
    CHECK(out[199] == 1.0f);
    for (std::int64_t f = 200; f < 300; ++f) CHECK(out[f] == 0.0f);
    CHECK(out[300] == 1.0f);
    CHECK(out[499] == 1.0f);
    CHECK(played.mixer->underruns() > 0);
    return 0;
}

// A track the session does not render in a block keeps its loop phase.
int test_unrendered_track_keeps_time() {
    FakeReader reader(false);
    LaunchVoiceConfig cfg;
    cfg.tracks = 2;
    cfg.ramp_frames = 8;
    LaunchVoiceMixer mixer(cfg, reader);
    std::vector<float> a(64), b(64);
    float* pa[1] = {a.data()};
    float* pb[1] = {b.data()};
    for (int blk = 0; blk < 5; ++blk) {
        std::fill(a.begin(), a.end(), 0.0f);
        std::fill(b.begin(), b.end(), 0.0f);
        mixer.begin_block(64);
        if (blk == 0) {
            mixer.start(0, clip_at(0, 90), 5);
            mixer.start(1, clip_at(0, 90), 5);
        }
        mixer.render(0, pa, 1);
        if (blk != 1 && blk != 2) mixer.render(1, pb, 1);
    }
    for (int i = 0; i < 64; ++i) CHECK(a[i] == b[i]);
    CHECK(mixer.underruns() == 0);
    return 0;
}

int test_refusals_counted_and_reset() {
    FakeReader reader(true);
    LaunchVoiceConfig cfg;
    cfg.tracks = 1;
    cfg.max_events_per_block = 2;
    LaunchVoiceMixer mixer(cfg, reader);
    mixer.begin_block(64);
    mixer.start(1, clip_at(0, 10), 0);   // outside the grid
    mixer.start(0, clip_at(0, 10), 64);  // past the block
    mixer.start(0, clip_at(0, 0), 0);    // no loop length
    mixer.start(0, clip_at(0, 10), 1);
    mixer.stop(0, 40);
    mixer.start(0, clip_at(0, 10), 41);  // over the per-block limit
    CHECK(mixer.events_dropped() == 4);
    std::vector<float> buf(64, 0.0f);
    float* p[1] = {buf.data()};
    mixer.render(0, p, 1);
    CHECK(mixer.sounding(0));  // the stop's tail is still ramping
    mixer.reset();
    CHECK(!mixer.sounding(0));
    CHECK(mixer.events_dropped() == 0);
    return 0;
}

int test_no_heap_over_8000_blocks() {
    FakeReader reader(false);
    reader.miss_from = 7000;
    reader.miss_to = 7100;
    LaunchVoiceConfig cfg;
    cfg.tracks = 4;
    LaunchVoiceMixer mixer(cfg, reader);
    constexpr std::uint32_t kBlock = 64;
    std::vector<float> buf(kBlock * kChannels);
    float* chans[kChannels] = {buf.data(), buf.data() + kBlock};
    reset_heap_counts();
    t_counting = true;
    for (std::uint32_t blk = 0; blk < 8000; ++blk) {
        mixer.begin_block(kBlock);
        const std::uint32_t t = blk % 4;
        if (blk % 50 == 0) mixer.start(t, clip_at(blk % 9000, 777 + t), blk % kBlock);
        if (blk % 50 == 25) {
            mixer.stop(t, 3);
            mixer.start(t, clip_at(6900, 500), 3);
        }
        if (blk % 170 == 0) mixer.stop(t, 60);
        for (std::uint32_t tr = 0; tr < 4; ++tr) {
            if (tr == 3 && blk % 7 == 0) continue;  // skipped, moved on in begin_block
            mixer.render(tr, chans, kChannels);
        }
    }
    t_counting = false;
    CHECK(heap_untouched());
    CHECK(mixer.underruns() > 0);
    return 0;
}

}  // namespace

int main() {
    if (test_sample_exact_across_block_edges() != 0) return 1;
    if (test_start_and_stop_frames() != 0) return 1;
    if (test_loop_wraps_at_cell_length() != 0) return 1;
    if (test_retrigger_hands_over_without_edge() != 0) return 1;
    if (test_gain() != 0) return 1;
    if (test_underrun_is_silence_and_counted() != 0) return 1;
    if (test_unrendered_track_keeps_time() != 0) return 1;
    if (test_refusals_counted_and_reset() != 0) return 1;
    if (test_no_heap_over_8000_blocks() != 0) return 1;
    std::printf("launch_voice_mixer: ok (heap counter: %s)\n", heap_counter_scope());
    return 0;
}
