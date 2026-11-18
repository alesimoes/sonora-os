// SPDX-License-Identifier: GPL-3.0-or-later
//
// A jump in a follower's stream (ADR-0289 §2, follower xrun): frames that
// the follower lost and the engine replaced with silence (positive), or
// frames the engine dropped to keep the ring from overflowing (negative).
// The count is exact; the take's marker list carries it the way
// clock_discontinuities() does, so a take is never silently shifted.
#pragma once

#include <cstdint>

namespace sonora::clock_domain {

enum class DiscontinuityCause : uint32_t {
    // The follower's frame clock jumped (a backend xrun): its lost frames
    // were replaced in place by as many frames of silence. The timeline
    // does not move; the audio there is silence.
    DeviceGap = 0,
    // The rest shift the follower's audio on the master's timeline by
    // `frames` from master_frame on:
    RingOverrun = 1,    // the ring was full when the follower wrote; dropped
    RingUnderrun = 2,   // the ring was empty when the master read; silence
    Recentre = 3,       // the master dropped frames to bring the fill back
    // The follower's frame counter went backwards (a device restart). The
    // audio is not shifted, so `frames` is 0; the servo locks again.
    ClockReset = 4,
};

// Trivial, no member initialisers: it crosses threads through a RingBuffer.
struct Discontinuity {
    // Master frame at which the jump reaches the master's timeline, rounded
    // to the nearest frame.
    uint64_t master_frame;
    // Positive: silence inserted; negative: frames removed.
    int64_t frames;
    DiscontinuityCause cause;
};

}  // namespace sonora::clock_domain
