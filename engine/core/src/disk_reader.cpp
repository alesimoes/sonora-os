// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/disk_reader.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <tuple>

namespace sonora {

DiskReader::DiskReader(const ReaderConfig& cfg, PlanExchange& exchange,
                       const Transport& transport)
    : chunk_frames_(cfg.chunk_frames),
      window_frames_(cfg.window_frames),
      pool_chunks_(cfg.pool_chunks),
      max_coalesce_(cfg.max_coalesce ? cfg.max_coalesce : 1),
      wake_ms_(cfg.wake_ms),
      exchange_(exchange),
      transport_(transport),
      pool_(new float[static_cast<std::size_t>(cfg.pool_chunks) * cfg.chunk_frames]),
      sources_(new Source[cfg.max_sources]),
      max_sources_(cfg.max_sources),
      max_open_files_(cfg.max_open_files > 0 ? cfg.max_open_files : 1),
      buffers_(cfg.pool_chunks),
      reachable_(cfg.max_sources, 0) {
    // Every page written once here, so the audio thread never faults one in
    // (ADR-0009 §4.3); mlockall(MCL_FUTURE) keeps them.
    std::memset(pool_.get(), 0,
                static_cast<std::size_t>(pool_chunks_) * chunk_frames_ * sizeof(float));
    free_.reserve(pool_chunks_);
    for (uint32_t i = pool_chunks_; i > 0; --i) free_.push_back(i - 1);
    by_key_.reserve(pool_chunks_ * 2u);
}

DiskReader::~DiskReader() { stop(); }

void DiskReader::start() {
    if (running_.exchange(true)) return;
    thread_ = std::thread([this] { run(); });
}

void DiskReader::stop() {
    if (!running_.exchange(false)) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        wake_flag_ = true;
    }
    cv_.notify_all();
    thread_.join();
}

void DiskReader::wake() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        wake_flag_ = true;
    }
    cv_.notify_all();
}

uint64_t DiskReader::hold_loop(LoopHold loop, LoopHold previous, uint64_t previous_until) {
    if (loop.from < 0 || !loop.held()) loop = {};
    if (previous.from < 0 || !previous.held() || previous == loop) previous = {};
    uint64_t gen;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        request_.loop = loop;
        request_.previous = previous;
        request_.previous_until = previous.held() ? previous_until : 0;
        gen = ++request_.generation;
        wake_flag_ = true;
    }
    cv_.notify_all();
    return gen;
}

bool DiskReader::add_source(const std::string& path, uint32_t& slot, std::string& error) {
    const uint32_t n = source_count_.load(std::memory_order_relaxed);
    if (n >= max_sources_) {
        error = "the session's source table is full (" + std::to_string(max_sources_) +
                " sources)";
        return false;
    }
    WavReader header;
    if (!header.open(path, error)) return false;
    Source& s = sources_[n];
    s.path = path;
    s.channels = header.channels();
    s.frames = header.frames();
    s.time_reference = header.time_reference();
    slot = n;
    // The entry is complete before the reader can see it.
    source_count_.store(n + 1, std::memory_order_release);
    return true;
}

void DiskReader::folder_renamed(const std::string& from, const std::string& to) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        renames_.emplace_back(from + "/", to + "/");
        renamed_.store(true, std::memory_order_release);
    }
    cv_.notify_all();
}

void DiskReader::apply_renames() {
    std::vector<std::pair<std::string, std::string>> renames;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        renames.swap(renames_);
        renamed_.store(false, std::memory_order_relaxed);
    }
    const uint32_t n = source_count_.load(std::memory_order_acquire);
    for (const auto& [from, to] : renames) {
        for (uint32_t i = 0; i < n; ++i) {
            std::string& path = sources_[i].path;
            if (path.compare(0, from.size(), from) == 0) path = to + path.substr(from.size());
        }
    }
}

uint64_t DiskReader::serve(PlaybackPlan* playing, PlaybackPlan* pending,
                           int64_t locate_target, uint64_t locate_serial) {
    uint64_t gen;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        request_.playing = playing;
        request_.pending = pending;
        request_.locate_target = locate_target;
        request_.locate_serial = locate_serial;
        gen = ++request_.generation;
        wake_flag_ = true;
    }
    cv_.notify_all();
    return gen;
}

void DiskReader::after_deactivate() {
    if (!running_.load()) {
        reclaim_aged_after_deactivate();
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    const uint64_t target = ++deactivate_requests_;
    wake_flag_ = true;
    cv_.notify_all();
    done_cv_.wait(lock, [&] { return deactivate_done_ >= target || !running_.load(); });
}

void DiskReader::run_pass() {
    if (hold_ != nullptr && hold_(hold_context_)) return;
    Request req;
    bool deactivated = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        req = request_;
        if (deactivate_done_ != deactivate_requests_) {
            deactivated = true;
            deactivate_done_ = deactivate_requests_;
        }
    }
    if (deactivated) reclaim_aged_after_deactivate();
    pass(req);
}

void DiskReader::run() {
    while (running_.load()) {
        Request req;
        uint64_t deactivate = 0;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, std::chrono::milliseconds(wake_ms_),
                         [this] { return wake_flag_; });
            wake_flag_ = false;
            req = request_;
            deactivate = deactivate_requests_;
        }
        if (!running_.load()) break;
        if (hold_ != nullptr && hold_(hold_context_)) continue;
        // Adopt first: a plan dropped before the deactivate is detached, so
        // its buffers count as unlinked before it.
        if (req.generation != adopted_.load(std::memory_order_relaxed)) adopt(req);
        if (deactivate != deactivate_done_) {
            reclaim_aged_after_deactivate();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                deactivate_done_ = deactivate;
            }
            done_cv_.notify_all();
        }
        pass(req);
    }
    // Nobody waits for a pass that will never come.
    done_cv_.notify_all();
}

void DiskReader::adopt(const Request& req) {
    PlaybackPlan* const old[2] = {playing_, pending_};
    for (PlaybackPlan* p : old) {
        if (p && p != req.playing && p != req.pending) detach(p);
    }
    const bool changed = playing_ != req.playing || pending_ != req.pending;
    playing_ = req.playing;
    pending_ = req.pending;
    if (changed) close_unreachable();
    adopted_.store(req.generation, std::memory_order_release);
}

// A plan left the set: retired after an exchange, or a pending plan
// cancelled. Its slots are left as they are -- a retired plan can still be
// in a block's hands -- and only the link counts drop. The blocks_ value read
// here comes after the exchange that retired it, which is all the rule needs.
void DiskReader::detach(PlaybackPlan* plan) {
    for (uint32_t i = 0; i < plan->chunk_slot_count; ++i) {
        const uint32_t b = plan->chunk_slots[i].load(std::memory_order_relaxed);
        if (b == kNoChunk) continue;
        Buffer& buf = buffers_[b];
        if (--buf.links == 0) {
            buf.state = State::Cached;
            buf.unlinked_at = exchange_.blocks();
            buf.aged = false;
            cached_.push_back(b);
            linked_.fetch_sub(1, std::memory_order_relaxed);
        }
    }
}

void DiskReader::link(PlaybackPlan* plan, uint32_t slot, uint32_t buffer) {
    Buffer& buf = buffers_[buffer];
    if (buf.links++ == 0) {
        buf.state = State::Linked;
        linked_.fetch_add(1, std::memory_order_relaxed);
    }
    // The pool data was written before this store, on this thread.
    plan->chunk_slots[slot].store(buffer, std::memory_order_seq_cst);
}

// Takes a live buffer out of every live plan: "empty" into each slot naming
// it, then blocks_ read, in that order and seq_cst (see the header).
void DiskReader::unlink_buffer(uint32_t buffer) {
    Buffer& buf = buffers_[buffer];
    PlaybackPlan* const live[2] = {playing_, pending_};
    for (PlaybackPlan* p : live) {
        if (!p) continue;
        for (uint32_t i = 0; i < p->chunk_slot_count; ++i) {
            if (p->chunk_slots[i].load(std::memory_order_relaxed) != buffer) continue;
            p->chunk_slots[i].store(kNoChunk, std::memory_order_seq_cst);
            --buf.links;
        }
    }
    if (buf.links == 0 && buf.state == State::Linked) {
        buf.state = State::Cached;
        buf.unlinked_at = exchange_.blocks();
        buf.aged = false;
        cached_.push_back(buffer);
        linked_.fetch_sub(1, std::memory_order_relaxed);
    }
}

void DiskReader::reclaim_aged_after_deactivate() {
    for (Buffer& b : buffers_) {
        if (b.state == State::Cached) b.aged = true;
    }
}

uint32_t DiskReader::take_buffer(int64_t playhead) {
    if (!free_.empty()) {
        const uint32_t b = free_.back();
        free_.pop_back();
        return b;
    }
    // Eviction order (ADR-0009 §4.3): first what no plan links, oldest
    // unlink first, once no block can still hold it.
    const uint64_t now = exchange_.blocks();
    while (!cached_.empty()) {
        const uint32_t b = cached_.front();
        Buffer& buf = buffers_[b];
        if (buf.state != State::Cached) {
            cached_.pop_front();  // linked again since
            continue;
        }
        if (!buf.aged && buf.unlinked_at == now) break;
        cached_.pop_front();
        by_key_.erase(buf.key);
        buf.state = State::Free;
        return b;
    }
    // Then the playing plan's chunks behind the playhead. They become
    // reusable once a block has passed, so this pass goes without.
    evict_behind(playhead);
    cache_full_.fetch_add(1, std::memory_order_relaxed);
    return kNoChunk;
}

bool DiskReader::protected_chunk(const PlanSegment& seg, uint64_t chunk) const {
    const int64_t src_from = static_cast<int64_t>(chunk) * chunk_frames_;
    const int64_t from = std::max(seg.start, seg.start + (src_from - seg.source_offset));
    const int64_t to = std::min(seg.end, from + chunk_frames_);
    for (int i = 0; i < protect_count_; ++i) {
        if (from < protect_[i].to && to > protect_[i].from) return true;
    }
    return false;
}

// Never a chunk the playing plan needs in [playhead, playhead + W), at a
// locate target in flight or at a held loop start; those are exactly the
// protected ranges. A buffer is evicted only if no slot that names it, in
// either live plan, is protected or ahead of the playhead.
// The pending plan's chunks are candidates too, and when nothing behind
// can go, what lies ahead past the window: after a locate back, both
// plans' chunks at the old playhead are ahead, and kept they would hold the
// pool from the windows at the new one (ADR-0271). Ahead is read again
// before the playhead reaches it.
void DiskReader::evict_behind(int64_t playhead) {
    uint32_t evicted = 0;
    PlaybackPlan* const candidates[2] = {playing_, pending_};
    for (const bool ahead_too : {false, true}) {
        for (PlaybackPlan* cand : candidates) {
            if (cand != nullptr) evict_behind_in(*cand, playhead, ahead_too, evicted);
            if (evicted >= max_coalesce_) return;
        }
        if (evicted != 0) return;
    }
}

void DiskReader::evict_behind_in(PlaybackPlan& plan, int64_t playhead, bool ahead_too,
                                 uint32_t& evicted) {
    const bool keep_ahead = !looping_ && !ahead_too;
    for (uint32_t si = 0; si < plan.segment_count && evicted < max_coalesce_; ++si) {
        const PlanSegment& seg = plan.segments[si];
        if (keep_ahead && seg.start >= playhead) break;
        for (uint32_t c = 0; c < seg.channels; ++c) {
            for (uint32_t k = 0; k < seg.chunk_count[c]; ++k) {
                const uint32_t slot = seg.first_chunk_slot[c] + k;
                const uint32_t b = plan.chunk_slots[slot].load(std::memory_order_relaxed);
                if (b == kNoChunk) continue;
                // Its own range protected: no need to look at the others.
                if (ahead_too && protected_chunk(seg, seg.first_chunk_index[c] + k)) continue;
                bool keep = false;
                PlaybackPlan* const live[2] = {playing_, pending_};
                for (PlaybackPlan* p : live) {
                    if (!p || keep) continue;
                    for (uint32_t sj = 0; sj < p->segment_count && !keep; ++sj) {
                        const PlanSegment& s2 = p->segments[sj];
                        for (uint32_t c2 = 0; c2 < s2.channels && !keep; ++c2) {
                            for (uint32_t k2 = 0; k2 < s2.chunk_count[c2]; ++k2) {
                                const uint32_t slot2 = s2.first_chunk_slot[c2] + k2;
                                if (p->chunk_slots[slot2].load(std::memory_order_relaxed) != b) {
                                    continue;
                                }
                                const uint64_t chunk = s2.first_chunk_index[c2] + k2;
                                const int64_t end = std::min(
                                    s2.end, s2.start + (static_cast<int64_t>(chunk + 1) *
                                                            chunk_frames_ -
                                                        s2.source_offset));
                                if ((keep_ahead && end > playhead) ||
                                    protected_chunk(s2, chunk)) {
                                    keep = true;
                                    break;
                                }
                            }
                        }
                    }
                }
                if (keep) continue;
                unlink_buffer(b);
                if (++evicted >= max_coalesce_) return;
            }
        }
    }
}

namespace {

// Calls fn(segment, channel, chunk, slot) for every chunk slot `plan` reads
// while playing [from, to).
template <typename Fn>
void for_each_window_slot(const PlaybackPlan* plan, int64_t from, int64_t to,
                          uint32_t chunk_frames, Fn&& fn) {
    for (uint32_t si = 0; si < plan->segment_count; ++si) {
        const PlanSegment& seg = plan->segments[si];
        if (seg.end <= from || seg.start >= to) continue;
        const int64_t a = std::max(from, seg.start);
        const int64_t b = std::min(to, seg.end);
        const int64_t s0 = seg.source_offset + (a - seg.start);
        const int64_t s1 = seg.source_offset + (b - seg.start);
        const uint64_t k0 = static_cast<uint64_t>(s0) / chunk_frames;
        const uint64_t k1 = static_cast<uint64_t>(s1 - 1) / chunk_frames;
        for (uint32_t c = 0; c < seg.channels; ++c) {
            for (uint64_t k = k0; k <= k1; ++k) {
                const uint32_t slot = chunk_slot_of(seg, c, k);
                if (slot != kNoChunk) fn(seg, c, k, slot);
            }
        }
    }
}

}  // namespace

void DiskReader::fill(PlaybackPlan* plan, int64_t from, int64_t to) {
    if (!plan) return;
    std::vector<Wanted> missing;
    const auto link_or_note = [&](bool note) {
        for_each_window_slot(plan, from, to, chunk_frames_,
                             [&](const PlanSegment& seg, uint32_t c, uint64_t k, uint32_t slot) {
            if (plan->chunk_slots[slot].load(std::memory_order_relaxed) != kNoChunk) return;
            const auto it = by_key_.find(key_of(seg.source_slot[c], seg.source_channel[c], k));
            if (it != by_key_.end()) {
                link(plan, slot, it->second);
            } else if (note) {
                missing.push_back({seg.source_slot[c], k, seg.source_channel[c]});
            }
        });
    };
    link_or_note(true);
    if (missing.empty()) return;
    const auto key = [](const Wanted& w) { return std::tie(w.source, w.chunk, w.channel); };
    std::sort(missing.begin(), missing.end(),
              [&](const Wanted& a, const Wanted& b) { return key(a) < key(b); });
    missing.erase(std::unique(missing.begin(), missing.end(),
                              [&](const Wanted& a, const Wanted& b) { return key(a) == key(b); }),
                  missing.end());

    // Runs of adjacent chunks of one source.
    std::size_t i = 0;
    while (i < missing.size()) {
        const uint32_t source = missing[i].source;
        const uint64_t first = missing[i].chunk;
        uint64_t last = first;
        std::size_t j = i;
        while (j < missing.size() && missing[j].source == source &&
               missing[j].chunk <= last + 1 && missing[j].chunk - first < max_coalesce_) {
            last = missing[j].chunk;
            ++j;
        }
        read_run(source, first, static_cast<uint32_t>(last - first + 1), missing.data() + i,
                 j - i, transport_.playhead());
        i = j;
    }
    link_or_note(false);
}

void DiskReader::read_run(uint32_t source, uint64_t first_chunk, uint32_t count,
                          const Wanted* wanted, std::size_t wanted_count, int64_t playhead) {
    if (source >= source_count_.load(std::memory_order_acquire)) return;
    Source& src = sources_[source];
    // Buffers first: a read with nowhere to put it is wasted I/O. Only a
    // wanted pair gets one. The file is interleaved, so the read brings in
    // every channel of the span, but a buffer for a pair no plan links would
    // sit on no list and never be reclaimed. When the pool runs short the
    // run ends at the last chunk that got a buffer.
    std::vector<uint32_t> got;
    got.reserve(wanted_count);
    while (got.size() < wanted_count) {
        const uint32_t b = take_buffer(playhead);
        if (b == kNoChunk) break;
        got.push_back(b);
    }
    if (got.empty()) return;
    count = static_cast<uint32_t>(wanted[got.size() - 1].chunk - first_chunk + 1);

    const std::size_t frames = static_cast<std::size_t>(count) * chunk_frames_;
    read_scratch_.assign(frames * src.channels, 0.0f);
    const auto t0 = std::chrono::steady_clock::now();
    WavReader* const file = open_source(source);
    const int64_t n = file == nullptr ? -1 : file->read(static_cast<int64_t>(first_chunk) * chunk_frames_,
                                    static_cast<int64_t>(frames), read_scratch_.data());
    const auto us = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
                                              std::chrono::steady_clock::now() - t0)
                                              .count());
    reads_.fetch_add(1, std::memory_order_relaxed);
    if (us > max_read_us_.load(std::memory_order_relaxed)) {
        max_read_us_.store(us, std::memory_order_relaxed);
    }
    if (n < 0) {
        read_errors_.fetch_add(1, std::memory_order_relaxed);
        for (uint32_t r : got) {
            buffers_[r].state = State::Free;
            free_.push_back(r);
        }
        return;
    }
    // Past the end of the source the scratch is still zero: silence.
    for (std::size_t g = 0; g < got.size(); ++g) {
        const uint32_t b = got[g];
        const uint16_t ch = wanted[g].channel;
        const uint64_t k = wanted[g].chunk - first_chunk;
        float* dst = pool_.get() + static_cast<std::size_t>(b) * chunk_frames_;
        const float* in = read_scratch_.data() +
                          static_cast<std::size_t>(k) * chunk_frames_ * src.channels +
                          (ch < src.channels ? ch : 0);
        if (ch < src.channels) {
            for (uint32_t f = 0; f < chunk_frames_; ++f) dst[f] = in[f * src.channels];
        } else {
            std::memset(dst, 0, chunk_frames_ * sizeof(float));
        }
        Buffer& buf = buffers_[b];
        buf.key = key_of(source, ch, wanted[g].chunk);
        buf.links = 0;
        buf.aged = false;
        // Not on cached_ until something unlinks it: nothing can take it
        // before fill() links it, and fill() links every wanted pair.
        buf.state = State::Cached;
        by_key_[buf.key] = b;
    }
    chunks_read_.fetch_add(count, std::memory_order_relaxed);
}

bool DiskReader::window_resident(const PlaybackPlan* plan, int64_t from, int64_t to) const {
    if (!plan) return true;
    bool all = true;
    for_each_window_slot(plan, from, to, chunk_frames_,
                         [&](const PlanSegment&, uint32_t, uint64_t, uint32_t slot) {
        if (plan->chunk_slots[slot].load(std::memory_order_relaxed) == kNoChunk) all = false;
    });
    return all;
}

WavReader* DiskReader::open_source(uint32_t source) {
    Source& src = sources_[source];
    src.last_read = ++read_clock_;
    if (src.file.is_open()) return &src.file;
    if (renamed_.load(std::memory_order_acquire)) apply_renames();
    if (open_count_ >= max_open_files_) {
        const uint32_t n = source_count_.load(std::memory_order_acquire);
        Source* oldest = nullptr;
        for (uint32_t i = 0; i < n; ++i) {
            Source& s = sources_[i];
            if (s.file.is_open() && (oldest == nullptr || s.last_read < oldest->last_read)) {
                oldest = &s;
            }
        }
        if (oldest != nullptr) close_source(*oldest);
    }
    std::string error;
    if (!src.file.open(src.path, error)) return nullptr;
    // Replaced under its name since add_source(): its chunks would be
    // laid out for other channels, so it reads as an error.
    if (src.file.channels() != src.channels) {
        src.file.close();
        return nullptr;
    }
    ++open_count_;
    open_files_.store(open_count_, std::memory_order_relaxed);
    return &src.file;
}

void DiskReader::close_source(Source& s) {
    if (!s.file.is_open()) return;
    s.file.close();
    --open_count_;
    open_files_.store(open_count_, std::memory_order_relaxed);
}

void DiskReader::close_unreachable() {
    if (open_count_ == 0) return;
    const uint32_t n = source_count_.load(std::memory_order_acquire);
    std::fill(reachable_.begin(), reachable_.begin() + n, uint8_t{0});
    for (const PlaybackPlan* p : {playing_, pending_}) {
        if (p == nullptr) continue;
        for (uint32_t i = 0; i < p->segment_count; ++i) {
            const PlanSegment& seg = p->segments[i];
            for (uint32_t c = 0; c < seg.channels && c < 2; ++c) {
                if (seg.source_slot[c] < n) reachable_[seg.source_slot[c]] = 1;
            }
        }
    }
    for (uint32_t i = 0; i < n; ++i) {
        if (!reachable_[i]) close_source(sources_[i]);
    }
}

void DiskReader::pass(const Request& req) {
    if (req.generation != adopted_.load(std::memory_order_relaxed)) adopt(req);
    // The locate and loop counts first: a playhead read after them is at or
    // past what they report.
    const uint64_t applied = transport_.locates_applied();
    const uint64_t loops_applied = transport_.loops_applied();
    const auto playhead = static_cast<int64_t>(transport_.playhead());
    const bool locating = req.locate_serial != 0 && applied < req.locate_serial;
    LoopHold loops[2];
    int loop_count = 0;
    if (req.loop.held()) loops[loop_count++] = req.loop;
    if (req.previous.held() && loops_applied < req.previous_until) loops[loop_count++] = req.previous;
    looping_ = loop_count != 0;

    // Short of a held loop's B the playhead never passes it: past it, the
    // window goes on at A, which the loop start's own window covers. With
    // two loops, to the later B, since either may be the one played next;
    // at or past a B the playhead plays on, and the window is whole.
    int64_t ahead = playhead + window_frames_;
    if (looping_) {
        int64_t limit = 0;
        for (int i = 0; i < loop_count; ++i) {
            limit = std::max(limit, playhead < loops[i].to ? loops[i].to : INT64_MAX);
        }
        ahead = std::min(ahead, limit);
    }
    const int64_t target = req.locate_target;
    Range loop_window[2] = {};
    for (int i = 0; i < loop_count; ++i) {
        loop_window[i] = {loops[i].from, std::min(loops[i].from + window_frames_, loops[i].to)};
    }

    protect_count_ = 0;
    protect_[protect_count_++] = {playhead, ahead};
    if (locating) protect_[protect_count_++] = {target, target + window_frames_};
    for (int i = 0; i < loop_count; ++i) protect_[protect_count_++] = loop_window[i];

    // What is heard now first, then where the next wrap lands, then what
    // gates the next swap or locate.
    PlaybackPlan* const plans[2] = {playing_, pending_};
    for (PlaybackPlan* p : plans) {
        fill(p, playhead, ahead);
        for (int i = 0; i < loop_count; ++i) fill(p, loop_window[i].from, loop_window[i].to);
        if (locating) fill(p, target, target + window_frames_);
    }

    const auto resident_for = [&](const PlaybackPlan* p) {
        bool ok = window_resident(p, playhead, ahead);
        for (int i = 0; i < loop_count; ++i) {
            ok = ok && window_resident(p, loop_window[i].from, loop_window[i].to);
        }
        return ok && (!locating || window_resident(p, target, target + window_frames_));
    };
    const bool playing_ok = resident_for(playing_);
    if (playing_ok) playing_resident_.store(req.generation, std::memory_order_release);
    if (playing_ok && resident_for(pending_)) {
        resident_.store(req.generation, std::memory_order_release);
    }
    // Release: what this pass linked is visible to whoever sees the count.
    passes_.fetch_add(1, std::memory_order_release);
}

}  // namespace sonora
