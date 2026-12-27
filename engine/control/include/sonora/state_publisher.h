// SPDX-License-Identifier: GPL-3.0-or-later
//
// The state publisher (ADR-0007 §2, §4.1; 2026-10-12 update, item 3).
//
// A thread at normal priority that copies what the audio thread already
// writes -- Transport's state and playhead, each Track's arm, mute, gain,
// input peak and overrun atomics, each track meter's post-fader peak, the
// master meter's peaks and the playback miss count -- into the shared state
// block, on a fixed timer. The audio thread is not touched: it writes no
// new atomic and learns of no client. The publisher is the only caller of
// Track::take_peak() and of the session's meters' take_peak(), so the
// exchange-to-clear loses no peak between publishes, and readers keep
// cursors of their own in the block.
//
// Paced, never "on change": an unpaced republish loop starved a 60 Hz
// reader to a p99 of 41 ms in the measurement. If a publish runs late the
// next one is due a period after it, not at once; it never catches up in
// a burst.
//
// What only the control thread knows (the take number, input connections,
// health) it hands over through the setters below, which are atomics.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include "sonora/api/state_block.h"
#include "sonora/bus_state_table.h"
#include "sonora/monitor_tap_publisher.h"

namespace sonora {

class Session;
namespace backend {
class AudioBackend;
}

class StatePublisher {
public:
    // `audio` may be null (a session with no backend, in a test). `writer`
    // must be initialised for at least the session's track count.
    StatePublisher(Session& session, const backend::AudioBackend* audio,
                   api::StateWriter& writer, uint64_t period_ns);
    ~StatePublisher();
    StatePublisher(const StatePublisher&) = delete;
    StatePublisher& operator=(const StatePublisher&) = delete;

    void start();
    // Joins the thread. Idempotent. After it returns, nothing more is
    // published, so the heartbeat stands still.
    void stop();
    bool running() const { return thread_.joinable(); }

    // One publish, on the caller's thread. The thread calls nothing else.
    // Never call it while the thread runs: the block has one writer.
    void publish_once();

    // --- from the control thread ---
    void set_take(int32_t take) { take_.store(take, std::memory_order_relaxed); }
    void set_health(uint32_t flag, bool on);
    void set_inputs_connected(uint32_t count) {
        inputs_connected_.store(count, std::memory_order_relaxed);
    }
    void set_input_connected(uint32_t track, bool connected);
    // An insert slot's InsertFlag bits, as the document and the hosts say.
    void set_insert_flags(uint32_t track, uint32_t slot, uint32_t flags);
    // InsertState::work_refused: only rises while the slot holds one insert.
    void set_insert_work_refused(uint32_t track, uint32_t slot, uint32_t count);
    // Layout 9: InsertState::touches_unmapped and TrackState::touches_lost,
    // which only rise while the session stays open.
    void set_insert_touches_unmapped(uint32_t track, uint32_t slot, uint32_t count);
    // InsertState::latency_frames: the insert's own.
    void set_insert_latency(uint32_t track, uint32_t slot, uint32_t frames);
    void set_track_touches_lost(uint32_t track, uint32_t count);
    // The playing plan's delay compensation and each track's chain latency
    // (ADR-0012 §7.3), reported honestly: a non-zero shortfall is red.
    void set_compensation(uint32_t frames, uint32_t shortfall_frames);
    void set_track_latency(uint32_t track, uint32_t frames);
    // The track reaches the bus early by `shortfall_frames` (non-zero: red,
    // kTrackCompensationShort).
    void set_track_shortfall(uint32_t track, uint32_t shortfall_frames);
    // ADR-0367: the playing plan widens this mono track (kTrackStereoOut).
    void set_track_stereo_out(uint32_t track, bool on);
    // PlaybackController::locating() after each pump(): kTransportLocating.
    void set_locating(bool on) { locating_.store(on, std::memory_order_relaxed); }
    // The control thread's record-ready after each command and session
    // open: kTransportRecordReady.
    void set_record_ready(bool on) { record_ready_.store(on, std::memory_order_relaxed); }

    // The aux returns and the Master's chain (ADR-0244): set from the
    // control thread, as the per-track words above are.
    BusStateTable& buses() { return buses_; }

    uint64_t period_ns() const { return period_ns_; }
    uint64_t publishes() const { return publishes_.load(std::memory_order_relaxed); }

private:
    void run();

    Session& session_;
    const backend::AudioBackend* audio_;
    api::StateWriter& writer_;
    const uint64_t period_ns_;

    std::atomic<int32_t> take_{0};
    std::atomic<uint32_t> health_{0};
    std::atomic<uint32_t> inputs_connected_{0};
    std::unique_ptr<std::atomic<bool>[]> input_connected_;
    std::unique_ptr<std::atomic<uint32_t>[]> insert_flags_;   // track * kInsertSlots + slot
    std::unique_ptr<std::atomic<uint32_t>[]> insert_work_refused_;  // the same index
    std::unique_ptr<std::atomic<uint32_t>[]> insert_touches_unmapped_;  // the same index
    std::unique_ptr<std::atomic<uint32_t>[]> insert_latency_;           // the same index
    std::unique_ptr<std::atomic<uint32_t>[]> track_touches_lost_;
    std::unique_ptr<std::atomic<uint32_t>[]> track_latency_;
    std::unique_ptr<std::atomic<uint32_t>[]> track_shortfall_;
    std::unique_ptr<std::atomic<bool>[]> track_stereo_out_;
    std::atomic<uint32_t> compensation_{0};
    std::atomic<uint32_t> compensation_shortfall_{0};
    std::atomic<bool> locating_{false};
    std::atomic<bool> record_ready_{false};

    // The publisher thread's own; sized once, so a publish never allocates.
    std::vector<api::TrackFields> tracks_;
    std::vector<float> peaks_;
    std::vector<float> post_peaks_;   // track * kPostPeakSides + side
    std::vector<uint32_t> clips_;
    std::vector<api::MeterFields> meters_;   // tracks, then the master
    std::vector<uint64_t> nonfinite_seen_;   // the same order
    BusStateTable buses_;
    std::vector<api::BusFields> bus_fields_;   // per engine bus
    std::vector<float> aux_peaks_;             // bus * kPostPeakSides + side
    std::vector<uint64_t> aux_nonfinite_seen_;
    // The loudness monitor tap's readings and scope (layout 14, ADR-0354).
    MonitorTapPublisher monitor_tap_;

    std::atomic<bool> stop_{false};
    std::atomic<uint64_t> publishes_{0};
    std::thread thread_;
};

}  // namespace sonora
