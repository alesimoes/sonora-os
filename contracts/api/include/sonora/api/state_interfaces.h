// SPDX-License-Identifier: GPL-3.0-or-later
//
// State block layout 11 (ADR-0289 §4): one InterfaceState per audio
// interface of the open device set, a fixed kMaxInterfaces of them after the
// aux buses, so the block's size never depends on what is plugged in. Its
// own header so state_block.h does not grow; state_block.h includes it.
//
// Each word is read on its own, outside the header's seqlock, as a meter's
// loudness is: a drift reading beside a fill one publish older is still what
// the Interfaces panel shows. A slot whose display_index is 0 is unused.
#pragma once

#include <atomic>
#include <cstdint>

namespace sonora::api {

// The same number as backend::kMaxDevices (ADR-0289), which contracts/api
// may not include.
inline constexpr uint32_t kMaxInterfaces = 8;

// Append-only: InterfaceState::lock.
enum class InterfaceLock : uint32_t {
    Closed = 0,    // not running
    Locking = 1,   // a follower whose drift servo has not settled: arming is refused
    Locked = 2,    // the master, or a follower whose servo settled
    // A follower on the master's own word clock (ADR-0125): no resampling,
    // its ratio exactly 1.
    Pinned = 3,
    Gone = 4,      // unplugged or failed in this run
};
inline constexpr uint32_t kLastInterfaceLock = static_cast<uint32_t>(InterfaceLock::Gone);

struct alignas(64) InterfaceState {
    std::atomic<uint32_t> display_index;   // "Interface N"; 0: slot unused
    std::atomic<uint32_t> lock;            // InterfaceLock
    std::atomic<uint32_t> master;          // 1 on the clock master
    // The follower's resampler ratio minus 1, in parts per billion: what its
    // clock runs fast (+) or slow (-) against the master's. 0 on the master.
    std::atomic<int32_t> ratio_ppb;
    std::atomic<uint32_t> ring_fill;       // frames in the capture ring
    std::atomic<uint32_t> xruns;           // this run's, rings' and backend's
    // Frames, at the master's rate: the ring and resampler delay (0 on the
    // master), and the converter round trip halves.
    std::atomic<uint32_t> domain_latency;
    std::atomic<uint32_t> in_latency;
    std::atomic<uint32_t> out_latency;
    // 1 when in/out_latency come from ADR-0019's loopback; 0 when they are
    // the driver's report, which the panel flags.
    std::atomic<uint32_t> latency_measured;
};

// What one publish writes of an interface.
struct InterfaceFields {
    uint32_t display_index = 0;
    InterfaceLock lock = InterfaceLock::Closed;
    bool master = false;
    int32_t ratio_ppb = 0;
    uint32_t ring_fill = 0;
    uint32_t xruns = 0;
    uint32_t domain_latency = 0;
    uint32_t in_latency = 0;
    uint32_t out_latency = 0;
    bool latency_measured = false;
};

// Stores `fields` into `slot`, word by word. Never waits.
inline void store_interface(InterfaceState& slot, const InterfaceFields& f) {
    constexpr auto rel = std::memory_order_release;
    slot.lock.store(static_cast<uint32_t>(f.lock), rel);
    slot.master.store(f.master ? 1u : 0u, rel);
    slot.ratio_ppb.store(f.ratio_ppb, rel);
    slot.ring_fill.store(f.ring_fill, rel);
    slot.xruns.store(f.xruns, rel);
    slot.domain_latency.store(f.domain_latency, rel);
    slot.in_latency.store(f.in_latency, rel);
    slot.out_latency.store(f.out_latency, rel);
    slot.latency_measured.store(f.latency_measured ? 1u : 0u, rel);
    slot.display_index.store(f.display_index, rel);
}

// The slot read back, each word on its own.
inline InterfaceFields load_interface(const InterfaceState& slot) {
    constexpr auto acq = std::memory_order_acquire;
    InterfaceFields f;
    f.display_index = slot.display_index.load(acq);
    const uint32_t lock = slot.lock.load(acq);
    f.lock = lock > kLastInterfaceLock ? InterfaceLock::Closed : static_cast<InterfaceLock>(lock);
    f.master = slot.master.load(acq) != 0;
    f.ratio_ppb = slot.ratio_ppb.load(acq);
    f.ring_fill = slot.ring_fill.load(acq);
    f.xruns = slot.xruns.load(acq);
    f.domain_latency = slot.domain_latency.load(acq);
    f.in_latency = slot.in_latency.load(acq);
    f.out_latency = slot.out_latency.load(acq);
    f.latency_measured = slot.latency_measured.load(acq) != 0;
    return f;
}

}  // namespace sonora::api
