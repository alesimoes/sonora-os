// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shared state block (ADR-0007 §4.1 and its 2026-10-12 update, item 3).
//
// Fixed size, created once per session. One writer, the engine's publisher
// thread, which runs on a fixed timer and never on the audio thread. Any
// number of readers, which after M7 map it read-only in another process.
// So everything a reader touches is a lock-free, address-free std::atomic no
// wider than 8 bytes (update item 2); a value that has to be read together
// with another sits under the seqlock.
//
// Layout: one StateHeader, then capacity_tracks TrackState entries, then
// capacity_buses BusState entries (layout 10), each on its own cache line.
// state_block_bytes() gives the size to allocate.
//
// Peaks are not under the seqlock. Each publish writes the peak since the
// previous publish into a ring slot tagged with the publish tick, so every
// reader keeps a cursor of its own and takes the maximum of the slots it has
// not seen (state_view.h). Two readers never steal each other's peaks, which
// Track::take_peak()'s exchange would do: the publisher is its only caller.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>

#include "sonora/api/scope_ring.h"
#include "sonora/api/state_interfaces.h"

namespace sonora::api {

// Bump on any change to the layout below, and to what a field means.
// 2 (ADR-0012 §8): an InsertState per insert slot on every track, and the
//   session's delay compensation in the header.
// 3: InsertState::work_refused, the LV2 worker messages a plugin's host
//   refused (ADR-0012 change G, as for non-finite output).
// 4 (ADR-0020): StateHeader::transport_flags, the click and the count-off.
// 5 (ADR-0009 update of 2026-11-01): kTransportLocating, the header's
//   playback_misses and the monitor bus's peak rings.
// 6 (ADR-0009 update of 2026-11-01, record-ready): kTransportRecordReady.
// 7 (ADR-0013 amendment of 2026-11-03): TrackState::post_peaks, each
//   track's peak after its fader, from the engine's track meter.
// 8 (ADR-0013 amendment of 2026-11-03, loudness): MeterState, the BS.1770
//   loudness, true-peak and non-finite count of the master (in the header)
//   and of each track, and a non-finite bus sample published as
//   kNonfinitePeak, a clip, instead of silence.
// 9 (ADR-0012 checklist 5, 2026-11-15): InsertState::touches_unmapped and
//   TrackState::touches_lost, the plug-in touches the session could not
//   record, which the engine counted and only said once in a Notice.
// 10 (ADR-0244): a BusState per aux bus after the tracks (each return's
//   post-fader peaks, latency and insert slots), the header's
//   capacity_buses and bus_count, and the Master's insert slots.
// 11 (ADR-0289): kMaxInterfaces InterfaceState entries after the buses, one
//   per audio interface of the device set (state_interfaces.h).
// 12: MeterState's stereo readings, correlation, balance_lr_db and
//   balance_ms_db, after nonfinite (the master's feed a stereo screen).
// 13: left for the click strip (ADR-0354 Context).
// 14 (ADR-0354): the loudness monitor tap, a MonitorTapState and a
//   ScopeRing after the interfaces (state_monitor.h).
// 15 (ADR-0367): TrackFlag kTrackStereoOut, a mono track whose insert chain
//   plays stereo from a widening insert on.
// 16 (ADR-0394): the monitor section's and low latency monitoring's
//   TransportFlags, kTransportMonitorMute to kTransportLowLatency.
constexpr uint32_t kStateLayoutVersion = 16;
constexpr uint32_t kStateMagic = 0x534F4E53;   // "SONS"

// Publish ticks a peak survives in the ring. At the fastest pace measured
// clean (1 kHz) that is 64 ms, three times a 60 Hz reader's period; at the
// default 100 Hz it is 640 ms.
constexpr uint32_t kPeakSlots = 64;

enum class TransportState : uint32_t { Stopped = 0, Rolling = 1, Recording = 2 };

enum TrackFlag : uint32_t {
    kTrackArmed = 1u << 0,
    kTrackMuted = 1u << 1,
    kTrackSolo = 1u << 2,
    kTrackInputMonitor = 1u << 3,
    kTrackInputConnected = 1u << 4,
    // Layout 2: the playing plan could not delay this track as far as the
    // slowest path needs (over the compensation maximum, or no delay line
    // left), so it reaches the bus early by up to the header's
    // compensation_shortfall_frames. Shown red (ADR-0012 §7.3).
    kTrackCompensationShort = 1u << 5,
    // Layout 15 (ADR-0367): a mono track whose chain an insert widened, so
    // the playing plan runs its fader, its post-chain sends and its output
    // stereo. Never set on a stereo track.
    kTrackStereoOut = 1u << 6,
};

enum HealthFlag : uint32_t {
    kHealthServerGone = 1u << 0,   // the backend is fatal; see the Fatal event
    kHealthNoInputs = 1u << 1,     // no capture input is connected
    kHealthTakeFailed = 1u << 2,   // the open take stopped writing
    // Plugin hosting is off for this run: the host binary does not speak
    // this engine's versions, or this engine cannot host plugins at all.
    // Every insert shows faulted; recording and playback without inserts
    // still work (ADR-0012 §5.5). Layout 2.
    kHealthPluginsDisabled = 1u << 3,
    // The clocksource is not tsc, so reading the time in the callback is a
    // syscall (ADR-0012 §1.1). Layout 2.
    kHealthClocksource = 1u << 4,
};

// Layout 4 (ADR-0020).
enum TransportFlag : uint32_t {
    kTransportClick = 1u << 0,        // the click sounds while rolling
    kTransportCountOff = 1u << 1,     // a take started stopped counts off first
    kTransportCountingOff = 1u << 2,  // one is counting off now
    // Layout 5: a locate waits for its window to be resident. The interface
    // says "Locating…" once this has stood 100 ms on its own clock.
    kTransportLocating = 1u << 3,
    // Layout 6: Pro Tools' record-ready, the blinking Record. Play starts
    // the take (ADR-0009 update of 2026-11-01, record-ready).
    kTransportRecordReady = 1u << 4,
    // Layout 16 (ADR-0394): what the operator hears, never what is bounced.
    kTransportMonitorMute = 1u << 5,
    // Bit 6 was the monitor dim, withdrawn in ADR-0394; left unused.
    kTransportMonitorMono = 1u << 7,
    kTransportLowLatency = 1u << 8,   // monitored inputs are heard directly
};

// The monitor bus's sides in StateHeader::bus_peaks: left, then right.
constexpr uint32_t kBusPeakSides = 2;
// What a peak ring carries for a publish tick in which the meter replaced a
// non-finite sample (a blown-up plugin): +24 dBFS, over any clip threshold.
// Finite, because StateView::take_from drops NaN and an infinity would make
// a dB scale infinite.
constexpr float kNonfinitePeak = 16.0f;
// A track's sides in TrackState::post_peaks: left, then right, after the pan.
constexpr uint32_t kPostPeakSides = 2;

// Pro Tools' A to J: insert slots per track (ADR-0012 §2). common/model's
// kInsertSlots is the same number; engine/control asserts that it is.
constexpr uint32_t kInsertSlots = 10;

enum InsertFlag : uint32_t {
    kInsertPresent = 1u << 0,      // the slot holds an insert
    kInsertActive = 1u << 1,       // in the chain (Pro Tools' active)
    kInsertBypassed = 1u << 2,
    kInsertRunning = 1u << 3,      // its host is up and collecting
    kInsertRestarting = 1u << 4,   // its host is being started again
    kInsertFaulted = 1u << 5,      // down: crashed, removed, refused, or hosting is off
    kInsertMissing = 1u << 6,      // the plugin is not installed here
};

// One insert slot of a track.
struct InsertState {
    // Under the header's seqlock: read together, a fault with the latency
    // it leaves.
    std::atomic<uint32_t> flags;            // InsertFlag
    std::atomic<uint32_t> latency_frames;   // the insert's own, as its host reports it
    // Not under the seqlock: each a word read on its own, which never needs
    // another to make sense, and which only rises while the slot holds the
    // same insert. Once hosts run they move
    // on most publishes; inside the section they made every slot a store in
    // it again, and a reader starved (rt-engineer review of #46).
    std::atomic<uint32_t> misses;           // blocks not collected; monotonic
    std::atomic<uint32_t> worst_run_us;     // the longest block its host took; monotonic
    std::atomic<uint32_t> nonfinite;        // NaN or Inf samples replaced; monotonic
    std::atomic<uint32_t> work_refused;     // worker messages refused, its ring full; monotonic
    // Layout 9: touches of a parameter the plug-in offers no dense index
    // for (Fault{ParamUnmapped}), so the change is not in the document.
    std::atomic<uint32_t> touches_unmapped; // monotonic
};

// A slot packs the publish tick's low 32 bits above the peak's float bits,
// so tag and value are one 8-byte atomic and a reader never pairs one
// tick's tag with another tick's value.
struct PeakRing {
    // Not "slots": Qt defines that word as a macro, and ui/qt includes this.
    std::atomic<uint64_t> entries[kPeakSlots];
};

// One meter's loudness (layout 8), LUFS and dBTP, -200 for none yet. Words
// read on their own, outside the seqlock: a reading beside one a publish
// older is what a meter is.
struct MeterState {
    std::atomic<float> momentary;
    std::atomic<float> short_term;
    std::atomic<float> max_momentary;
    std::atomic<float> max_short_term;
    std::atomic<float> integrated;
    std::atomic<float> range_lu;
    std::atomic<float> true_peak_max_db;
    std::atomic<uint32_t> nonfinite;   // samples replaced since the meter's reset
    // Layout 12. Pearson L/R over 1 s, 2 for none yet; right minus left
    // level over 400 ms, +-40 dB, 0 when silent; side minus mid level over
    // 400 ms, -200 for none yet.
    std::atomic<float> correlation;
    std::atomic<float> balance_lr_db;
    std::atomic<float> balance_ms_db;
};

struct MeterFields {
    float momentary = -200.0f;
    float short_term = -200.0f;
    float max_momentary = -200.0f;
    float max_short_term = -200.0f;
    float integrated = -200.0f;
    float range_lu = 0.0f;
    float true_peak_max_db = -200.0f;
    uint32_t nonfinite = 0;
    float correlation = 2.0f;
    float balance_lr_db = 0.0f;
    float balance_ms_db = -200.0f;
};

// Layout 14 (ADR-0354): the monitor tap's readings, for the source its
// ScopeRing names. Not under the seqlock, as the master meter is not.
struct alignas(64) MonitorTapState {
    MeterState meter;
};

struct alignas(64) TrackState {
    // Under the header's seqlock.
    std::atomic<uint32_t> flags;
    std::atomic<float> gain;             // linear
    std::atomic<uint32_t> overruns;      // capture frames lost on this track
    std::atomic<uint32_t> clip_count;    // monotonic; a reader compares, never clears
    // The track's insert chain, IPC block included: what PDC delays the
    // other paths by for it.
    std::atomic<uint32_t> latency_frames;
    // Not under the seqlock; see above.
    PeakRing peaks;
    // Slot A first; flags and latency under the seqlock, the counters not.
    // Layout 2.
    InsertState inserts[kInsertSlots];
    // Layout 7. What the track sends the monitor bus, after its fader, pan,
    // mute and solo and before the bus gain; `peaks` is still the input.
    // Not under the seqlock.
    PeakRing post_peaks[kPostPeakSides];
    // Layout 8. Not under the seqlock.
    MeterState meter;
    // Layout 9. Touches the track's plug-in host lost before they reached
    // the engine (Fault{EventsDropped}); the chain's, not one slot's, as the
    // host cannot say which plug-in they came from. Monotonic while the
    // session stays open; not under the seqlock.
    std::atomic<uint32_t> touches_lost;
};

// One aux bus's return strip (layout 10, ADR-0244). Engine bus b is the
// document's bus b in display order, as engine track t is its track t.
struct alignas(64) BusState {
    // Under the header's seqlock: the bus's insert chain, IPC block
    // included, as the playing plan compensates it.
    std::atomic<uint32_t> latency_frames;
    // What the return sends on, after its fader, left then right. Not under
    // the seqlock.
    PeakRing peaks[kPostPeakSides];
    // Slot A first; flags and latency under the seqlock, the counters not.
    InsertState inserts[kInsertSlots];
};

struct alignas(64) StateHeader {
    // Written once before the block is handed to any reader.
    uint32_t magic;
    uint32_t layout_version;
    uint32_t capacity_tracks;
    uint32_t peak_slots;
    uint64_t publish_period_ns;
    uint64_t block_bytes;

    std::atomic<uint32_t> track_count;
    // Publish ticks, starting at 1. A reader that sees it stand still for
    // long enough says the engine is not answering (StateView::engine_alive).
    // Also the tick the peak ring slots are tagged with.
    std::atomic<uint64_t> heartbeat;
    // Odd while a publish is writing. Covers everything below but the bus
    // peaks, and every TrackState field except the peaks and the insert
    // counters.
    std::atomic<uint64_t> seq;

    std::atomic<uint32_t> transport_state;   // TransportState
    std::atomic<int32_t> take;               // the open take, or the next one
    std::atomic<uint64_t> playhead;          // frames
    std::atomic<uint32_t> xruns;
    std::atomic<uint32_t> overruns;          // all tracks
    std::atomic<uint32_t> clock_steps;       // backend clock discontinuities
    std::atomic<uint32_t> health_flags;      // HealthFlag
    std::atomic<uint32_t> inputs_connected;
    std::atomic<uint32_t> buffer_frames;     // 0 until the backend's first period
    // Layout 2 (ADR-0012 §7.3): the delay compensation the playing plan
    // applies at the output, and how far short of what the inserts need it
    // falls when the session maximum clamped it. Non-zero shortfall is red.
    std::atomic<uint32_t> compensation_frames;
    std::atomic<uint32_t> compensation_shortfall_frames;
    std::atomic<uint32_t> transport_flags;   // TransportFlag; layout 4
    // Layout 5. Spans played as silence because their chunk was not
    // resident, each an audible hole; only rises in an engine run.
    std::atomic<uint32_t> playback_misses;
    // Layout 5. Not under the seqlock, as a track's peaks are not.
    PeakRing bus_peaks[kBusPeakSides];
    // Layout 8. The master meter. Not under the seqlock.
    MeterState master_meter;

    // Layout 10 (ADR-0244). Written once, as capacity_tracks is.
    uint32_t capacity_buses;
    // Under the seqlock: the buses the playing document has, at most
    // capacity_buses.
    std::atomic<uint32_t> bus_count;
    // The Master's insert chain between its sum and its fader: slots under
    // the seqlock as a track's are, the counters not; its latency too.
    std::atomic<uint32_t> master_latency_frames;
    InsertState master_inserts[kInsertSlots];
};

// Shared memory needs atomics that never fall back to libatomic's lock
// table: a lock there would be a lock between processes, and one held by a
// reader that died would stall the engine's publisher for ever.
static_assert(std::atomic<uint32_t>::is_always_lock_free, "uint32_t atomics in the state block");
static_assert(std::atomic<int32_t>::is_always_lock_free, "int32_t atomics in the state block");
static_assert(std::atomic<uint64_t>::is_always_lock_free, "uint64_t atomics in the state block");
static_assert(std::atomic<float>::is_always_lock_free, "float atomics in the state block");
static_assert(sizeof(std::atomic<uint64_t>) == 8, "no atomic wider than 8 bytes in shared memory");
static_assert(sizeof(float) == sizeof(uint32_t), "a peak slot packs a float into 32 bits");

constexpr std::size_t state_header_bytes() {
    return (sizeof(StateHeader) + 63) / 64 * 64;
}

constexpr std::size_t state_block_bytes(uint32_t capacity_tracks, uint32_t capacity_buses = 0) {
    return state_header_bytes() + std::size_t{capacity_tracks} * sizeof(TrackState) +
           std::size_t{capacity_buses} * sizeof(BusState) +
           std::size_t{kMaxInterfaces} * sizeof(InterfaceState) + sizeof(MonitorTapState) +
           sizeof(ScopeRing);
}

// Anonymous memory for a block, 64-byte aligned: the in-process home of
// the state block until M7 puts it in a memfd. Allocated once, at session
// creation, and zeroed by StateWriter::init.
class StateBlockMemory {
public:
    StateBlockMemory() = default;
    explicit StateBlockMemory(uint32_t capacity_tracks, uint32_t capacity_buses = 0)
        : bytes_(state_block_bytes(capacity_tracks, capacity_buses)),
          data_(::operator new(bytes_, std::align_val_t{64})) {}
    ~StateBlockMemory() { release(); }
    StateBlockMemory(const StateBlockMemory&) = delete;
    StateBlockMemory& operator=(const StateBlockMemory&) = delete;
    StateBlockMemory(StateBlockMemory&& o) noexcept : bytes_(o.bytes_), data_(o.data_) {
        o.data_ = nullptr;
        o.bytes_ = 0;
    }
    StateBlockMemory& operator=(StateBlockMemory&& o) noexcept {
        if (this != &o) {
            release();
            bytes_ = o.bytes_;
            data_ = o.data_;
            o.data_ = nullptr;
            o.bytes_ = 0;
        }
        return *this;
    }

    void* data() { return data_; }
    const void* data() const { return data_; }
    std::size_t bytes() const { return bytes_; }

private:
    void release() {
        if (data_ != nullptr) ::operator delete(data_, std::align_val_t{64});
        data_ = nullptr;
    }
    std::size_t bytes_ = 0;
    void* data_ = nullptr;
};

// What one publish writes, apart from the peaks.
struct TransportFields {
    TransportState state = TransportState::Stopped;
    int32_t take = 0;
    uint64_t playhead = 0;
    uint32_t xruns = 0;
    uint32_t overruns = 0;
    uint32_t clock_steps = 0;
    uint32_t health_flags = 0;
    uint32_t inputs_connected = 0;
    uint32_t buffer_frames = 0;
    uint32_t compensation_frames = 0;
    uint32_t compensation_shortfall_frames = 0;
    uint32_t transport_flags = 0;
    uint32_t playback_misses = 0;
};

struct InsertFields {
    uint32_t flags = 0;
    uint32_t latency_frames = 0;
    uint32_t misses = 0;
    uint32_t worst_run_us = 0;
    uint32_t nonfinite = 0;
    uint32_t work_refused = 0;
    uint32_t touches_unmapped = 0;   // layout 9
};

struct TrackFields {
    uint32_t flags = 0;
    float gain = 1.0f;
    uint32_t overruns = 0;
    uint32_t clip_count = 0;
    uint32_t latency_frames = 0;
    InsertFields inserts[kInsertSlots];
    uint32_t touches_lost = 0;       // layout 9
};

// Layout 10: one aux bus's return.
struct BusFields {
    uint32_t latency_frames = 0;
    InsertFields inserts[kInsertSlots];
};

// Layout 10: what one publish writes of the buses and the Master's chain.
// `buses` has bus_count entries and `peaks` kPostPeakSides per bus, bus by
// bus; a null `peaks` publishes silence, still tagged with the tick.
// bus_count past the block's capacity_buses is cut to it.
struct MixBusFields {
    uint32_t bus_count = 0;
    const BusFields* buses = nullptr;
    const float* peaks = nullptr;
    uint32_t master_latency_frames = 0;
    InsertFields master_inserts[kInsertSlots];
};

// The writer's side. Not a thread: the publisher (engine/control) and
// FakeEngine call it from their own. One writer per block, ever.
class StateWriter {
public:
    // Constructs the block in `memory` (state_block_bytes(capacity) bytes,
    // 64-byte aligned) and leaves it valid and empty: heartbeat 0, nothing
    // published. Returns false, writing nothing, if the memory is too small
    // or misaligned.
    // `capacity_buses` (layout 10): BusState entries after the tracks.
    bool init(void* memory, std::size_t bytes, uint32_t capacity_tracks,
              uint32_t track_count, uint64_t publish_period_ns, uint32_t capacity_buses = 0);

    // One publish: the seqlock section, then the insert counters and the
    // peaks, then the heartbeat.
    // `tracks` and `peaks` have track_count entries, `bus_peaks`
    // kBusPeakSides, `post_peaks` kPostPeakSides per track, track by track;
    // a null `bus_peaks` or `post_peaks` publishes silence, still tagged
    // with the tick. `buses` (layout 10): the aux returns and the Master's
    // chain; null publishes no bus, silent and with empty slots. Short and
    // bounded: it never loops and never waits for a reader.
    void publish(const TransportFields& transport, const TrackFields* tracks,
                 const float* peaks, const float* bus_peaks = nullptr,
                 const float* post_peaks = nullptr, const MixBusFields* buses = nullptr);

    // Layout 11: the device set's interfaces, `count` entries, the slots past
    // it cleared. Words stored on their own, outside the seqlock. Never waits.
    void publish_interfaces(const InterfaceFields* interfaces, uint32_t count);

    // Layout 8: the meters' loudness, `tracks` track_count entries, after
    // publish() on the same thread. A null `master` or `tracks` leaves what
    // was last written. Never loops, never waits.
    void publish_meters(const MeterFields* master, const MeterFields* tracks);

    // Layout 14 (ADR-0354): the monitor tap's readings, and its scope ring,
    // which this writer's thread alone fills (scope_ring_write/_switch).
    void publish_monitor_tap(const MeterFields& readings);
    ScopeRing* scope_ring() { return scope_; }

    // A publish that stops after opening the seqlock, for the test that a
    // reader gives up and says "stale" instead of spinning. finish_write()
    // closes it.
    void begin_write_for_test();
    void finish_write_for_test();

    uint64_t ticks() const { return tick_; }
    uint32_t track_count() const { return track_count_; }

private:
    // Inside the seqlock section: a slot's flags and latency, stored only
    // when they changed since `published`.
    static void store_slots(InsertState* to, const InsertFields* from, InsertFields* published);
    // Outside it: the counters, the same way.
    static void store_counters(InsertState* to, const InsertFields* from, InsertFields* published);
    void publish_buses_locked(const MixBusFields* buses);
    void publish_bus_counters(const MixBusFields* buses);
    void publish_bus_peaks(const MixBusFields* buses, uint64_t tick);

    StateHeader* header_ = nullptr;
    TrackState* tracks_ = nullptr;
    BusState* buses_ = nullptr;
    InterfaceState* interfaces_ = nullptr;
    MonitorTapState* monitor_tap_ = nullptr;
    ScopeRing* scope_ = nullptr;
    uint32_t capacity_buses_ = 0;
    uint32_t track_count_ = 0;
    uint64_t tick_ = 0;
    // What the block's insert slots hold, so a publish stores only the
    // slots that changed (see publish()). Sized by init(), never by publish.
    std::unique_ptr<InsertFields[]> inserts_;
    // The same for the buses' slots, then the Master's kInsertSlots.
    std::unique_ptr<InsertFields[]> bus_inserts_;
    // The same for each track's touches_lost.
    std::unique_ptr<uint32_t[]> touches_lost_;
};

// Where the TrackState array starts in a block.
inline TrackState* state_tracks(void* block) {
    return reinterpret_cast<TrackState*>(static_cast<unsigned char*>(block) +
                                         state_header_bytes());
}
inline const TrackState* state_tracks(const void* block) {
    return reinterpret_cast<const TrackState*>(static_cast<const unsigned char*>(block) +
                                               state_header_bytes());
}

// Where the BusState array starts in a block of `capacity_tracks` tracks.
inline BusState* state_buses(void* block, uint32_t capacity_tracks) {
    return reinterpret_cast<BusState*>(static_cast<unsigned char*>(block) + state_header_bytes() +
                                       std::size_t{capacity_tracks} * sizeof(TrackState));
}
inline const BusState* state_buses(const void* block, uint32_t capacity_tracks) {
    return reinterpret_cast<const BusState*>(static_cast<const unsigned char*>(block) +
                                             state_header_bytes() +
                                             std::size_t{capacity_tracks} * sizeof(TrackState));
}

// Where the kMaxInterfaces InterfaceState entries start (layout 11).
inline InterfaceState* state_interfaces(void* block, uint32_t capacity_tracks,
                                        uint32_t capacity_buses) {
    return reinterpret_cast<InterfaceState*>(
        reinterpret_cast<unsigned char*>(state_buses(block, capacity_tracks)) +
        std::size_t{capacity_buses} * sizeof(BusState));
}
inline const InterfaceState* state_interfaces(const void* block, uint32_t capacity_tracks,
                                              uint32_t capacity_buses) {
    return reinterpret_cast<const InterfaceState*>(
        reinterpret_cast<const unsigned char*>(state_buses(block, capacity_tracks)) +
        std::size_t{capacity_buses} * sizeof(BusState));
}

}  // namespace sonora::api
