// SPDX-License-Identifier: GPL-3.0-or-later
#include "fine_wave_cache.h"

#include <algorithm>
#include <cmath>

namespace sonora::ui {

namespace {

// One block's interleaved samples as min/max pairs per kFineStep frames.
void reduce(const std::vector<float>& pcm, uint16_t channels, std::vector<PeakPair>& pairs) {
    const std::size_t steps = static_cast<std::size_t>(kFineBlockFrames / kFineStep);
    pairs.assign(steps * channels, PeakPair{});
    for (std::size_t s = 0; s < steps; ++s) {
        for (uint16_t c = 0; c < channels; ++c) {
            float lo = pcm[(s * kFineStep) * channels + c], hi = lo;
            for (int f = 1; f < kFineStep; ++f) {
                const float v = pcm[(s * kFineStep + static_cast<std::size_t>(f)) * channels + c];
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
            pairs[s * channels + c] = {lo, hi};
        }
    }
}

}  // namespace

FineWaveCache::FineWaveCache(std::function<void()> on_ready, std::size_t capacity)
    : on_ready_(std::move(on_ready)), capacity_(capacity), worker_([this] { work(); }) {}

FineWaveCache::~FineWaveCache() {
    {
        std::lock_guard<std::mutex> lock(m_);
        stop_ = true;
    }
    cv_.notify_all();
    worker_.join();
}

void FineWaveCache::begin_build() {
    std::lock_guard<std::mutex> lock(m_);
    ++build_;
}

// Under m_. The least recently used blocks of earlier builds go, never one
// this build touched and never one being read.
void FineWaveCache::evict() {
    while (blocks_.size() > capacity_) {
        auto oldest = blocks_.end();
        for (auto it = blocks_.begin(); it != blocks_.end(); ++it) {
            const Block& b = *it->second;
            if (b.queued || b.used == build_) continue;
            if (oldest == blocks_.end() || b.used < oldest->second->used) oldest = it;
        }
        if (oldest == blocks_.end()) return;
        blocks_.erase(oldest);
    }
}

// Under m_.
bool FineWaveCache::block_ready(const SampleSource& samples, model::Id source, int64_t index,
                                bool& failed) {
    const Key key{source, index};
    auto it = blocks_.find(key);
    if (it == blocks_.end()) {
        auto b = std::make_shared<Block>();
        b->reader = samples.block_reader(source);
        if (!b->reader) {
            b->failed = true;
        } else {
            b->queued = true;
            queue_.emplace_back(key, b);
            cv_.notify_one();
        }
        it = blocks_.emplace(key, std::move(b)).first;
        it->second->used = build_;
        evict();
    }
    Block& b = *it->second;
    b.used = build_;
    failed = failed || b.failed;
    return b.loaded;
}

bool FineWaveCache::minmax(const SampleSource& samples, model::Id source, uint16_t channel,
                           model::Frames first, double fpb, int count, PeakPair* out) {
    if (count <= 0 || !(fpb > 0.0)) return false;
    const model::Frames end = first + static_cast<model::Frames>(std::ceil(count * fpb)) + 1;
    const int64_t b0 = std::max<model::Frames>(0, first) / kFineBlockFrames;
    const int64_t b1 = std::max<model::Frames>(0, end - 1) / kFineBlockFrames;
    std::lock_guard<std::mutex> lock(m_);
    bool all = true, failed = false;
    for (int64_t k = b0; k <= b1; ++k) all = block_ready(samples, source, k, failed) && all;
    if (failed || !all) return false;
    // The pair holding frame `f`, or nothing before the source's start.
    const auto pair_at = [&](model::Frames step, PeakPair& p) {
        const model::Frames f = step * kFineStep;
        if (f < 0) return false;
        const Block& b = *blocks_.find({source, f / kFineBlockFrames})->second;
        if (channel >= b.channels) return false;
        p = b.pairs[static_cast<std::size_t>((f % kFineBlockFrames) / kFineStep) * b.channels + channel];
        return true;
    };
    for (int i = 0; i < count; ++i) {
        const model::Frames a = first + std::llround(i * fpb);
        const model::Frames e = std::max(a + 1, first + static_cast<model::Frames>(std::llround((i + 1) * fpb)));
        const model::Frames s0 = a >= 0 ? a / kFineStep : -((-a + kFineStep - 1) / kFineStep);
        const model::Frames s1 = (e + kFineStep - 1) / kFineStep;
        bool any = false;
        PeakPair acc{}, p{};
        for (model::Frames s = s0; s < s1; ++s) {
            if (!pair_at(s, p)) continue;
            acc = any ? PeakPair{std::min(acc.min, p.min), std::max(acc.max, p.max)} : p;
            any = true;
        }
        out[i] = any ? acc : PeakPair{};
    }
    return true;
}

void FineWaveCache::work() {
    for (;;) {
        std::shared_ptr<Block> b;
        model::Frames first = 0;
        {
            std::unique_lock<std::mutex> lock(m_);
            cv_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_) return;
            first = queue_.front().first.second * kFineBlockFrames;
            b = queue_.front().second;
            queue_.erase(queue_.begin());
            busy_ = true;
        }
        std::vector<float> pcm;
        uint16_t channels = 0;
        const bool ok = b->reader(first, kFineBlockFrames, pcm, channels) && channels > 0 &&
                        pcm.size() == static_cast<std::size_t>(kFineBlockFrames) * channels;
        std::vector<PeakPair> pairs;
        if (ok) reduce(pcm, channels, pairs);
        {
            std::lock_guard<std::mutex> lock(m_);
            ++loads_;
            b->queued = false;
            b->reader = nullptr;
            if (ok) {
                b->pairs = std::move(pairs);
                b->channels = channels;
                b->loaded = true;
            } else {
                b->failed = true;
            }
        }
        // Redraw is asked before idle is announced, so a waiter that sees
        // idle also sees the redraw.
        if (ok && on_ready_) on_ready_();
        {
            std::lock_guard<std::mutex> lock(m_);
            busy_ = false;
        }
        idle_.notify_all();
    }
}

std::size_t FineWaveCache::loads() const {
    std::lock_guard<std::mutex> lock(m_);
    return loads_;
}

std::size_t FineWaveCache::blocks() const {
    std::lock_guard<std::mutex> lock(m_);
    return blocks_.size();
}

void FineWaveCache::wait_idle() const {
    std::unique_lock<std::mutex> lock(m_);
    idle_.wait(lock, [this] { return queue_.empty() && !busy_; });
}

}  // namespace sonora::ui
