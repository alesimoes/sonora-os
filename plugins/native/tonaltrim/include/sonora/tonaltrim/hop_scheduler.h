// SPDX-License-Identifier: GPL-3.0-or-later
//
// The fixed internal grid (ADR-0333 §1): host blocks of any size go into a
// pre-allocated FIFO of one hop per channel; whenever it is full the hop
// callback runs, and the hop it wrote out is played during the next hop's
// worth of host samples. Hence a constant latency of exactly one hop and an
// output that depends only on the sample stream since reset(), never on how
// the host cut it into blocks: the same samples reach the same hops in the
// same order, whatever the block size.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "sonora/rt.h"

namespace sonora::tonaltrim {

class HopScheduler {
public:
    static constexpr double kOutMax = 3.0e38;

    // Allocates: channels x hop in and out.
    void prepare(std::uint32_t channels, std::uint32_t hop) {
        channels_ = channels;
        hop_ = hop;
        in_.assign(static_cast<std::size_t>(channels) * hop, 0.0);
        out_.assign(static_cast<std::size_t>(channels) * hop, 0.0);
        reset();
    }
    void reset() noexcept SONORA_RT {
        std::fill(in_.begin(), in_.end(), 0.0);
        std::fill(out_.begin(), out_.end(), 0.0);
        fill_ = 0;
    }
    std::uint32_t hop() const noexcept { return hop_; }
    // Channel c's full input hop and the output hop the callback writes.
    const double* hop_in(std::uint32_t c) const noexcept { return in_.data() + c * hop_; }
    double* hop_out(std::uint32_t c) noexcept { return out_.data() + c * hop_; }

    // in may alias out (a host's in-place buffer): every chunk reads its
    // input before it writes the same range. Non-finite input enters as 0
    // (a real-time fault never reaches the analysis). on_hop() is called
    // with no argument each time a hop is full.
    template <typename OnHop>
    void process(const float* const* in, float* const* out, std::uint32_t frames, OnHop&& on_hop) noexcept SONORA_RT {
        std::uint32_t done = 0;
        while (done < frames) {
            const std::uint32_t n = std::min(frames - done, hop_ - fill_);
            for (std::uint32_t c = 0; c < channels_; ++c) {
                double* fi = in_.data() + c * hop_ + fill_;
                const double* fo = out_.data() + c * hop_ + fill_;
                const float* src = in[c] + done;
                float* dst = out[c] + done;
                for (std::uint32_t i = 0; i < n; ++i) {
                    const double x = src[i];
                    fi[i] = (x - x == 0.0) ? x : 0.0;  // finite test without <cmath>
                    // Within float range (a +3 dB lift of a near-FLT_MAX
                    // input must not leave as Inf) and never NaN.
                    const double y = fo[i];
                    dst[i] = (y - y == 0.0) ? static_cast<float>(std::clamp(y, -kOutMax, kOutMax)) : 0.0f;
                }
            }
            fill_ += n;
            done += n;
            if (fill_ == hop_) {
                on_hop();
                fill_ = 0;
            }
        }
    }

private:
    std::uint32_t channels_ = 0, hop_ = 0, fill_ = 0;
    std::vector<double> in_, out_;
};

}  // namespace sonora::tonaltrim
