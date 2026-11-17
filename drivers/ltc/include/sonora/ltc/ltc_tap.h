// SPDX-License-Identifier: GPL-3.0-or-later
// The audio-thread tap for LTC (ADR-0124 §7): one SPSC ring per direction
// between the audio callback and the control-thread drivers.
//
// Input: the callback calls push_input() with one channel's period; the
// chase driver reads it through source(). Output: the generator writes
// through sink(); the callback calls pull_output() and gets silence for
// whatever the ring lacks. Both audio-side calls are allocation-, lock- and
// IO-free; a full input ring drops the newest samples; overruns()/underruns()
// count calls that came up short, not samples.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "sonora/ltc/ltc_sync.h"
#include "sonora/ringbuffer.h"
#include "sonora/rt.h"

namespace sonora::ltc {

// One producer and one consumer per ring: the audio thread owns push_input and
// pull_output, the control thread owns source() and sink().
class LtcTap {
public:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "audio-side counters must not lock");

    explicit LtcTap(std::size_t capacity_samples)
        : in_(capacity_samples), out_(capacity_samples), source_(in_), sink_(out_) {}

    // Audio thread.
    void push_input(const float* samples, std::size_t n) noexcept SONORA_RT {
        const std::size_t took = in_.write(samples, n);
        if (took < n) overruns_.fetch_add(1, std::memory_order_relaxed);
    }
    // Returns how many samples came from the ring; the rest are silence.
    std::size_t pull_output(float* dst, std::size_t n) noexcept SONORA_RT {
        const std::size_t got = out_.read(dst, n);
        if (got < n) {
            std::memset(dst + got, 0, (n - got) * sizeof(float));
            underruns_.fetch_add(1, std::memory_order_relaxed);
        }
        return got;
    }
    // Drops up to `most` samples the generator wrote and nobody will play,
    // in bounded steps: the callback calls it while no output is chosen.
    void discard_output(std::size_t most) noexcept SONORA_RT {
        float scratch[256];
        while (most > 0) {
            const std::size_t step = most < 256 ? most : 256;
            const std::size_t got = out_.read(scratch, step);
            if (got == 0) return;
            most -= got;
        }
    }

    // Samples the generator has written and the callback not yet played, so
    // the callback can wait for a cushion before it starts to play them.
    std::size_t output_queued() const noexcept SONORA_RT { return out_.read_space(); }

    // Control thread.
    LtcSampleSource& source() { return source_; }
    // Drops what the input ring holds: samples of a channel no longer
    // chased must not reach a decoder started for another one.
    void discard_input() {
        float scratch[256];
        while (in_.read(scratch, sizeof scratch / sizeof scratch[0]) > 0) {
        }
    }
    LtcSampleSink& sink() { return sink_; }
    std::uint64_t overruns() const { return overruns_.load(std::memory_order_relaxed); }
    std::uint64_t underruns() const { return underruns_.load(std::memory_order_relaxed); }

private:
    class Source final : public LtcSampleSource {
    public:
        explicit Source(RingBuffer<float>& r) : r_(r) {}
        std::size_t read(Span<float> out) override { return r_.read(out.data, out.size); }
    private:
        RingBuffer<float>& r_;
    };
    class Sink final : public LtcSampleSink {
    public:
        explicit Sink(RingBuffer<float>& r) : r_(r) {}
        std::size_t write(Span<const float> in) override { return r_.write(in.data, in.size); }
    private:
        RingBuffer<float>& r_;
    };

    RingBuffer<float> in_;
    RingBuffer<float> out_;
    Source source_;
    Sink sink_;
    std::atomic<std::uint64_t> overruns_{0};
    std::atomic<std::uint64_t> underruns_{0};
};

}  // namespace sonora::ltc
