// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/balance_analyser.h"

#include <algorithm>
#include <array>
#include <chrono>

#include "sonora/api/balance_analysis.h"

namespace sonora {

static_assert(api::kBalancePoints == spectral_match::kCurvePoints &&
                  api::kBalanceHopFrames == spectral_match::kCurveHop &&
                  api::kMaxBalanceSources + 1 == BalanceTap::kSlots,
              "the contract's grid, hop and sources are the engine's");

namespace {

// A tenth of what the ring holds with every slot in use, so a late look
// loses nothing.
constexpr auto kLook = std::chrono::milliseconds(50);

}  // namespace

BalanceAnalyser::BalanceAnalyser(BalanceTap& tap, uint32_t sample_rate)
    : tap_(tap), sample_rate_(sample_rate), samples_(tap.max_chunk_samples()) {
    usable_ = averager_.prepare(sample_rate, 1);
    dropped_base_ = tap_.dropped();
}

BalanceAnalyser::~BalanceAnalyser() { stop(); }

void BalanceAnalyser::start() {
    if (thread_.joinable()) return;
    thread_ = std::thread([this]() { run(); });
}

void BalanceAnalyser::stop() {
    if (!thread_.joinable()) return;
    {
        std::lock_guard<std::mutex> lock(wake_mutex_);
        stopping_ = true;
    }
    wake_.notify_all();
    thread_.join();
    stopping_ = false;
}

void BalanceAnalyser::run() {
    std::unique_lock<std::mutex> lock(wake_mutex_);
    while (!stopping_) {
        lock.unlock();
        drain();
        lock.lock();
        wake_.wait_for(lock, kLook, [this]() { return stopping_.load(); });
    }
}

void BalanceAnalyser::drain() {
    BalanceTap::Chunk chunk;
    // What stop() leaves in the ring is read when the thread starts again.
    while (!stopping_ && tap_.read(chunk, samples_.data())) {
        // Taken per chunk, so averages() never waits for a whole ring.
        std::lock_guard<std::mutex> lock(mutex_);
        if (!usable_) continue;
        if (chunk.table != table_ || chunk.slots != used_) {
            table_ = chunk.table;
            used_ = chunk.slots;
            restart_locked();
            // As many slots as there are: each costs a transform a window.
            averager_.prepare(sample_rate_, used_);
            if (used_ > 1) averager_.set_gate(1, used_ - 1);
        } else if (chunk.breaks != 0) {
            averager_.break_stream();
        }
        std::array<const float*, 2 * BalanceTap::kSlots> planes{};
        for (std::size_t p = 0; p < 2 * std::size_t{chunk.slots}; ++p) {
            planes[p] = samples_.data() + p * chunk.frames;
        }
        averager_.push(planes.data(), chunk.slots, chunk.frames);
    }
}

void BalanceAnalyser::restart_locked() {
    averager_.reset();
    ++generation_;
    dropped_base_ = tap_.dropped();
}

void BalanceAnalyser::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    restart_locked();
}

BalanceAnalyser::Averages BalanceAnalyser::averages() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Averages a;
    a.generation = generation_;
    a.table = table_;
    a.windows = averager_.windows();
    a.dropped = tap_.dropped() - dropped_base_;
    for (uint32_t s = 0; s < used_; ++s) a.power.push_back(averager_.mean(s));
    return a;
}

}  // namespace sonora
