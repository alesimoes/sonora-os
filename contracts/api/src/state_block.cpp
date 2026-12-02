// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/state_block.h"

#include "sonora/api/state_monitor.h"

#include <cstdint>
#include <cstring>
#include <new>

namespace sonora::api {

namespace {

uint64_t pack_peak(uint64_t tick, float peak) {
    uint32_t bits = 0;
    std::memcpy(&bits, &peak, sizeof bits);
    return (tick & 0xFFFFFFFFull) << 32 | bits;
}

void store_meter(MeterState& to, const MeterFields& from) {
    constexpr auto rel = std::memory_order_release;
    to.momentary.store(from.momentary, rel);
    to.short_term.store(from.short_term, rel);
    to.max_momentary.store(from.max_momentary, rel);
    to.max_short_term.store(from.max_short_term, rel);
    to.integrated.store(from.integrated, rel);
    to.range_lu.store(from.range_lu, rel);
    to.true_peak_max_db.store(from.true_peak_max_db, rel);
    to.nonfinite.store(from.nonfinite, rel);
    to.correlation.store(from.correlation, rel);
    to.balance_lr_db.store(from.balance_lr_db, rel);
    to.balance_ms_db.store(from.balance_ms_db, rel);
}

void init_meter(MeterState& m) {
    const MeterFields none;
    store_meter(m, none);
}

void init_slots(InsertState* slots) {
    for (uint32_t k = 0; k < kInsertSlots; ++k) {
        InsertState& in = slots[k];
        in.flags.store(0, std::memory_order_relaxed);
        in.latency_frames.store(0, std::memory_order_relaxed);
        in.misses.store(0, std::memory_order_relaxed);
        in.worst_run_us.store(0, std::memory_order_relaxed);
        in.nonfinite.store(0, std::memory_order_relaxed);
        in.work_refused.store(0, std::memory_order_relaxed);
        in.touches_unmapped.store(0, std::memory_order_relaxed);
    }
}

void init_ring(PeakRing& ring) {
    for (auto& s : ring.entries) s.store(0, std::memory_order_relaxed);
}

// The Master's slots when a publish names no buses: empty, as they would be.
const InsertFields kNoSlots[kInsertSlots] = {};

uint32_t bus_count_of(const MixBusFields* buses, uint32_t capacity) {
    if (buses == nullptr || buses->buses == nullptr) return 0;
    return buses->bus_count < capacity ? buses->bus_count : capacity;
}

}  // namespace

bool StateWriter::init(void* memory, std::size_t bytes, uint32_t capacity_tracks,
                       uint32_t track_count, uint64_t publish_period_ns, uint32_t capacity_buses) {
    if (memory == nullptr || reinterpret_cast<std::uintptr_t>(memory) % 64 != 0) return false;
    const std::size_t need = state_block_bytes(capacity_tracks, capacity_buses);
    if (bytes < need || track_count > capacity_tracks) return false;
    std::memset(memory, 0, need);
    auto* h = new (memory) StateHeader;
    h->magic = kStateMagic;
    h->layout_version = kStateLayoutVersion;
    h->capacity_tracks = capacity_tracks;
    h->peak_slots = kPeakSlots;
    h->publish_period_ns = publish_period_ns;
    h->block_bytes = need;
    h->capacity_buses = capacity_buses;
    h->bus_count.store(0, std::memory_order_relaxed);
    h->master_latency_frames.store(0, std::memory_order_relaxed);
    init_slots(h->master_inserts);
    h->track_count.store(track_count, std::memory_order_relaxed);
    h->heartbeat.store(0, std::memory_order_relaxed);
    h->seq.store(0, std::memory_order_relaxed);
    h->transport_state.store(0, std::memory_order_relaxed);
    h->take.store(0, std::memory_order_relaxed);
    h->playhead.store(0, std::memory_order_relaxed);
    h->xruns.store(0, std::memory_order_relaxed);
    h->overruns.store(0, std::memory_order_relaxed);
    h->clock_steps.store(0, std::memory_order_relaxed);
    h->health_flags.store(0, std::memory_order_relaxed);
    h->inputs_connected.store(0, std::memory_order_relaxed);
    h->buffer_frames.store(0, std::memory_order_relaxed);
    h->compensation_frames.store(0, std::memory_order_relaxed);
    h->compensation_shortfall_frames.store(0, std::memory_order_relaxed);
    h->transport_flags.store(0, std::memory_order_relaxed);
    h->playback_misses.store(0, std::memory_order_relaxed);
    for (PeakRing& ring : h->bus_peaks) {
        for (auto& s : ring.entries) s.store(0, std::memory_order_relaxed);
    }

    init_meter(h->master_meter);

    TrackState* t = state_tracks(memory);
    for (uint32_t i = 0; i < capacity_tracks; ++i) {
        auto* ts = new (&t[i]) TrackState;
        ts->flags.store(0, std::memory_order_relaxed);
        ts->gain.store(1.0f, std::memory_order_relaxed);
        ts->overruns.store(0, std::memory_order_relaxed);
        ts->clip_count.store(0, std::memory_order_relaxed);
        ts->latency_frames.store(0, std::memory_order_relaxed);
        for (auto& s : ts->peaks.entries) s.store(0, std::memory_order_relaxed);
        for (PeakRing& ring : ts->post_peaks) {
            for (auto& s : ring.entries) s.store(0, std::memory_order_relaxed);
        }
        init_meter(ts->meter);
        ts->touches_lost.store(0, std::memory_order_relaxed);
        init_slots(ts->inserts);
    }
    BusState* b = state_buses(memory, capacity_tracks);
    for (uint32_t i = 0; i < capacity_buses; ++i) {
        auto* bs = new (&b[i]) BusState;
        bs->latency_frames.store(0, std::memory_order_relaxed);
        for (PeakRing& ring : bs->peaks) init_ring(ring);
        init_slots(bs->inserts);
    }
    InterfaceState* in = state_interfaces(memory, capacity_tracks, capacity_buses);
    for (uint32_t i = 0; i < kMaxInterfaces; ++i) store_interface(*new (&in[i]) InterfaceState, {});
    // Layout 14: the tap reads "none yet", the ring is empty and names Off.
    MonitorTapState* tap = new (state_monitor_tap(memory, capacity_tracks, capacity_buses))
        MonitorTapState;
    init_meter(tap->meter);
    ScopeRing* scope = new (state_scope_ring(memory, capacity_tracks, capacity_buses)) ScopeRing;
    scope->write_count.store(0, std::memory_order_relaxed);
    scope->generation_start.store(0, std::memory_order_relaxed);
    scope->generation.store(0, std::memory_order_relaxed);
    scope->source_kind.store(static_cast<uint32_t>(MonitorSourceKind::Off),
                             std::memory_order_relaxed);
    scope->source_id.store(0, std::memory_order_relaxed);
    scope->decimation.store(1, std::memory_order_relaxed);
    scope->sample_rate.store(0, std::memory_order_relaxed);
    for (auto& slot : scope->pairs) slot.store(0, std::memory_order_relaxed);
    // Everything above happens-before a reader that learns of the block
    // through whatever hands it over (a thread start, a mutex, SCM_RIGHTS).

    header_ = h;
    tracks_ = t;
    buses_ = b;
    interfaces_ = in;
    monitor_tap_ = tap;
    scope_ = scope;
    capacity_buses_ = capacity_buses;
    track_count_ = track_count;
    tick_ = 0;
    // Value-initialised: zero, as the block's slots are now.
    inserts_.reset(new InsertFields[std::size_t{capacity_tracks} * kInsertSlots]());
    bus_inserts_.reset(new InsertFields[(std::size_t{capacity_buses} + 1) * kInsertSlots]());
    touches_lost_.reset(new uint32_t[capacity_tracks]());
    return true;
}

void StateWriter::store_slots(InsertState* to, const InsertFields* from, InsertFields* published) {
    constexpr auto rel = std::memory_order_release;
    for (uint32_t k = 0; k < kInsertSlots; ++k) {
        if (from[k].flags == published[k].flags &&
            from[k].latency_frames == published[k].latency_frames) {
            continue;
        }
        to[k].flags.store(from[k].flags, rel);
        to[k].latency_frames.store(from[k].latency_frames, rel);
        published[k].flags = from[k].flags;
        published[k].latency_frames = from[k].latency_frames;
    }
}

void StateWriter::store_counters(InsertState* to, const InsertFields* from,
                                 InsertFields* published) {
    constexpr auto rel = std::memory_order_release;
    for (uint32_t k = 0; k < kInsertSlots; ++k) {
        const InsertFields& f = from[k];
        InsertFields& was = published[k];
        if (f.misses != was.misses) to[k].misses.store(f.misses, rel);
        if (f.worst_run_us != was.worst_run_us) to[k].worst_run_us.store(f.worst_run_us, rel);
        if (f.nonfinite != was.nonfinite) to[k].nonfinite.store(f.nonfinite, rel);
        if (f.work_refused != was.work_refused) to[k].work_refused.store(f.work_refused, rel);
        if (f.touches_unmapped != was.touches_unmapped) {
            to[k].touches_unmapped.store(f.touches_unmapped, rel);
        }
        was.misses = f.misses;
        was.worst_run_us = f.worst_run_us;
        was.nonfinite = f.nonfinite;
        was.work_refused = f.work_refused;
        was.touches_unmapped = f.touches_unmapped;
    }
}

void StateWriter::publish_buses_locked(const MixBusFields* buses) {
    constexpr auto rel = std::memory_order_release;
    const uint32_t n = bus_count_of(buses, capacity_buses_);
    header_->bus_count.store(n, rel);
    for (uint32_t i = 0; i < n; ++i) {
        buses_[i].latency_frames.store(buses->buses[i].latency_frames, rel);
        store_slots(buses_[i].inserts, buses->buses[i].inserts,
                    &bus_inserts_[std::size_t{i} * kInsertSlots]);
    }
    header_->master_latency_frames.store(buses != nullptr ? buses->master_latency_frames : 0, rel);
    store_slots(header_->master_inserts, buses != nullptr ? buses->master_inserts : kNoSlots,
                &bus_inserts_[std::size_t{capacity_buses_} * kInsertSlots]);
}

void StateWriter::publish_bus_counters(const MixBusFields* buses) {
    const uint32_t n = bus_count_of(buses, capacity_buses_);
    for (uint32_t i = 0; i < n; ++i) {
        store_counters(buses_[i].inserts, buses->buses[i].inserts,
                       &bus_inserts_[std::size_t{i} * kInsertSlots]);
    }
    store_counters(header_->master_inserts, buses != nullptr ? buses->master_inserts : kNoSlots,
                   &bus_inserts_[std::size_t{capacity_buses_} * kInsertSlots]);
}

void StateWriter::publish_bus_peaks(const MixBusFields* buses, uint64_t tick) {
    const uint32_t n = bus_count_of(buses, capacity_buses_);
    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t side = 0; side < kPostPeakSides; ++side) {
            const float peak = buses->peaks != nullptr
                                   ? buses->peaks[std::size_t{i} * kPostPeakSides + side]
                                   : 0.0f;
            buses_[i].peaks[side].entries[tick % kPeakSlots].store(pack_peak(tick, peak),
                                                                   std::memory_order_release);
        }
    }
}

void StateWriter::publish(const TransportFields& transport, const TrackFields* tracks,
                          const float* peaks, const float* bus_peaks,
                          const float* post_peaks, const MixBusFields* buses) {
    if (header_ == nullptr) return;
    StateHeader& h = *header_;
    // The seqlock without standalone fences, which ThreadSanitizer cannot
    // see: every field is stored with release, so a reader that acquires
    // any new value also sees the odd sequence stored before it, and its
    // second look at the sequence fails. On x86-64 a release store is a
    // plain store; it costs nothing over relaxed.
    constexpr auto rel = std::memory_order_release;
    const uint64_t s = h.seq.load(std::memory_order_relaxed);
    h.seq.store(s + 1, std::memory_order_relaxed);

    h.transport_state.store(static_cast<uint32_t>(transport.state), rel);
    h.take.store(transport.take, rel);
    h.playhead.store(transport.playhead, rel);
    h.xruns.store(transport.xruns, rel);
    h.overruns.store(transport.overruns, rel);
    h.clock_steps.store(transport.clock_steps, rel);
    h.health_flags.store(transport.health_flags, rel);
    h.inputs_connected.store(transport.inputs_connected, rel);
    h.buffer_frames.store(transport.buffer_frames, rel);
    h.compensation_frames.store(transport.compensation_frames, rel);
    h.compensation_shortfall_frames.store(transport.compensation_shortfall_frames, rel);
    h.transport_flags.store(transport.transport_flags, rel);
    h.playback_misses.store(transport.playback_misses, rel);
    for (uint32_t i = 0; i < track_count_; ++i) {
        TrackState& t = tracks_[i];
        t.flags.store(tracks[i].flags, rel);
        t.gain.store(tracks[i].gain, rel);
        t.overruns.store(tracks[i].overruns, rel);
        t.clip_count.store(tracks[i].clip_count, rel);
        t.latency_frames.store(tracks[i].latency_frames, rel);
        // Twenty fields a track that seldom move (a fault, a latency change,
        // an edit): stored only when they changed. Every store lengthens the
        // section a reader retries around, and storing them all on every
        // publish starved a 60 Hz reader under TSan on a two-core runner.
        // A slot left alone holds the value it would have been given.
        store_slots(t.inserts, tracks[i].inserts, &inserts_[std::size_t{i} * kInsertSlots]);
    }
    publish_buses_locked(buses);
    h.seq.store(s + 2, rel);

    // The counters move on most publishes once hosts run, so they are kept
    // out of the section; changed-only still saves the cache lines.
    for (uint32_t i = 0; i < track_count_; ++i) {
        store_counters(tracks_[i].inserts, tracks[i].inserts,
                       &inserts_[std::size_t{i} * kInsertSlots]);
        if (tracks[i].touches_lost != touches_lost_[i]) {
            tracks_[i].touches_lost.store(tracks[i].touches_lost, rel);
            touches_lost_[i] = tracks[i].touches_lost;
        }
    }
    publish_bus_counters(buses);

    // The slots before the heartbeat: a reader that sees tick n finds every
    // slot up to n written.
    const uint64_t tick = tick_ + 1;
    for (uint32_t i = 0; i < track_count_; ++i) {
        tracks_[i].peaks.entries[tick % kPeakSlots].store(pack_peak(tick, peaks[i]),
                                                        std::memory_order_release);
        for (uint32_t side = 0; side < kPostPeakSides; ++side) {
            const float peak =
                post_peaks != nullptr ? post_peaks[std::size_t{i} * kPostPeakSides + side] : 0.0f;
            tracks_[i].post_peaks[side].entries[tick % kPeakSlots].store(
                pack_peak(tick, peak), std::memory_order_release);
        }
    }
    for (uint32_t side = 0; side < kBusPeakSides; ++side) {
        const float peak = bus_peaks != nullptr ? bus_peaks[side] : 0.0f;
        h.bus_peaks[side].entries[tick % kPeakSlots].store(pack_peak(tick, peak),
                                                         std::memory_order_release);
    }
    publish_bus_peaks(buses, tick);
    h.heartbeat.store(tick, std::memory_order_release);
    tick_ = tick;
}

void StateWriter::publish_meters(const MeterFields* master, const MeterFields* tracks) {
    if (header_ == nullptr) return;
    if (master != nullptr) store_meter(header_->master_meter, *master);
    if (tracks == nullptr) return;
    for (uint32_t i = 0; i < track_count_; ++i) store_meter(tracks_[i].meter, tracks[i]);
}

void StateWriter::publish_monitor_tap(const MeterFields& readings) {
    if (monitor_tap_ != nullptr) store_meter(monitor_tap_->meter, readings);
}

void StateWriter::begin_write_for_test() {
    const uint64_t s = header_->seq.load(std::memory_order_relaxed);
    header_->seq.store(s + 1, std::memory_order_release);
}

void StateWriter::finish_write_for_test() {
    const uint64_t s = header_->seq.load(std::memory_order_relaxed);
    header_->seq.store(s + 1, std::memory_order_release);
}

void StateWriter::publish_interfaces(const InterfaceFields* interfaces, uint32_t count) {
    if (interfaces_ == nullptr) return;
    const uint32_t n = interfaces == nullptr ? 0 : (count < kMaxInterfaces ? count : kMaxInterfaces);
    for (uint32_t i = 0; i < kMaxInterfaces; ++i) {
        store_interface(interfaces_[i], i < n ? interfaces[i] : InterfaceFields{});
    }
}

}  // namespace sonora::api
