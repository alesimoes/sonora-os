// SPDX-License-Identifier: GPL-3.0-or-later
//
// The samples behind the fine-zoom waveform (ADR-0377 §5), held as min/max
// pairs per kFineStep frames in aligned blocks of kFineBlockFrames, keyed by
// (source, block), so every region on screen has its own blocks: two clips
// of one source far apart, or more sources than a sample window holds, do
// not evict each other. Blocks are read by this class's own worker thread,
// never the GUI thread and never the audio thread; minmax() answers from
// memory only. A block used by the build in progress is never evicted, so a
// build cannot throw out what it needs and ask for it again: every visible
// block is loaded once, then the screen is idle.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "peak_source.h"
#include "sample_view.h"

namespace sonora::ui {

inline constexpr model::Frames kFineBlockFrames = 1 << 16;
inline constexpr int kFineStep = 4;  // frames per stored min/max pair

class FineWaveCache {
public:
    // `on_ready` runs on the worker when a block lands: the caller queues a
    // redraw onto its own thread. `capacity` is in blocks; it is exceeded
    // rather than evict a block the current build uses.
    explicit FineWaveCache(std::function<void()> on_ready, std::size_t capacity = 256);
    ~FineWaveCache();
    FineWaveCache(const FineWaveCache&) = delete;
    FineWaveCache& operator=(const FineWaveCache&) = delete;

    // A new build starts: blocks it touches are kept until the next one.
    void begin_build();
    // `count` buckets of `fpb` frames from `first`, from `samples`' blocks.
    // False while one of them is loading or could not be read (the caller
    // draws the overview then, never silence); a missing block is queued
    // once, on the GUI thread.
    bool minmax(const SampleSource& samples, model::Id source, uint16_t channel,
                model::Frames first, double fpb, int count, PeakPair* out);

    // For the tests: blocks the worker has read, and a wait for it to be idle.
    std::size_t loads() const;
    std::size_t blocks() const;
    void wait_idle() const;

private:
    struct Block {
        uint16_t channels = 0;
        std::vector<PeakPair> pairs;  // [step][channel]
        bool loaded = false, failed = false, queued = false;
        uint64_t used = 0;  // the build that last touched it
        SampleSource::BlockReader reader;
    };
    using Key = std::pair<model::Id, int64_t>;

    bool block_ready(const SampleSource& samples, model::Id source, int64_t index, bool& failed);
    void evict();
    void work();

    std::function<void()> on_ready_;
    std::size_t capacity_;
    mutable std::mutex m_;
    mutable std::condition_variable cv_, idle_;
    std::map<Key, std::shared_ptr<Block>> blocks_;
    std::vector<std::pair<Key, std::shared_ptr<Block>>> queue_;
    uint64_t build_ = 1;
    std::size_t loads_ = 0;
    bool busy_ = false, stop_ = false;
    std::thread worker_;
};

}  // namespace sonora::ui
