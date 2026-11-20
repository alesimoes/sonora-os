// SPDX-License-Identifier: GPL-3.0-or-later
//
// The disk reader's source files: the table add_source() fills, the files it
// opens and closes under max_open_files, and the coalesced reads from them.
#include "sonora/disk_reader.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>

namespace sonora {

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

}  // namespace sonora
