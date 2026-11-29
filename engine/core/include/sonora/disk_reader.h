// SPDX-License-Identifier: GPL-3.0-or-later
//
// The playback disk reader and its source chunk cache (ADR-0009 §4.3, §4.4;
// timeline-model.md, "When a plan may be published: residency first").
//
// A non-real-time thread, separate from the capture writer so a slow read
// never delays a capture drain. It loads fixed-size chunks of source audio,
// converted to float, into a pool allocated and pre-faulted with the
// session, and links each into the chunk slots of the plans that play it:
// the playing plan and at most one pending plan. Adjacent chunks of one
// source are read in one coalesced read.
//
// The audio thread reads a slot, then the pool buffer it names. A slot found
// empty is silence and a counted miss, never a wait.
//
// Reclaiming a buffer follows the plan rule (ADR-0009 §4.1): the reader
// stores "empty" into every slot naming it, then reads s = blocks_, and
// reuses the buffer only once blocks_ != s. Both the store and the audio
// thread's load of a slot are seq_cst, with blocks_'s store and load: that is
// what puts the unlink and the block's read of the slot in one total order,
// so a block that saw the buffer stored its count before s was read.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "sonora/plan_exchange.h"
#include "sonora/playback_plan.h"
#include "sonora/rt.h"
#include "sonora/transport.h"
#include "sonora/wav_reader.h"

namespace sonora {

struct ReaderConfig {
    // ADR-0009 Unverified 1 settles both; until then these are placeholders.
    uint32_t chunk_frames = 16384;
    int64_t window_frames = 4 * 48000;
    uint32_t pool_chunks = 64;
    uint32_t max_sources = 1024;
    // Most source files held open at once. A source is opened when the
    // reader first reads it, the least recently read one is closed to make
    // room, and one no live plan names is closed when the plans change, so
    // the descriptors the reader holds do not grow with the session.
    uint32_t max_open_files = 64;
    // Most chunks of one source read in one call.
    uint32_t max_coalesce = 16;
    // How often the thread looks again when nothing woke it.
    uint32_t wake_ms = 5;
};

// A loop range [from, to) the reader holds, empty when to <= from.
struct LoopHold {
    int64_t from = 0;
    int64_t to = 0;
    bool held() const { return to > from; }
    bool operator==(const LoopHold& o) const { return from == o.from && to == o.to; }
};

// The pool for `tracks` engine tracks (ADR-0271), in chunks; a window
// spans window_chunks + 1 of them when it straddles a boundary. Every track
// gets three windows: the playhead's and both loop starts a loop change
// holds for the playing plan, which is what a locate or a loop change waits
// on. A pending edit's windows share the playing plan's chunks where they
// play the same audio; where they do not, the first sixteen tracks get a
// fourth window, and past that the edit publishes once it fits (§4.3). At 8
// tracks this is ADR-0009's four windows per track.
inline uint32_t reader_pool_chunks(uint32_t tracks, uint32_t channels, uint32_t window_chunks) {
    constexpr uint32_t kFourthWindowTracks = 16;
    const uint32_t windows = 3 * tracks + (tracks < kFourthWindowTracks ? tracks : kFourthWindowTracks);
    return windows * channels * (window_chunks + 1) + 16;
}

class DiskReader {
public:
    DiskReader(const ReaderConfig& cfg, PlanExchange& exchange, const Transport& transport);
    ~DiskReader();

    DiskReader(const DiskReader&) = delete;
    DiskReader& operator=(const DiskReader&) = delete;

    void start();
    void stop();
    bool running() const { return running_.load(); }
    // One pass of the thread's loop on the caller's thread, for tests. Only
    // while the thread is not running.
    void run_pass();

    // --- control thread ---
    // Reads a source's header and appends it to the table plans index;
    // `slot` is its index. The table is append-only and fixed in size. The
    // file is not held open: the reader opens it when it reads it.
    bool add_source(const std::string& path, uint32_t& slot, std::string& error);
    // The session folder was renamed (ADR-0018 §3): a source under `from`
    // is opened under `to` from now on. A file open now stays open.
    void folder_renamed(const std::string& from, const std::string& to);
    uint32_t source_count() const { return source_count_.load(std::memory_order_acquire); }
    uint32_t max_sources() const { return max_sources_; }
    int64_t source_frames(uint32_t slot) const { return sources_[slot].frames; }
    uint16_t source_channels(uint32_t slot) const { return sources_[slot].channels; }
    uint64_t source_time_reference(uint32_t slot) const { return sources_[slot].time_reference; }

    // The plans to serve from the next pass: `playing` is the plan the audio
    // thread reads, `pending` the one waiting for residency (or null). With
    // locate_serial non-zero, the window at locate_target is made resident
    // for both and protected until the transport has applied that locate.
    // Returns this request's generation. A plan dropped from the set is no
    // longer touched once adopted() reaches the generation that dropped it.
    uint64_t serve(PlaybackPlan* playing, PlaybackPlan* pending,
                   int64_t locate_target = 0, uint64_t locate_serial = 0);
    uint64_t adopted() const { return adopted_.load(std::memory_order_acquire); }
    // While the playhead loops, rolling (engine.transport.loop) or in a
    // loop take (ADR-0016 §2): it jumps from B to A at every wrap, so
    // [A, A + window), cut at B, is made resident for both plans and
    // protected, as a locate target is, until another hold replaces it.
    // Without it, a loop longer than the pool holds finds A's chunks
    // evicted at each wrap (PR #117 review, B1). Meanwhile nothing at or
    // past B is read for a playhead short of it, and only the protected
    // ranges are kept: what lies ahead of the window is read again before
    // the playhead reaches it. A loop shorter than the window is then
    // [A, B) entire, read once.
    // `previous` is a range the audio thread still plays: it stays held,
    // and the window ahead runs to the later of the two Bs, until
    // Transport::loops_applied() reaches `previous_until`, the count at
    // which the audio thread takes `loop` instead. So the old range plays
    // whole while the new one's start is read, and the playhead finds
    // what lies past the old B when the new range moves B on.
    // Returns this request's generation: resident() at or past it says
    // `loop`'s start is resident for both plans.
    uint64_t hold_loop(LoopHold loop, LoopHold previous = {}, uint64_t previous_until = 0);
    uint64_t release_loop() { return hold_loop(LoopHold{}); }
    // The newest generation whose plans were found resident: every chunk
    // the playing and the pending plan play from the playhead (and from the
    // locate target, and each held loop start) through the window linked.
    uint64_t resident() const { return resident_.load(std::memory_order_acquire); }
    // The same for the playing plan alone: what a locate or a loop change
    // needs, since only the playing plan is heard when it lands. A pending
    // plan that does not fit beside it then waits for its own gate rather
    // than holding the transport (ADR-0271).
    uint64_t playing_resident() const {
        return playing_resident_.load(std::memory_order_acquire);
    }
    // Wakes the thread now rather than at its next tick.
    void wake();
    // Called on the reader's thread (or run_pass()'s caller) after a pass
    // that moved adopted(), resident() or playing_resident(), so whoever
    // gates on them can sleep until then instead of looking on a period.
    // Any thread sets it; empty takes it back, and once that returns the
    // old listener is not running and will not be called.
    void on_progress(std::function<void()> listener);

    // After AudioBackend::deactivate() has returned: no block runs, so every
    // buffer unlinked so far is reusable now. Waits for the thread's next
    // pass if it is running.
    void after_deactivate();

    // --- audio thread ---
    const float* chunk_data(uint32_t buffer) const noexcept SONORA_RT {
        return pool_.get() + static_cast<std::size_t>(buffer) * chunk_frames_;
    }
    uint32_t chunk_frames() const { return chunk_frames_; }

    // --- diagnostics, any thread ---
    uint32_t pool_chunks() const { return pool_chunks_; }
    // Passes that wanted a buffer and found none free or reclaimable.
    uint64_t cache_full() const { return cache_full_.load(std::memory_order_relaxed); }
    uint64_t chunks_read() const { return chunks_read_.load(std::memory_order_relaxed); }
    uint64_t reads() const { return reads_.load(std::memory_order_relaxed); }
    uint64_t read_errors() const { return read_errors_.load(std::memory_order_relaxed); }
    // The slowest coalesced read so far, in microseconds.
    uint64_t max_read_us() const { return max_read_us_.load(std::memory_order_relaxed); }
    // Buffers linked by a plan slot now; the rest are free or cached.
    uint32_t linked_buffers() const { return linked_.load(std::memory_order_relaxed); }
    // Passes finished: a test running blocks faster than real time waits on
    // it to give the reader the turns real time would.
    uint64_t passes() const { return passes_.load(std::memory_order_acquire); }
    // Source files the reader holds open now; at most max_open_files.
    uint32_t open_files() const { return open_files_.load(std::memory_order_relaxed); }

private:
    // Only a test defines it, to reach set_hold_hook().
    friend struct DiskReaderTestAccess;
    // While it returns true the thread skips its passes, and run_pass()
    // returns at once, so nothing new becomes resident: a Record then waits
    // as it does for a slow disk. Set before start(); read unlocked.
    using HoldHook = bool (*)(void* context);
    void set_hold_hook(HoldHook hook, void* context) {
        if (running()) return;
        hold_ = hook;
        hold_context_ = context;
    }
    HoldHook hold_ = nullptr;
    void* hold_context_ = nullptr;

    // Everything but `file` and `last_read` is written once, by
    // add_source(), before source_count_ publishes the entry; those two are
    // the reader thread's.
    struct Source {
        std::string path;
        WavReader file;
        uint64_t last_read = 0;
        uint16_t channels = 0;
        int64_t frames = 0;
        uint64_t time_reference = 0;
    };

    enum class State : uint8_t { Free, Linked, Cached };
    struct Buffer {
        uint64_t key = 0;
        uint32_t links = 0;           // plan slots naming it
        uint64_t unlinked_at = 0;     // blocks_ read after the last unlink
        bool aged = false;            // unlinked before a deactivate
        State state = State::Free;
    };

    struct Request {
        PlaybackPlan* playing = nullptr;
        PlaybackPlan* pending = nullptr;
        int64_t locate_target = 0;
        uint64_t locate_serial = 0;
        uint64_t generation = 0;
        LoopHold loop;
        LoopHold previous;
        uint64_t previous_until = 0;
    };

    struct Range {
        int64_t from;
        int64_t to;
    };

    // A (source, chunk, channel) a plan's window needs and the cache lacks.
    struct Wanted {
        uint32_t source;
        uint64_t chunk;
        uint16_t channel;
    };

    void run();
    void pass(const Request& req);
    void adopt(const Request& req);
    void detach(PlaybackPlan* plan);
    void link(PlaybackPlan* plan, uint32_t slot, uint32_t buffer);
    void unlink_buffer(uint32_t buffer);
    // Links or reads every chunk `plan` plays in [from, to).
    void fill(PlaybackPlan* plan, int64_t from, int64_t to);
    bool window_resident(const PlaybackPlan* plan, int64_t from, int64_t to) const;
    uint32_t take_buffer(int64_t playhead);
    void evict_behind(int64_t playhead);
    void evict_behind_in(PlaybackPlan& plan, int64_t playhead, bool ahead_too, uint32_t& evicted);
    bool protected_chunk(const PlanSegment& seg, uint64_t chunk) const;
    // Reads chunks [first_chunk, first_chunk + count) of `source` in one call
    // and keeps the `wanted` pairs, which lie in that span sorted by chunk
    // then channel.
    void read_run(uint32_t source, uint64_t first_chunk, uint32_t count,
                  const Wanted* wanted, std::size_t wanted_count, int64_t playhead);
    void reclaim_aged_after_deactivate();
    // The open file of `source`, opened now (closing the least recently
    // read one if max_open_files are open), or null if it cannot be.
    WavReader* open_source(uint32_t source);
    void close_source(Source& s);
    // Closes every open source neither the playing nor the pending plan names.
    void close_unreachable();

    static uint64_t key_of(uint32_t source, uint16_t channel, uint64_t chunk) {
        return (static_cast<uint64_t>(source) << 44) | (static_cast<uint64_t>(channel) << 32) |
               (chunk & 0xFFFFFFFFu);
    }

    const uint32_t chunk_frames_;
    const int64_t window_frames_;
    const uint32_t pool_chunks_;
    const uint32_t max_coalesce_;
    const uint32_t wake_ms_;
    PlanExchange& exchange_;
    const Transport& transport_;

    std::unique_ptr<float[]> pool_;
    std::unique_ptr<Source[]> sources_;
    const uint32_t max_sources_;
    const uint32_t max_open_files_;
    std::atomic<uint32_t> source_count_{0};

    // Reader-thread state.
    std::vector<Buffer> buffers_;
    std::vector<uint32_t> free_;
    std::deque<uint32_t> cached_;   // unlink order; stale entries skipped
    std::unordered_map<uint64_t, uint32_t> by_key_;
    std::vector<float> read_scratch_;
    std::vector<uint8_t> reachable_;   // per source, sized max_sources
    uint32_t open_count_ = 0;
    uint64_t read_clock_ = 0;
    PlaybackPlan* playing_ = nullptr;
    PlaybackPlan* pending_ = nullptr;
    // The playhead's window, a locate target's, two held loop starts.
    Range protect_[4] = {};
    int protect_count_ = 0;
    bool looping_ = false;   // this pass holds a loop

    // Control <-> reader mailbox. Never touched by the audio thread.
    std::mutex mutex_;
    std::condition_variable cv_;
    Request request_;
    bool wake_flag_ = false;
    uint64_t deactivate_requests_ = 0;
    uint64_t deactivate_done_ = 0;
    std::condition_variable done_cv_;
    // Folder renames the reader has not yet applied to its sources' paths,
    // which only the reader thread reads once published.
    std::vector<std::pair<std::string, std::string>> renames_;
    std::atomic<bool> renamed_{false};
    void apply_renames();

    // Never touched by the audio thread. Its own lock: the listener runs
    // under it, and must not meet serve() holding mutex_.
    std::mutex listener_mutex_;
    std::function<void()> listener_;
    uint64_t told_[3] = {0, 0, 0};   // reader thread: what the listener last heard
    void tell_progress();

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<uint64_t> adopted_{0};
    std::atomic<uint64_t> resident_{0};
    std::atomic<uint64_t> playing_resident_{0};
    std::atomic<uint64_t> passes_{0};
    std::atomic<uint64_t> cache_full_{0};
    std::atomic<uint64_t> chunks_read_{0};
    std::atomic<uint64_t> reads_{0};
    std::atomic<uint64_t> read_errors_{0};
    std::atomic<uint64_t> max_read_us_{0};
    std::atomic<uint32_t> linked_{0};
    std::atomic<uint32_t> open_files_{0};
};

// The audio thread's read of a slot: seq_cst, see above.
inline uint32_t load_chunk_slot(const PlaybackPlan& plan, uint32_t slot) noexcept SONORA_RT {
    return plan.chunk_slots[slot].load(std::memory_order_seq_cst);
}

}  // namespace sonora
