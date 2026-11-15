// SPDX-License-Identifier: GPL-3.0-or-later
//
// The aux returns and the Master's chain in the state block (layout 10,
// ADR-0244): a return's post-fader peaks reach a reader per bus and side,
// its insert slots and latency come in one frame with the tracks, the
// Master's slots likewise, a bus past the count reads as nothing, and a
// block whose header declares other bus room is refused.
#include <cstdio>
#include <string>

#include "sonora/api/state_block.h"
#include "sonora/api/state_view.h"

using namespace sonora::api;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

constexpr uint32_t kTracks = 4;
constexpr uint32_t kBuses = 3;

struct Block {
    StateBlockMemory memory{kTracks, kBuses};
    StateWriter writer;
    StateView view;
    TransportFields transport;
    TrackFields tracks[kTracks];
    float peaks[kTracks] = {};
    BusFields buses[kBuses];
    float bus_peaks[kBuses * kPostPeakSides] = {};
    MixBusFields mix;

    Block() {
        CHECK(writer.init(memory.data(), memory.bytes(), kTracks, kTracks, 10'000'000, kBuses));
        std::string error;
        CHECK(view.attach(memory.data(), memory.bytes(), error));
        mix.buses = buses;
        mix.peaks = bus_peaks;
    }
    void publish() { writer.publish(transport, tracks, peaks, nullptr, nullptr, &mix); }
};

void block_size_counts_the_buses() {
    CHECK(state_block_bytes(kTracks, kBuses) ==
          state_block_bytes(kTracks) + kBuses * sizeof(BusState));
    CHECK(sizeof(BusState) % 64 == 0);
    StateBlockMemory small(kTracks);
    StateWriter w;
    // Room for the tracks only: a writer asked for buses refuses it.
    CHECK(!w.init(small.data(), small.bytes(), kTracks, kTracks, 1, kBuses));
}

void aux_peaks_reach_each_reader_per_bus_and_side() {
    Block b;
    b.mix.bus_count = 2;
    b.bus_peaks[0] = 0.25f;   // bus 0 left
    b.bus_peaks[3] = 0.5f;    // bus 1 right
    b.publish();
    CHECK(b.view.bus_count() == 2);
    StateView other = b.view;
    CHECK(b.view.take_aux_peak(0, 0) == 0.25f);
    CHECK(b.view.take_aux_peak(0, 1) == 0.0f);
    CHECK(b.view.take_aux_peak(1, 1) == 0.5f);
    // Taken once per reader: the second look sees nothing new.
    CHECK(b.view.take_aux_peak(0, 0) == 0.0f);
    CHECK(other.take_aux_peak(0, 0) == 0.25f);
    // Past the count, or another side: nothing.
    CHECK(b.view.take_aux_peak(2, 0) == 0.0f);
    CHECK(b.view.take_aux_peak(0, 2) == 0.0f);
    // The maximum since the last take, over publishes.
    b.bus_peaks[0] = 0.75f;
    b.publish();
    b.bus_peaks[0] = 0.125f;
    b.publish();
    CHECK(b.view.take_aux_peak(0, 0) == 0.75f);
}

void slots_and_latency_come_in_the_frame() {
    Block b;
    b.mix.bus_count = 3;
    b.buses[1].latency_frames = 96;
    b.buses[1].inserts[2].flags = kInsertPresent | kInsertActive | kInsertRunning;
    b.buses[1].inserts[2].latency_frames = 64;
    b.buses[1].inserts[2].misses = 5;
    b.buses[1].inserts[2].touches_unmapped = 7;
    b.mix.master_latency_frames = 32;
    b.mix.master_inserts[0].flags = kInsertPresent | kInsertFaulted;
    b.mix.master_inserts[0].work_refused = 2;
    b.publish();

    StateFrame f;
    b.view.frame(f);
    CHECK(f.buses.size() == 3);
    CHECK(!f.buses[1].stale && f.buses[1].latency_frames == 96);
    CHECK(f.buses[1].inserts[2].present() && f.buses[1].inserts[2].latency_frames == 64);
    CHECK(f.buses[1].inserts[2].misses == 5);
    CHECK(f.buses[1].inserts[2].touches_unmapped == 7);
    CHECK(!f.buses[0].inserts[2].present());
    CHECK(!f.master.stale && f.master.latency_frames == 32);
    CHECK(f.master.inserts[0].faulted() && f.master.inserts[0].work_refused == 2);

    const BusSnapshot one = b.view.bus(1);
    CHECK(!one.stale && one.inserts[2].flags == b.buses[1].inserts[2].flags);
    CHECK(b.view.bus(3).stale);
    CHECK(b.view.master().inserts[0].faulted());

    // A slot cleared is published cleared, though only changes are stored.
    b.buses[1].inserts[2] = InsertFields{};
    b.mix.master_inserts[0] = InsertFields{};
    b.publish();
    b.view.frame(f);
    CHECK(!f.buses[1].inserts[2].present() && !f.master.inserts[0].present());
    // A counter back at 0 (a new insert in the slot) is stored as 0.
    CHECK(f.buses[1].inserts[2].touches_unmapped == 0 && f.buses[1].inserts[2].misses == 0);

    // A publish that names no buses: none, and an empty Master chain.
    b.mix.master_inserts[4].flags = kInsertPresent;
    b.publish();
    b.writer.publish(b.transport, b.tracks, b.peaks);
    b.view.frame(f);
    CHECK(f.buses.empty() && b.view.bus_count() == 0);
    CHECK(!f.master.inserts[4].present());
}

void bus_count_is_cut_to_the_room() {
    Block b;
    b.mix.bus_count = kBuses + 5;
    b.publish();
    CHECK(b.view.bus_count() == kBuses);
}

void a_block_declaring_other_bus_room_is_refused() {
    Block b;
    StateView v;
    std::string error;
    // The header says three buses; a block cut short of them is refused.
    CHECK(!v.attach(b.memory.data(), state_block_bytes(kTracks, kBuses - 1), error));
    CHECK(v.attach(b.memory.data(), b.memory.bytes(), error));
}

}  // namespace

int main() {
    block_size_counts_the_buses();
    aux_peaks_reach_each_reader_per_bus_and_side();
    slots_and_latency_come_in_the_frame();
    bus_count_is_cut_to_the_room();
    a_block_declaring_other_bus_room_is_refused();
    if (failures != 0) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("test_state_view_buses: ok\n");
    return 0;
}
