// SPDX-License-Identifier: GPL-3.0-or-later
//
// The monitor audio, as s16le stereo blocks, handed to every listening phone
// (ADR-0361 section 2). Each listener has a bounded queue: a slow phone
// loses its oldest blocks and nobody waits for it. One thread only (the
// helper's loop); not used on any audio thread.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace sonora::phone {

constexpr int kMaxListeners = 4;

// Seconds of stream each listener may fall behind before it loses audio. A
// Wi-Fi retransmission stalls TCP for 200 to 500 ms and the phone keeps a
// reserve of up to 3 s (ADR-0361 section 9): what is queued here during a
// stall is played late, not lost, and the page cuts a backlog itself.
constexpr std::size_t kListenerQueueSeconds = 4;

// Bytes per listener for a stream of s16 stereo at up to `max_rate`.
constexpr std::size_t listener_queue_bytes(uint32_t max_rate) {
    return static_cast<std::size_t>(max_rate) * 4 * kListenerQueueSeconds;
}

// Interleaved float samples in [-1, 1] to s16 little-endian, clamped,
// appended to `out`.
void append_s16le(const float* interleaved, std::size_t samples, std::string& out);

class PcmFanout {
public:
    // `max_queued_bytes` per listener: listener_queue_bytes() in the helper.
    explicit PcmFanout(std::size_t max_queued_bytes);

    // A listener id, or -1 when kMaxListeners already listen.
    int add();
    void remove(int id);
    int listeners() const;

    // To every listener; a queue past its bound drops its oldest blocks.
    void push(const std::string& block);
    // The oldest block queued for `id`, moved into `out`; false if none.
    bool next(int id, std::string& out);

    std::size_t queued_bytes(int id) const;
    uint64_t dropped_blocks(int id) const;

private:
    struct Listener {
        bool used = false;
        std::deque<std::string> blocks;
        std::size_t bytes = 0;
        uint64_t dropped = 0;
    };
    const Listener* find(int id) const;

    std::size_t max_bytes_;
    std::vector<Listener> slots_;
};

}  // namespace sonora::phone
