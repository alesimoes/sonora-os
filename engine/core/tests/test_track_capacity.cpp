// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine sized for 128 tracks (ADR-0271): every track records from any
// input, process() allocates nothing at that size, idle tracks meter no
// input, and the chunk pool stays near two plans' windows per track.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

#include "sonora/session.h"

namespace {
thread_local bool t_counting = false;
std::atomic<long> g_allocations{0};
void* counted(std::size_t n) {
    if (t_counting) g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n > 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
}  // namespace

void* operator new(std::size_t n) { return counted(n); }
void* operator new[](std::size_t n) { return counted(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using sonora::Session;
using sonora::TransportState;

constexpr uint32_t kRate = 48000;
constexpr uint32_t kChunk = 4096;
constexpr uint32_t kMaxBlock = 1024;
constexpr double kWindow = 0.25;
constexpr uint32_t kInputs = 10;  // the owner's interface
constexpr uint32_t kFrames = 256;

// Small windows and rings, so 128 tracks cost a test megabytes, not the
// default's hundreds.
sonora::SessionConfig config(int tracks) {
    sonora::SessionConfig cfg;
    cfg.dir = "test_track_capacity_unused";
    cfg.sample_rate = kRate;
    cfg.track_count = tracks;
    cfg.ring_seconds = 0.25;
    cfg.playback.chunk_frames = kChunk;
    cfg.playback.max_block_frames = kMaxBlock;
    cfg.playback.window_seconds = kWindow;
    return cfg;
}

struct Inputs {
    std::vector<std::vector<float>> bufs;
    std::vector<const float*> ptrs;
    explicit Inputs(uint32_t n) : bufs(n, std::vector<float>(kFrames)), ptrs(n) {
        for (uint32_t c = 0; c < n; ++c) {
            for (uint32_t f = 0; f < kFrames; ++f) bufs[c][f] = 0.01f * (c + 1);
            ptrs[c] = bufs[c].data();
        }
    }
};

void feed(Session& s, const Inputs& in) {
    sonora::backend::AudioBlock block{};
    block.inputs = in.ptrs.data();
    block.input_count = static_cast<uint32_t>(in.ptrs.size());
    block.nframes = kFrames;
    sonora::backend::ProcessCallback& cb = s;
    t_counting = true;
    cb.process(block);
    t_counting = false;
}

// The last of 128 tracks records the owner's tenth channel, and the
// callback allocates nothing at that size, stopped or recording.
int test_last_track_records_any_input_without_allocating() {
    Session s(config(128));
    CHECK(s.tracks().size() == 128);
    sonora::Track& last = *s.tracks()[127];
    last.set_input(kInputs - 1);
    last.set_rec_armed(true);
    const Inputs in(kInputs);

    feed(s, in);
    s.transport().set_state(TransportState::Recording);
    for (int b = 0; b < 8; ++b) feed(s, in);

    CHECK(g_allocations.load() == 0);
    std::vector<float> got(last.capture_ring().read_space());
    CHECK(got.size() == 8 * kFrames);
    last.capture_ring().read(got.data(), got.size());
    for (const float v : got) CHECK(v == in.bufs[kInputs - 1][0]);
    CHECK(last.overruns() == 0);
    for (std::size_t t = 0; t < 127; ++t) CHECK(s.tracks()[t]->capture_ring().read_space() == 0);
    return 0;
}

// Engine tracks past the document's are idle: no input scan for them.
int test_idle_tracks_meter_nothing() {
    Session s(config(128));
    CHECK(s.live_tracks() == 128);
    s.set_live_tracks(4);
    s.tracks()[5]->set_input(0);
    const Inputs in(kInputs);
    feed(s, in);
    CHECK(s.tracks()[0]->take_peak() == in.bufs[0][0]);
    CHECK(s.tracks()[3]->take_peak() == in.bufs[3][0]);
    CHECK(s.tracks()[5]->take_peak() == 0.0f);
    CHECK(s.tracks()[9]->take_peak() == 0.0f);
    return 0;
}

// Monitored input on every track: 128 engine tracks of which 4 are the
// document's sound exactly as a 4-track engine does. The other 124 render
// nothing, so they cost no per-frame work either.
float monitored_output(int tracks, int live) {
    sonora::SessionConfig cfg = config(tracks);
    cfg.initial_tracks = live;
    Session s(cfg);
    for (const auto& t : s.tracks()) t->set_monitor(sonora::Track::Monitor::Input);
    const Inputs in(static_cast<uint32_t>(tracks));
    std::vector<float> l(kFrames), r(kFrames);
    float* outs[2] = {l.data(), r.data()};
    sonora::backend::AudioBlock block{};
    block.inputs = in.ptrs.data();
    block.input_count = static_cast<uint32_t>(in.ptrs.size());
    block.outputs = outs;
    block.output_count = 2;
    block.nframes = kFrames;
    sonora::backend::ProcessCallback& cb = s;
    for (int b = 0; b < 64; ++b) cb.process(block);
    return l[kFrames - 1] + r[kFrames - 1];
}

int test_idle_tracks_render_nothing() {
    const float four = monitored_output(4, 4);
    CHECK(four > 0.0f);
    CHECK(monitored_output(128, 4) == four);
    return 0;
}

// A track that falls idle (a delete) loses the peak it last showed.
int test_idle_track_meter_clears() {
    Session s(config(128));
    const Inputs in(kInputs);
    feed(s, in);
    s.set_live_tracks(4);
    CHECK(s.tracks()[3]->take_peak() == in.bufs[3][0]);
    CHECK(s.tracks()[5]->take_peak() == 0.0f);
    return 0;
}

// Three windows for every track, a fourth for sixteen: at eight tracks that
// is ADR-0009's 4 x tracks.
int test_pool_scales_with_two_windows_per_track() {
    const auto window_frames = static_cast<uint32_t>(kWindow * kRate) + kMaxBlock;
    const uint32_t per_track = (window_frames + kChunk - 1) / kChunk + 1;
    {
        Session s(config(8));
        CHECK(s.reader().pool_chunks() == 4 * 8 * per_track + 16);
    }
    Session s(config(128));
    CHECK(s.reader().pool_chunks() == (3 * 128 + 16) * per_track + 16);
    return 0;
}

}  // namespace

int main() {
    if (test_last_track_records_any_input_without_allocating() != 0) return 1;
    if (test_idle_tracks_meter_nothing() != 0) return 1;
    if (test_idle_track_meter_clears() != 0) return 1;
    if (test_idle_tracks_render_nothing() != 0) return 1;
    if (test_pool_scales_with_two_windows_per_track() != 0) return 1;
    std::printf("track_capacity: ok\n");
    return 0;
}
