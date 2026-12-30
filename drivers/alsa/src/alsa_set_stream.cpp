// SPDX-License-Identifier: GPL-3.0-or-later
#include "alsa_set_stream.h"

#include <pthread.h>
#include <sched.h>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <system_error>

#include "sonora/alsa_convert.h"

namespace sonora::alsa_set {
namespace {

using alsa::Status;
using backend::DeviceState;

// How long begin() waits before the thread looks at its stop flag: the
// bound on stop().
constexpr int kWaitMs = 100;

uint64_t steady_ns() noexcept {
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                     std::chrono::steady_clock::now().time_since_epoch())
                                     .count());
}

}  // namespace

SetStream::SetStream(std::unique_ptr<alsa::Duplex> duplex, const alsa::DuplexInfo& info,
                     uint32_t index, int rt_priority, std::atomic<uint32_t>& xruns)
    : duplex_(std::move(duplex)), info_(info), index_(index), rt_priority_(rt_priority),
      xruns_(xruns) {
    const std::size_t period = info_.period_frames;
    in_planar_.assign(static_cast<std::size_t>(info_.in_channels) * period, 0.0f);
    out_planar_.assign(static_cast<std::size_t>(info_.out_channels) * period, 0.0f);
    in_write_.assign(info_.in_channels, nullptr);
    in_bufs_.assign(info_.in_channels, nullptr);
    for (uint32_t c = 0; c < info_.in_channels; ++c) {
        in_write_[c] = in_planar_.data() + c * period;
        in_bufs_[c] = in_write_[c];
    }
    out_bufs_.assign(info_.out_channels, nullptr);
    for (uint32_t c = 0; c < info_.out_channels; ++c) out_bufs_[c] = out_planar_.data() + c * period;
}

SetStream::~SetStream() { stop(); }

void SetStream::bind(backend::ProcessCallback* master, backend::DeviceStream* follower) noexcept {
    master_ = master;
    follower_ = follower;
}

bool SetStream::start(std::string& error) {
    if (thread_.joinable()) return true;
    if (state() == DeviceState::Gone) {
        error = "it was unplugged or failed";
        return false;
    }
    if (!duplex_->start(error)) return false;
    frames_.store(0, std::memory_order_relaxed);
    last_ns_.store(0, std::memory_order_relaxed);
    stop_.store(false, std::memory_order_relaxed);
    state_.store(static_cast<uint32_t>(DeviceState::Running), std::memory_order_release);
    try {
        thread_ = std::thread([this] { run(); });
    } catch (const std::system_error& e) {
        error = std::string("cannot start its audio thread: ") + e.what();
        state_.store(static_cast<uint32_t>(DeviceState::Closed), std::memory_order_release);
        return false;
    }
    return true;
}

void SetStream::stop() noexcept {
    stop_.store(true, std::memory_order_relaxed);
    if (thread_.joinable()) thread_.join();
    if (state() != DeviceState::Gone) {
        state_.store(static_cast<uint32_t>(DeviceState::Closed), std::memory_order_release);
    }
    rt_granted_.store(0, std::memory_order_relaxed);
}

void SetStream::set_up_thread() noexcept {
    char name[16];
    std::snprintf(name, sizeof name, "sonora-dev%u", index_ + 1);
    pthread_setname_np(pthread_self(), name);
    if (rt_priority_ <= 0) return;
    sched_param sp{};
    sp.sched_priority = rt_priority_;
    // Refused without an rtprio limit: the device still runs, and
    // rt_granted() says 0 for the control thread to report.
    if (pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0) {
        rt_granted_.store(rt_priority_, std::memory_order_relaxed);
    }
}

Status SetStream::cycle(const alsa::Cycle& cy) noexcept {
    run_engine(cy);
    return duplex_->commit();
}

void SetStream::run_engine(const alsa::Cycle& cy) noexcept {
    const uint32_t n = cy.frames;
    if (n == 0 || n > info_.period_frames) {
        // Never seen on a duplex opened with a fixed period; silence rather
        // than a buffer overflow, counted as an xrun so the gap is known.
        std::memset(cy.playback, 0,
                    static_cast<std::size_t>(n) * info_.out_channels * alsa::bytes_per_sample(info_.out_format));
        xruns_.fetch_add(1, std::memory_order_acq_rel);
        frames_.fetch_add(n, std::memory_order_acq_rel);
        return;
    }
    alsa::deinterleave(info_.in_format, cy.capture, info_.in_channels, in_write_.data(),
                       info_.in_channels, n);
    const backend::AudioBlock block{in_bufs_.data(), info_.in_channels, out_bufs_.data(),
                                    info_.out_channels, n, frames_.load(std::memory_order_relaxed),
                                    cy.stamp_ns};
    if (master_ != nullptr) {
        master_->process(block);
    } else if (follower_ != nullptr) {
        follower_->transfer(block);
    } else {
        for (float* o : out_bufs_) std::memset(o, 0, sizeof(float) * n);
    }
    alsa::interleave(info_.out_format, out_bufs_.data(), info_.out_channels, cy.playback,
                     info_.out_channels, n);
    // After the period ran: the engine's servo reads this count as the
    // frames this device has delivered.
    frames_.fetch_add(n, std::memory_order_acq_rel);
}

void SetStream::run() noexcept {
    set_up_thread();
    alsa::Cycle cy;
    while (!stop_.load(std::memory_order_relaxed)) {
        Status st = duplex_->begin(kWaitMs, cy);
        if (st == Status::Timeout) continue;
        if (st == Status::Ready) {
            st = cycle(cy);
            last_ns_.store(steady_ns(), std::memory_order_release);
        }
        if (st == Status::Xrun) {
            // The capture lost between the last read and the restart is at
            // least a period; the clock jumps by it, so the follower's ring
            // fills the hole with exactly that much silence, marked.
            xruns_.fetch_add(1, std::memory_order_acq_rel);
            frames_.fetch_add(info_.period_frames, std::memory_order_acq_rel);
            if (!duplex_->recover()) st = Status::Gone;
        }
        if (st == Status::Gone) {
            state_.store(static_cast<uint32_t>(DeviceState::Gone), std::memory_order_release);
            break;
        }
    }
}

}  // namespace sonora::alsa_set
