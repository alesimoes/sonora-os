// SPDX-License-Identifier: GPL-3.0-or-later
//
// The balance tap on the audio thread (ADR-0419 §1): off it writes nothing;
// on, every chunk holds its slots whole and sample aligned, under the table
// it names; a full ring loses whole chunks, counted, and says so in band; a
// slot filled by another mix is silence. Through Session::process(): what is
// heard is the same with the tap on and off, a graph worker's strips read as
// the serial ones, nothing is measured in a take, under a solo or stopped,
// and the heap is untouched. Under RTSan (SONORA_RT on Session::process) a
// lock or an allocation in the tap aborts this test.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"
#include "sonora/balance_tap.h"
#include "sonora/graph_levels.h"
#include "sonora/session.h"

namespace {

using namespace playback_test;
using sonora::BalanceStrip;
using sonora::BalanceTap;
using sonora::Session;
using sonora::TapSource;
using sonora::TransportState;

constexpr uint32_t kBlock = 64;

struct Read {
    BalanceTap::Chunk chunk;
    std::vector<float> samples;
    float at(uint32_t slot, uint32_t side, uint32_t frame) const {
        return samples[(std::size_t{slot} * 2 + side) * chunk.frames + frame];
    }
};

std::vector<Read> drain(BalanceTap& tap) {
    std::vector<Read> out;
    std::vector<float> buffer(tap.max_chunk_samples());
    BalanceTap::Chunk chunk;
    while (tap.read(chunk, buffer.data())) {
        const std::size_t n = std::size_t{chunk.slots} * 2 * chunk.frames;
        out.push_back({chunk, std::vector<float>(buffer.begin(), buffer.begin() + long(n))});
    }
    return out;
}

// A strip's block: `value` on the left, its negative on the right.
void feed(BalanceTap& tap, TapSource kind, uint32_t index, float value, uint64_t stamp) {
    std::vector<float> l(kBlock, value), r(kBlock, -value);
    const float* const lr[2] = {l.data(), r.data()};
    tap.feed(kind, index, lr, kBlock, stamp);
}

int test_off_writes_nothing() {
    BalanceTap tap;
    tap.prepare(48000, kBlock, 4, 2);
    tap.begin_block(true);
    feed(tap, TapSource::Master, 0, 1.0f, 1);
    tap.end_mix(kBlock, 1);
    CHECK(drain(tap).empty());
    tap.set_enabled(true);
    tap.begin_block(false);   // on, but nothing to measure
    feed(tap, TapSource::Master, 0, 1.0f, 2);
    tap.end_mix(kBlock, 2);
    CHECK(drain(tap).empty() && tap.dropped() == 0);
    return 0;
}

int test_table_change_mid_run() {
    BalanceTap tap;
    tap.prepare(48000, kBlock, 4, 2);
    tap.set_enabled(true);
    const BalanceStrip first[2] = {{TapSource::Track, 3}, {TapSource::Bus, 1}};
    const BalanceStrip second[1] = {{TapSource::Track, 0}};
    const BalanceStrip absent[1] = {{TapSource::Track, 4}};
    const BalanceStrip master[1] = {{TapSource::Master, 0}};
    std::vector<BalanceStrip> many(BalanceTap::kSlots, BalanceStrip{TapSource::Track, 0});
    CHECK(!tap.post(absent, 1, 9) && !tap.post(master, 1, 9));
    CHECK(!tap.post(many.data(), BalanceTap::kSlots, 9));

    const auto block = [&](uint64_t stamp) {
        const auto v = static_cast<float>(stamp);
        tap.begin_block(true);
        feed(tap, TapSource::Track, 0, v + 100.0f, stamp);
        feed(tap, TapSource::Track, 3, v + 300.0f, stamp);
        feed(tap, TapSource::Bus, 1, v + 600.0f, stamp);
        feed(tap, TapSource::Master, 0, v, stamp);
        tap.end_mix(kBlock, stamp);
    };
    block(1);
    CHECK(tap.post(first, 2, 7));
    CHECK(!tap.post(second, 1, 8));   // the first is not taken up yet
    block(2);
    block(3);
    CHECK(tap.post(second, 1, 8));
    block(4);
    const std::vector<Read> got = drain(tap);
    CHECK(got.size() == 4);
    CHECK(got[0].chunk.slots == 1 && got[0].chunk.table == 0 && got[0].chunk.breaks == 1);
    CHECK(got[1].chunk.slots == 3 && got[1].chunk.table == 7 && got[1].chunk.breaks == 1);
    CHECK(got[2].chunk.slots == 3 && got[2].chunk.table == 7 && got[2].chunk.breaks == 0);
    CHECK(got[3].chunk.slots == 2 && got[3].chunk.table == 8 && got[3].chunk.breaks == 1);
    CHECK(got[0].at(0, 0, 0) == 1.0f && got[0].at(0, 1, kBlock - 1) == -1.0f);
    CHECK(got[2].at(0, 0, 5) == 3.0f && got[2].at(1, 0, 5) == 303.0f && got[2].at(2, 1, 5) == -603.0f);
    CHECK(got[3].at(0, 0, 5) == 4.0f && got[3].at(1, 0, 5) == 104.0f);
    return 0;
}

// What a graph worker abandoned in an earlier mix leaves behind, and a strip
// dropped this time, must not pass for this mix's audio.
int test_a_stale_slot_is_silence() {
    BalanceTap tap;
    tap.prepare(48000, kBlock, 4, 2);
    tap.set_enabled(true);
    const BalanceStrip strips[1] = {{TapSource::Track, 2}};
    CHECK(tap.post(strips, 1, 1));
    tap.begin_block(true);
    feed(tap, TapSource::Track, 2, 0.5f, 10);
    feed(tap, TapSource::Master, 0, 1.0f, 11);
    tap.end_mix(kBlock, 11);
    tap.begin_block(true);
    tap.end_mix(kBlock, 12);
    const std::vector<Read> got = drain(tap);
    CHECK(got.size() == 2 && got[0].chunk.slots == 2);
    CHECK(got[0].at(0, 0, 0) == 1.0f);
    for (uint32_t f = 0; f < kBlock; ++f) {
        CHECK(got[0].at(1, 0, f) == 0.0f && got[0].at(1, 1, f) == 0.0f);
        CHECK(got[1].at(0, 0, f) == 0.0f && got[1].at(1, 1, f) == 0.0f);
    }
    return 0;
}

int test_full_ring_drops_whole_chunks() {
    BalanceTap tap;
    tap.prepare(1000, kBlock, 4, 2);   // half a second of it is a small ring
    tap.set_enabled(true);
    uint64_t stamp = 0;
    const auto block = [&]() {
        ++stamp;
        tap.begin_block(true);
        feed(tap, TapSource::Master, 0, static_cast<float>(stamp), stamp);
        tap.end_mix(kBlock, stamp);
    };
    while (tap.dropped() < 5 && stamp < 100000) block();
    CHECK(tap.dropped() == 5);
    const std::vector<Read> kept = drain(tap);
    CHECK(kept.size() == stamp - 5);
    for (std::size_t i = 0; i < kept.size(); ++i) {
        const auto v = static_cast<float>(i + 1);
        CHECK(kept[i].at(0, 0, 0) == v && kept[i].at(0, 0, kBlock - 1) == v &&
              kept[i].at(0, 1, kBlock - 1) == -v);
        CHECK(kept[i].chunk.breaks == (i == 0 ? 1u : 0u));
    }
    block();
    const std::vector<Read> after = drain(tap);
    CHECK(after.size() == 1 && after[0].chunk.breaks == 1);
    CHECK(after[0].at(0, 0, 0) == static_cast<float>(stamp));
    return 0;
}

// The reader beside the audio thread: every chunk whole, a gap only where a
// chunk says there is one. For TSan.
int test_reader_thread() {
    BalanceTap tap;
    tap.prepare(1000, kBlock, 4, 2);
    tap.set_enabled(true);
    constexpr uint64_t kChunks = 20000;
    std::atomic<bool> done{false};
    std::thread audio([&]() {
        std::vector<float> l(kBlock), r(kBlock);
        const float* const lr[2] = {l.data(), r.data()};
        for (uint64_t s = 1; s <= kChunks; ++s) {
            std::fill(l.begin(), l.end(), static_cast<float>(s));
            r = l;
            tap.begin_block(true);
            tap.feed(TapSource::Master, 0, lr, kBlock, s);
            tap.end_mix(kBlock, s);
        }
        done.store(true, std::memory_order_release);
    });
    std::vector<float> buffer(tap.max_chunk_samples());
    BalanceTap::Chunk chunk;
    uint64_t read = 0;
    float last = 0.0f;
    bool whole = true;
    bool in_order = true;
    for (;;) {
        const bool finished = done.load(std::memory_order_acquire);
        if (!tap.read(chunk, buffer.data())) {
            if (finished) break;
            std::this_thread::yield();
            continue;
        }
        ++read;
        for (std::size_t i = 1; i < 2 * std::size_t{chunk.frames}; ++i) {
            whole = whole && buffer[i] == buffer[0];
        }
        in_order = in_order && (chunk.breaks != 0 ? buffer[0] > last : buffer[0] == last + 1.0f);
        last = buffer[0];
    }
    audio.join();
    CHECK(whole && in_order);
    CHECK(read + tap.dropped() == kChunks);
    return 0;
}

// --- through Session::process() ----------------------------------------------

constexpr uint32_t kTracks = 6;

struct Rig {
    explicit Rig(uint32_t workers) : inputs(kTracks), in(kTracks, std::vector<float>(kBlock)) {
        sonora::SessionConfig cfg;
        // process() never touches the folder; nothing is created there.
        cfg.dir = "test_balance_tap_unused";
        cfg.track_count = static_cast<int>(kTracks);
        cfg.ring_seconds = 1.0;
        cfg.playback.max_block_frames = kBlock;
        cfg.playback.graph_workers = workers;
        session = std::make_unique<Session>(cfg);
        pool = std::make_unique<sonora::DelayLinePool>(session->delay_lines());
        for (uint32_t t = 0; t < kTracks; ++t) {
            session->tracks()[t]->set_monitor(sonora::Track::Monitor::Input);
            session->tracks()[t]->set_input(t);
            inputs[t] = in[t].data();
        }
        l.assign(kBlock, 0.0f);
        r.assign(kBlock, 0.0f);
    }

    // TrackSource -> an unbound chain -> TrackFader: a worker may run the
    // first and the last, and the last is where the tap listens.
    bool publish() {
        std::vector<sonora::ChainBinding> chains(kTracks);
        for (sonora::ChainBinding& c : chains) c.active = true;
        sonora::PlaybackPlan* p = chain_plan(*session, chains, *pool);
        if (!sonora::assign_plan_levels(*p)) {
            sonora::destroy_plan(p);
            return false;
        }
        return publish_plan(*session, p);
    }

    bool post_tracks(uint32_t table) {
        BalanceStrip strips[kTracks];
        for (uint32_t t = 0; t < kTracks; ++t) strips[t] = {TapSource::Track, t};
        return tap().post(strips, kTracks, table);
    }

    void block() {
        for (uint32_t t = 0; t < kTracks; ++t) {
            for (uint32_t f = 0; f < kBlock; ++f) {
                in[t][f] = static_cast<float>((t + 1) * 10000 + (count * kBlock + f) % 9973) * 1e-6f;
            }
        }
        ++count;
        float* outs[2] = {l.data(), r.data()};
        sonora::backend::AudioBlock b{};
        b.inputs = inputs.data();
        b.input_count = kTracks;
        b.outputs = outs;
        b.output_count = 2;
        b.nframes = kBlock;
        // A deadline an hour away: only a hung worker could be late.
        b.callback_ns = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                (std::chrono::steady_clock::now() + std::chrono::hours(1)).time_since_epoch())
                .count());
        reset_heap_counts();
        t_counting = true;
        session->process(b);
        t_counting = false;
        no_heap = no_heap && heap_untouched();
        heard.insert(heard.end(), l.begin(), l.end());
        heard.insert(heard.end(), r.begin(), r.end());
    }

    BalanceTap& tap() { return session->balance_tap(); }

    std::unique_ptr<Session> session;
    std::unique_ptr<sonora::DelayLinePool> pool;
    std::vector<const float*> inputs;
    std::vector<std::vector<float>> in;
    std::vector<float> l, r;
    std::vector<float> heard;
    uint32_t count = 0;
    bool no_heap = true;
};

bool same_bits(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && !a.empty() &&
           std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0;
}

constexpr int kBlocks = 40;

int test_session_serial_and_workers() {
    Rig off(0), serial(0), parallel(2);
    std::vector<Read> chunks[2];
    int k = 0;
    for (Rig* rig : {&serial, &parallel}) {
        CHECK(rig->publish());
        rig->tap().set_enabled(true);
        CHECK(rig->post_tracks(3));
        rig->session->transport().set_state(TransportState::Rolling);
        for (int i = 0; i < kBlocks; ++i) rig->block();
        CHECK(rig->no_heap);
        chunks[k++] = drain(rig->tap());
    }
    CHECK(off.publish());
    off.session->transport().set_state(TransportState::Rolling);
    for (int i = 0; i < kBlocks; ++i) off.block();
    CHECK(off.no_heap && drain(off.tap()).empty());

    // The tap changes nothing that is heard.
    CHECK(same_bits(off.heard, serial.heard) && same_bits(off.heard, parallel.heard));
    CHECK(parallel.session->graph_workers() == 2);
    CHECK(chunks[0].size() == kBlocks && chunks[1].size() == kBlocks);
    for (std::size_t c = 0; c < chunks[0].size(); ++c) {
        const Read& s = chunks[0][c];
        CHECK(s.chunk.slots == kTracks + 1 && s.chunk.frames == kBlock && s.chunk.table == 3);
        CHECK(s.chunk.breaks == (c == 0 ? 1u : 0u));
        CHECK(same_bits(s.samples, chunks[1][c].samples));
        // Aligned: at every frame the tracks add up to the Master, which is
        // what left the outputs.
        for (uint32_t side = 0; side < 2; ++side) {
            for (uint32_t f = 0; f < kBlock; ++f) {
                float sum = 0.0f;
                for (uint32_t t = 0; t < kTracks; ++t) sum += s.at(t + 1, side, f);
                CHECK(std::fabs(sum - s.at(0, side, f)) < 1e-5f);
                CHECK(std::fabs(s.at(0, side, f) - serial.heard[(c * 2 + side) * kBlock + f]) < 1e-6f);
            }
        }
    }
    CHECK(chunks[0].back().at(1, 0, 0) != 0.0f);
    return 0;
}

int test_session_measures_only_a_plain_roll() {
    Rig rig(0);
    CHECK(rig.publish());
    rig.tap().set_enabled(true);
    const auto chunks_of = [&](int blocks) {
        for (int i = 0; i < blocks; ++i) rig.block();
        return drain(rig.tap());
    };
    CHECK(chunks_of(4).empty());   // stopped
    rig.session->transport().set_state(TransportState::Rolling);
    CHECK(chunks_of(4).size() == 4);
    rig.session->tracks()[1]->set_soloed(true);
    CHECK(chunks_of(4).empty());
    rig.session->tracks()[1]->set_soloed(false);
    std::vector<Read> again = chunks_of(4);
    CHECK(again.size() == 4 && again[0].chunk.breaks == 1 && again[1].chunk.breaks == 0);
    rig.session->transport().set_state(TransportState::Recording);
    CHECK(chunks_of(4).empty());
    rig.session->transport().set_state(TransportState::Rolling);
    CHECK(chunks_of(4).size() == 4);
    rig.tap().set_enabled(false);
    CHECK(chunks_of(4).empty());
    CHECK(rig.no_heap && rig.tap().dropped() == 0);
    return 0;
}

}  // namespace

int main() {
    int failures = 0;
    failures += test_off_writes_nothing();
    failures += test_table_change_mid_run();
    failures += test_a_stale_slot_is_silence();
    failures += test_full_ring_drops_whole_chunks();
    failures += test_reader_thread();
    failures += test_session_serial_and_workers();
    failures += test_session_measures_only_a_plain_roll();
    if (failures != 0) {
        std::fprintf(stderr, "%d test(s) failed\n", failures);
        return 1;
    }
    std::puts("balance tap rt: ok");
    return 0;
}
