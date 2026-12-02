// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/monitor_tap.h"

#include "sonora/pair_ring.h"

namespace sonora {

bool MonitorTap::prepare(uint32_t sample_rate, uint32_t max_frames) {
    sample_rate_ = sample_rate;
    // Plain sample picking to about 12 kHz (ADR-0354 §2): a goniometer shows
    // a shape, so aliasing does not matter and no filter runs.
    const uint32_t d = (sample_rate + kTargetRate / 2) / kTargetRate;
    decimation_ = d == 0 ? 1 : d;
    slots_.reset(new std::atomic<uint64_t>[kRingPairs]);
    for (std::size_t i = 0; i < kRingPairs; ++i) slots_[i].store(0, std::memory_order_relaxed);
    count_.store(0, std::memory_order_relaxed);
    return meter_.prepare(static_cast<double>(sample_rate), max_frames, 2);
}

void MonitorTap::select(TapSource kind, uint32_t index) noexcept {
    const uint32_t i = kind == TapSource::Bus || kind == TapSource::Track ? index : 0;
    selected_.store(pack(kind, i), std::memory_order_release);
}

bool MonitorTap::select_checked(TapSource kind, uint32_t index, uint32_t tracks,
                                uint32_t buses) noexcept {
    if (kind == TapSource::Track && index >= tracks) return false;
    if (kind == TapSource::Bus && index >= buses) return false;
    select(kind, index);
    return true;
}

TapSource MonitorTap::selected_kind() const noexcept {
    return static_cast<TapSource>(selected_.load(std::memory_order_relaxed) >> 32);
}

uint32_t MonitorTap::selected_index() const noexcept {
    return static_cast<uint32_t>(selected_.load(std::memory_order_relaxed));
}

TapSource MonitorTap::active_kind() const noexcept {
    return static_cast<TapSource>(shown_.load(std::memory_order_relaxed) >> 32);
}

uint32_t MonitorTap::active_index() const noexcept {
    return static_cast<uint32_t>(shown_.load(std::memory_order_relaxed));
}

void MonitorTap::begin_block() noexcept SONORA_RT {
    const uint64_t want = selected_.load(std::memory_order_acquire);
    const bool reset = reset_.exchange(false, std::memory_order_acq_rel);
    const bool switched = want != active_.load(std::memory_order_relaxed);
    if (!switched && !reset) return;
    if (switched) {
        active_.store(want, std::memory_order_relaxed);
        phase_ = 0;
    }
    // The meter clears its gates inside its own next process(), on whichever
    // thread runs the strip: nothing heavy happens here.
    meter_.request_reset();
    shown_.store(want, std::memory_order_relaxed);
    source_start_.store(count_.load(std::memory_order_relaxed), std::memory_order_relaxed);
    generation_.store(generation_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
}

void MonitorTap::measure(const float* const* lr, uint32_t frames) noexcept SONORA_RT {
    meter_.process(lr, frames);
    const float* const left = lr[0];
    const float* const right = lr[1];
    for (uint32_t i = 0; i < frames; ++i) {
        if (phase_ == 0) pair_ring_push(slots_.get(), kRingPairs, count_, left[i], right[i]);
        if (++phase_ == decimation_) phase_ = 0;
    }
}

std::size_t MonitorTap::copy_pairs(uint64_t from, float* out, std::size_t max,
                                   uint64_t* first) const noexcept {
    if (!slots_) return 0;
    return pair_ring_copy(slots_.get(), kRingPairs, count_, from, out, max, first);
}

}  // namespace sonora
