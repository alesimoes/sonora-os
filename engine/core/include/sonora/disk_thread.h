// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sonora/ringbuffer.h"

namespace sonora {

class Track;

// Where a track's capture window opens or closes, in band with its audio
// (timeline-model.md, "Closing a take while rolling"). `at` counts the
// samples (two to a stereo track's frame) the audio thread has written to that track's capture ring since
// the session was created; the ring is never reset, so the disk thread's
// own count of samples read is the same clock. The audio thread pushes a
// record after the samples before `at`, so the disk thread never sees a
// boundary ahead of its audio. Trivial, so the ring holds it as bytes.
//
// A Wrap (ADR-0016 §2) marks where a loop take's playhead went from B back
// to A, and splits nothing: `at` is the count of the first sample after
// the wrap once the input latency is added, so it may lie ahead of the
// audio pushed before it, and the disk thread takes it as it comes.
struct CaptureBoundary {
    enum class Kind : uint32_t { Open = 1, Close = 2, Wrap = 3 };
    uint32_t track;
    Kind kind;
    uint32_t take;
    // Wrap: which of the take's wraps, from 1, so one lost to a full ring
    // leaves a gap the next one shows. Open: how many wraps the take made
    // before the window opened, 0 unless it opened late in a loop take.
    uint32_t ordinal;
    // The take's Transport::Word::start: with `take`, which take this is.
    uint32_t start;
    uint64_t at;
    // Open: the timeline frame of the window's first sample, the file's
    // TimeReference. Wrap: A.
    uint64_t timeline;
};

// Drains every track's capture ring and splits it into take files at the
// boundary records. Runs at normal priority: it is allowed to block on I/O,
// which is exactly why it is not the audio callback.
class DiskThread {
public:
    // A take's file on one track, closed: what engine/control places in
    // the session, with the length the file has on disk.
    struct ClosedFile {
        int track = 0;
        int take = 0;
        std::string path;
        uint64_t frames = 0;
        std::string failure;  // empty unless the file failed
        // A loop take's: the file frame of each wrap, in order, the first
        // `wrap_cap` of them (ADR-0016 O2); WrapSidecar::kLostWrap for one
        // whose record a full boundary ring lost. How many more wraps the
        // file's wrap list on disk holds past the cap.
        std::vector<uint64_t> wraps;
        uint64_t wraps_past_cap = 0;
        // How many of the take's wraps came before a late file opened: the
        // list's leading WrapSidecar::kBeforeFile places, those past the cap
        // included, which `wraps` alone cannot say once the cap cuts it.
        uint64_t wraps_before_file = 0;
        // Empty unless the wrap list on disk could not be written.
        std::string wrap_failure;
    };

    // `wrap_cap`: the wraps a closed file's list holds; each track's lists
    // are sized to it here.
    DiskThread(std::vector<Track*> tracks, std::size_t chunk_frames,
               RingBuffer<CaptureBoundary>& boundaries, std::size_t wrap_cap = 0);
    ~DiskThread();

    void start();
    // Joins the thread, then drains what is left, on the caller's thread.
    void stop();
    bool running() const { return running_.load(std::memory_order_relaxed); }

    // One pass: every boundary record, every ring. The disk thread's loop;
    // also the caller's, while the thread is not running.
    void drain_once();
    // While the thread is not running: closes every file a slot still
    // holds, at what has been drained. For a take whose close record never
    // came: the transport stopped, and no callback ran after it.
    void close_all();

    using PassHook = void (*)(void* context);

    // Files closed since the last call, in the order they were closed.
    // Any thread.
    std::vector<ClosedFile> take_closed();

    // Total frames the callback could not hand off, summed across tracks.
    uint32_t total_overruns() const;
    // Samples read from a capture ring with no file open to take them: the
    // block of a callback that outlasted stop()'s bound, whose take was
    // already closed, or take 0, which has no file. Any thread.
    uint64_t dropped_samples() const { return dropped_.load(std::memory_order_relaxed); }

    // How often the running thread checkpoints every open take
    // (WavWriter::checkpoint()). Set while the thread is not running.
    void set_checkpoint_interval(std::chrono::nanoseconds interval) {
        checkpoint_interval_ = interval;
    }
    // Checkpoints every file a slot holds, now, and a loop take's wrap
    // list after its file, with a drain_once() after each sync. The running
    // thread's, every interval; also the caller's, while
    // the thread is not running.
    void checkpoint_all();
    // Passes of checkpoint_all() so far, and the longest one sync took: a
    // pass drains between syncs, so this is the longest
    // the rings waited, which their depth must cover (ADR-0009 Unverified
    // 8). sonora-engine prints it at exit and on its RESULT line. Any
    // thread.
    uint32_t checkpoints() const { return checkpoints_.load(std::memory_order_relaxed); }
    uint64_t longest_checkpoint_ns() const {
        return longest_checkpoint_ns_.load(std::memory_order_relaxed);
    }

private:
    // Only a test defines it, to reach set_pass_hook().
    friend struct DiskThreadTestAccess;
    // Called in every pass once the boundary records are taken and before
    // any ring is drained, so a test can land the audio thread's writes
    // exactly there. Refused while the thread runs: the members are plain,
    // and the thread reads them.
    void set_pass_hook(PassHook hook, void* context) {
        assert(!running());
        if (running()) return;
        hook_ = hook;
        hook_context_ = context;
    }

    struct TrackState {
        uint64_t consumed = 0;  // samples read from the ring, ever
        // How far this pass may read: the ring's fill, read before the
        // boundary records were.
        uint64_t visible = 0;
        int active = -1;        // the writer slot the ring drains into
        uint64_t open_at = 0;   // the active window's first sample
        std::deque<CaptureBoundary> pending;
        // Per writer slot: its take's wraps so far, up to the cap, and how
        // many wraps its list on disk holds.
        std::vector<uint64_t> wraps[2];
        uint64_t wraps_written[2] = {0, 0};
        uint64_t wraps_before_file[2] = {0, 0};
    };

    void run();
    void drain_track(std::size_t i);
    // Reads `n` samples from track i's ring into its active file, or
    // nowhere when no window is open.
    void move(std::size_t i, uint64_t n);
    void apply(std::size_t i, const CaptureBoundary& b);
    void wrap(std::size_t i, const CaptureBoundary& b);
    // Fills slot `slot`'s list with `mark` until it holds `upto` wraps.
    void hold_places(std::size_t i, int slot, uint64_t upto, uint64_t mark);
    void finish(std::size_t i, int slot);

    std::vector<Track*> tracks_;
    std::size_t chunk_frames_;
    std::size_t wrap_cap_;
    RingBuffer<CaptureBoundary>& boundaries_;
    std::vector<TrackState> state_;
    // Owned by whichever thread drains; sized here, never grown.
    std::vector<float> scratch_;
    std::mutex closed_mutex_;
    std::vector<ClosedFile> closed_;
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> dropped_{0};
    PassHook hook_ = nullptr;
    void* hook_context_ = nullptr;
    std::chrono::nanoseconds checkpoint_interval_{std::chrono::seconds(2)};
    std::atomic<uint32_t> checkpoints_{0};
    std::atomic<uint64_t> longest_checkpoint_ns_{0};
};

}  // namespace sonora
