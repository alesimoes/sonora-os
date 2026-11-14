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

namespace sonora::ltc {

// One producer and one consumer per ring: the audio thread owns push_input and
// pull_output, the control thread owns source() and sink().
class LtcTap {
public:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free, "audio-side counters must not lock");

    explicit LtcTap(std::size_t capacity_samples)
        : in_(capacity_samples), out_(capacity_samples), source_(in_), sink_(out_) {}

    // Audio thread.
    void push_input(const float* samples, std::size_t n) {
        const std::size_t took = in_.write(samples, n);
        if (took < n) overruns_.fetch_add(1, std::memory_order_relaxed);
    }
    void pull_output(float* dst, std::size_t n) {
        const std::size_t got = out_.read(dst, n);
        if (got < n) {
            std::memset(dst + got, 0, (n - got) * sizeof(float));
            underruns_.fetch_add(1, std::memory_order_relaxed);
        }
    }

    // Control thread.
    LtcSampleSource& source() { return source_; }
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
