// SPDX-License-Identifier: GPL-3.0-or-later
//
// Where the monitor audio comes from (ADR-0361 section 2). phone/app adapts
// drivers/jack's tap, or a test tone; tests use a fake.
#pragma once

#include <cstddef>
#include <cstdint>

namespace sonora::phone {

class AudioTap {
public:
    virtual ~AudioTap() = default;
    // Joined to the engine's monitor output; false says "no audio to hear".
    virtual bool has_audio() const = 0;
    // The graph's rate; 0 while unknown.
    virtual uint32_t sample_rate() const = 0;
    // Up to `frames` stereo frames into `interleaved` (L, R, L, R ...).
    virtual std::size_t read(float* interleaved, std::size_t frames) = 0;
    // From the helper's loop: re-join the output if it went away.
    virtual void maintain(uint64_t now_ns) { (void)now_ns; }
};

}  // namespace sonora::phone
