// SPDX-License-Identifier: GPL-3.0-or-later
//
// A listening JACK client with two input ports joined to the engine's
// monitor pair (ADR-0361 section 2), for the phone helper. It requests no
// latency and no buffer size: it takes the graph as it is. Its callback only
// copies into pre-sized rings and counts what did not fit; the reader drains
// them from an ordinary thread. Joining and re-joining the ports, which
// talks to the server, happens in maintain(), never in the callback.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace sonora {

class JackTap {
public:
    struct Options {
        std::string client_name = "sonora-phone";
        std::string source_left = "sonora:out_1";
        std::string source_right = "sonora:out_2";
        double ring_seconds = 1.0;   // at the graph's rate, sized at open
    };

    explicit JackTap(Options options);
    ~JackTap();
    JackTap(const JackTap&) = delete;
    JackTap& operator=(const JackTap&) = delete;

    // Opens the client (never starting a server) and activates it. False,
    // with `error`, when no server answers; the caller may try again.
    bool open(std::string& error);
    bool is_open() const;
    // Connects the inputs to the sources if they exist and are not yet
    // connected. Call from the helper's loop, now and then.
    void maintain();
    // Both inputs have a connection.
    bool joined() const;
    uint32_t sample_rate() const;
    // Up to `frames` frames, interleaved L R, from the rings.
    std::size_t read(float* interleaved, std::size_t frames);
    // Callback blocks that found the rings full (the reader fell behind).
    uint64_t dropped_blocks() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace sonora
