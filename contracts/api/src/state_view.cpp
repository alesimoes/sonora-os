// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/state_view.h"

#include "sonora/api/state_monitor.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace sonora::api {

namespace {

// The seqlock read: `read` copies the fields with acquire loads, and the
// copy counts only if the sequence was even and unchanged around it (see
// StateWriter::publish for why no fence is needed).
//
// Bounded in attempts and in time. A read that finds the writer inside a
// section waits it out, a few yields and then short sleeps so a writer
// that was preempted there gets the core back, and gives up once it has
// seen that same section open for kMaxReadWaitNs. A read the writer
// overtook retries at once: the writer was running, and its next gap is
// moments away.
//
// The time is that one section's, not the read's. Under load the reader is
// descheduled too, and a read timed from its start went stale whenever the
// reader came back past the deadline to find an ordinary section open.
//
// A writer that died mid-section (after M7, another process) leaves the
// sequence odd for good; `stuck` remembers the odd value a read gave up
// on, and a read that finds the same one gives up at once, so a dead writer
// costs one slow read, not one per track per tick.
template <typename Read>
bool seqlock_read(const StateHeader& h, uint64_t& stuck, uint64_t& retries, Read read) {
    using Clock = std::chrono::steady_clock;
    uint64_t open = 0;   // the odd sequence being waited out
    Clock::time_point open_since{};
    int waits = 0;
    for (int attempt = 0; attempt < StateView::kMaxRetries; ++attempt) {
        if (attempt > 0) ++retries;
        const uint64_t s1 = h.seq.load(std::memory_order_acquire);
        if ((s1 & 1) == 0) {
            read();
            if (h.seq.load(std::memory_order_relaxed) == s1) {
                stuck = 0;
                return true;
            }
            continue;
        }
        if (s1 == stuck) return false;
        const Clock::time_point now = Clock::now();
        if (s1 != open) {
            open = s1;
            open_since = now;
        } else if (now - open_since >= std::chrono::nanoseconds(StateView::kMaxReadWaitNs)) {
            break;
        }
        if (waits++ < 16) {
            std::this_thread::yield();
        } else {
            std::this_thread::sleep_for(std::chrono::microseconds(20));
        }
    }
    stuck = open;
    return false;
}

void read_transport(const StateHeader& h, TransportSnapshot& s) {
    constexpr auto acq = std::memory_order_acquire;
    s.state = static_cast<TransportState>(h.transport_state.load(acq));
    s.take = h.take.load(acq);
    s.playhead = h.playhead.load(acq);
    s.xruns = h.xruns.load(acq);
    s.overruns = h.overruns.load(acq);
    s.clock_steps = h.clock_steps.load(acq);
    s.health_flags = h.health_flags.load(acq);
    s.inputs_connected = h.inputs_connected.load(acq);
    s.buffer_frames = h.buffer_frames.load(acq);
    s.compensation_frames = h.compensation_frames.load(acq);
    s.compensation_shortfall_frames = h.compensation_shortfall_frames.load(acq);
    s.transport_flags = h.transport_flags.load(acq);
    s.playback_misses = h.playback_misses.load(acq);
}

void read_track(const TrackState& t, TrackSnapshot& s) {
    constexpr auto acq = std::memory_order_acquire;
    s.flags = t.flags.load(acq);
    s.gain = t.gain.load(acq);
    s.overruns = t.overruns.load(acq);
    s.clip_count = t.clip_count.load(acq);
    s.latency_frames = t.latency_frames.load(acq);
    for (uint32_t k = 0; k < kInsertSlots; ++k) {
        const InsertState& from = t.inserts[k];
        InsertSnapshot& to = s.inserts[k];
        to.flags = from.flags.load(acq);
        to.latency_frames = from.latency_frames.load(acq);
    }
}

// Outside the seqlock read, so they do not lengthen the window a publish
// can collide with; each is one word and needs no other.
// A strip's insert counters, a track's, a return's or the Master's.
void read_slot_counters(const InsertState* from, std::array<InsertSnapshot, kInsertSlots>& to) {
    constexpr auto acq = std::memory_order_acquire;
    for (uint32_t k = 0; k < kInsertSlots; ++k) {
        to[k].misses = from[k].misses.load(acq);
        to[k].worst_run_us = from[k].worst_run_us.load(acq);
        to[k].nonfinite = from[k].nonfinite.load(acq);
        to[k].work_refused = from[k].work_refused.load(acq);
        to[k].touches_unmapped = from[k].touches_unmapped.load(acq);
    }
}

void read_insert_counters(const TrackState& t, TrackSnapshot& s) {
    read_slot_counters(t.inserts, s.inserts);
    s.touches_lost = t.touches_lost.load(std::memory_order_acquire);
}

void read_slots(const InsertState* from, std::array<InsertSnapshot, kInsertSlots>& to) {
    constexpr auto acq = std::memory_order_acquire;
    for (uint32_t k = 0; k < kInsertSlots; ++k) {
        to[k].flags = from[k].flags.load(acq);
        to[k].latency_frames = from[k].latency_frames.load(acq);
    }
}

void read_bus(const BusState& b, BusSnapshot& s) {
    s.latency_frames = b.latency_frames.load(std::memory_order_acquire);
    read_slots(b.inserts, s.inserts);
}

void read_master(const StateHeader& h, MasterSnapshot& s) {
    s.latency_frames = h.master_latency_frames.load(std::memory_order_acquire);
    read_slots(h.master_inserts, s.inserts);
}

// A value the writer never writes is a torn or foreign block.
bool known_state(TransportState s) {
    return s == TransportState::Stopped || s == TransportState::Rolling ||
           s == TransportState::Recording;
}

}  // namespace

bool StateView::attach(const void* block, std::size_t bytes, std::string& error) {
    header_ = nullptr;
    tracks_ = nullptr;
    buses_ = nullptr;
    if (block == nullptr || bytes < sizeof(StateHeader)) {
        error = "the engine's state block is missing or too small to hold a header";
        return false;
    }
    const auto* h = static_cast<const StateHeader*>(block);
    if (h->magic != kStateMagic) {
        error = "the memory handed over is not an engine state block";
        return false;
    }
    if (h->layout_version != kStateLayoutVersion) {
        error = "the engine's state block is layout version " +
                std::to_string(h->layout_version) + " where this interface reads version " +
                std::to_string(kStateLayoutVersion) +
                "; install an interface and an engine from the same build";
        return false;
    }
    if (h->peak_slots != kPeakSlots || h->block_bytes != state_block_bytes(h->capacity_tracks, h->capacity_buses) ||
        bytes < h->block_bytes) {
        error = "the engine's state block is " + std::to_string(bytes) +
                " bytes, which does not match the size its header declares";
        return false;
    }
    if (h->track_count.load(std::memory_order_acquire) > h->capacity_tracks) {
        error = "the engine's state block counts more tracks than it has room for";
        return false;
    }
    header_ = h;
    tracks_ = state_tracks(block);
    buses_ = state_buses(block, h->capacity_tracks);
    // From now on, not from the start of the session: a reader that attaches
    // late is not shown every peak since the engine started.
    const uint64_t now = h->heartbeat.load(std::memory_order_acquire);
    cursors_.assign(h->capacity_tracks, now);
    bus_cursors_.fill(now);
    post_cursors_.assign(std::size_t{h->capacity_tracks} * kPostPeakSides, now);
    aux_cursors_.assign(std::size_t{h->capacity_buses} * kPostPeakSides, now);
    seen_any_ = false;
    return true;
}

uint32_t StateView::track_count() const {
    if (header_ == nullptr) return 0;
    return std::min(header_->track_count.load(std::memory_order_acquire),
                    header_->capacity_tracks);
}

uint32_t StateView::bus_count() const {
    if (header_ == nullptr) return 0;
    return std::min(header_->bus_count.load(std::memory_order_acquire), header_->capacity_buses);
}

uint64_t StateView::publish_period_ns() const {
    return header_ == nullptr ? 0 : header_->publish_period_ns;
}

TransportSnapshot StateView::transport() const {
    TransportSnapshot out;
    if (header_ == nullptr) {
        out.stale = true;
        return out;
    }
    const StateHeader& h = *header_;
    TransportSnapshot s;
    const bool ok = seqlock_read(h, stuck_seq_, retries_, [&]() { read_transport(h, s); });
    if (!ok) {
        ++stale_reads_;
        out.stale = true;
        out.heartbeat = h.heartbeat.load(std::memory_order_acquire);
        return out;
    }
    // Stale rather than draw a fourth transport state.
    if (!known_state(s.state)) {
        out.stale = true;
        return out;
    }
    s.heartbeat = h.heartbeat.load(std::memory_order_acquire);
    return s;
}

TrackSnapshot StateView::track(uint32_t index) const {
    TrackSnapshot out;
    if (header_ == nullptr || index >= track_count()) {
        out.stale = true;
        return out;
    }
    const TrackState& t = tracks_[index];
    TrackSnapshot s;
    const bool ok = seqlock_read(*header_, stuck_seq_, retries_, [&]() { read_track(t, s); });
    if (!ok) {
        ++stale_reads_;
        out.stale = true;
        return out;
    }
    read_insert_counters(t, s);
    return s;
}

BusSnapshot StateView::bus(uint32_t index) const {
    BusSnapshot out;
    if (header_ == nullptr || index >= bus_count()) {
        out.stale = true;
        return out;
    }
    const BusState& b = buses_[index];
    BusSnapshot s;
    if (!seqlock_read(*header_, stuck_seq_, retries_, [&]() { read_bus(b, s); })) {
        ++stale_reads_;
        out.stale = true;
        return out;
    }
    read_slot_counters(b.inserts, s.inserts);
    return s;
}

MasterSnapshot StateView::master() const {
    MasterSnapshot out;
    if (header_ == nullptr) {
        out.stale = true;
        return out;
    }
    MasterSnapshot s;
    if (!seqlock_read(*header_, stuck_seq_, retries_, [&]() { read_master(*header_, s); })) {
        ++stale_reads_;
        out.stale = true;
        return out;
    }
    read_slot_counters(header_->master_inserts, s.inserts);
    return s;
}

void StateView::frame(StateFrame& out) const {
    const uint32_t n = track_count();
    out.tracks.resize(n);
    // Read before the section: a count that grows under it leaves the new
    // bus to the next frame, never a slot past the vector.
    const uint32_t nb = bus_count();
    out.buses.resize(nb);
    const auto all_stale = [&out]() {
        out.transport = TransportSnapshot{};
        out.transport.stale = true;
        for (TrackSnapshot& t : out.tracks) {
            t = TrackSnapshot{};
            t.stale = true;
        }
        for (BusSnapshot& b : out.buses) {
            b = BusSnapshot{};
            b.stale = true;
        }
        out.master = MasterSnapshot{};
        out.master.stale = true;
    };
    if (header_ == nullptr) {
        all_stale();
        return;
    }
    const StateHeader& h = *header_;
    const bool ok = seqlock_read(h, stuck_seq_, retries_, [&]() {
        read_transport(h, out.transport);
        for (uint32_t i = 0; i < n; ++i) read_track(tracks_[i], out.tracks[i]);
        for (uint32_t i = 0; i < nb; ++i) read_bus(buses_[i], out.buses[i]);
        read_master(h, out.master);
    });
    if (!ok || !known_state(out.transport.state)) {
        if (!ok) ++stale_reads_;
        all_stale();
        out.transport.heartbeat = h.heartbeat.load(std::memory_order_acquire);
        return;
    }
    out.transport.stale = false;
    for (uint32_t i = 0; i < n; ++i) {
        out.tracks[i].stale = false;
        read_insert_counters(tracks_[i], out.tracks[i]);
    }
    for (uint32_t i = 0; i < nb; ++i) {
        out.buses[i].stale = false;
        read_slot_counters(buses_[i].inserts, out.buses[i].inserts);
    }
    out.master.stale = false;
    read_slot_counters(h.master_inserts, out.master.inserts);
    out.transport.heartbeat = h.heartbeat.load(std::memory_order_acquire);
}

float StateView::take_peak(uint32_t index) {
    if (header_ == nullptr || index >= track_count()) return 0.0f;
    return take_from(tracks_[index].peaks, cursors_[index]);
}

float StateView::take_bus_peak(uint32_t side) {
    if (header_ == nullptr || side >= kBusPeakSides) return 0.0f;
    return take_from(header_->bus_peaks[side], bus_cursors_[side]);
}

float StateView::take_post_peak(uint32_t index, uint32_t side) {
    if (header_ == nullptr || index >= track_count() || side >= kPostPeakSides) return 0.0f;
    return take_from(tracks_[index].post_peaks[side],
                     post_cursors_[std::size_t{index} * kPostPeakSides + side]);
}

float StateView::take_aux_peak(uint32_t index, uint32_t side) {
    if (header_ == nullptr || index >= bus_count() || side >= kPostPeakSides) return 0.0f;
    return take_from(buses_[index].peaks[side],
                     aux_cursors_[std::size_t{index} * kPostPeakSides + side]);
}

namespace {
MeterFields load_meter(const MeterState& m) {
    MeterFields f;
    f.momentary = m.momentary.load(std::memory_order_acquire);
    f.short_term = m.short_term.load(std::memory_order_acquire);
    f.max_momentary = m.max_momentary.load(std::memory_order_acquire);
    f.max_short_term = m.max_short_term.load(std::memory_order_acquire);
    f.integrated = m.integrated.load(std::memory_order_acquire);
    f.range_lu = m.range_lu.load(std::memory_order_acquire);
    f.true_peak_max_db = m.true_peak_max_db.load(std::memory_order_acquire);
    f.nonfinite = m.nonfinite.load(std::memory_order_acquire);
    f.correlation = m.correlation.load(std::memory_order_acquire);
    f.balance_lr_db = m.balance_lr_db.load(std::memory_order_acquire);
    f.balance_ms_db = m.balance_ms_db.load(std::memory_order_acquire);
    return f;
}
}  // namespace

MeterFields StateView::master_meter() const {
    return header_ == nullptr ? MeterFields{} : load_meter(header_->master_meter);
}

MeterFields StateView::monitor_tap() const {
    return header_ == nullptr ? MeterFields{} : load_meter(state_monitor_tap(*header_)->meter);
}

const ScopeRing* StateView::scope_ring() const {
    return header_ == nullptr ? nullptr : state_scope_ring(*header_);
}

MeterFields StateView::track_meter(uint32_t index) const {
    return header_ == nullptr || index >= track_count() ? MeterFields{}
                                                       : load_meter(tracks_[index].meter);
}

float StateView::take_from(const PeakRing& ring, uint64_t& cursor) const {
    const uint64_t now = header_->heartbeat.load(std::memory_order_acquire);
    if (now <= cursor) return 0.0f;
    const uint64_t first = std::max(cursor + 1, now >= kPeakSlots ? now - kPeakSlots + 1 : 1);
    float peak = 0.0f;
    for (uint64_t tick = first; tick <= now; ++tick) {
        const uint64_t v = ring.entries[tick % kPeakSlots].load(std::memory_order_acquire);
        // A newer tick has taken the slot: this reader fell a whole ring
        // behind while reading. The newer value is read on the next call.
        if ((v >> 32) != (tick & 0xFFFFFFFFull)) continue;
        const uint32_t bits = static_cast<uint32_t>(v & 0xFFFFFFFFull);
        float p = 0.0f;
        std::memcpy(&p, &bits, sizeof p);
        // NaN never wins and never sticks: a meter that shows nothing is
        // honest, one stuck at NaN is not.
        if (p > peak) peak = p;
    }
    cursor = now;
    return peak;
}

bool StateView::engine_alive(uint64_t now_ns) const {
    if (header_ == nullptr) return false;
    const uint64_t hb = header_->heartbeat.load(std::memory_order_acquire);
    if (!seen_any_ || hb != seen_heartbeat_) {
        // The first look has nothing to compare with: alive if the engine
        // has published at all, and judged from here on.
        const bool first = !seen_any_;
        seen_any_ = true;
        seen_heartbeat_ = hb;
        seen_at_ns_ = now_ns;
        return !first || hb > 0;
    }
    const uint64_t timeout = std::max(kMinAliveTimeoutNs, 10 * header_->publish_period_ns);
    if (hb == 0) return false;
    if (now_ns < seen_at_ns_) return true;
    return now_ns - seen_at_ns_ < timeout;
}

}  // namespace sonora::api
