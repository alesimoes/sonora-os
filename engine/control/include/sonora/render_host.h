// SPDX-License-Identifier: GPL-3.0-or-later
//
// The seams of the offline bounce with inserts (ADR-0305): one render host
// as the render runner and the render hosting see it, what spawns them, and
// the clock and sleep the bounce thread waits with. The real ones are
// render_host_process.h's (sonora-plugin-host processes in render mode,
// steady_clock and the futex); tests inject in-process fakes and a clock
// that moves only when the test says, so no test waits on the wall clock.
//
// Never on an audio thread. RenderChainRunner::run() touches only the
// region, the parameter map and the clock of a host; everything else here
// is the bounce thread's.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "sonora/plugin/protocol.h"

namespace sonora {

// Forward-declared: host_supervisor.h holds unique_ptrs to the platform's
// ChildProcess, which only TUs that also see sonora/platform/process.h can
// instantiate; the bounce headers include this one widely.
namespace plugin_client {
struct ChainSpec;
}  // namespace plugin_client

class RenderHost {
public:
    virtual ~RenderHost() = default;

    // The channel region (contracts/plugin protocol.h, layout 1).
    virtual plugin::ChannelHeader& header() = 0;
    virtual void* region() = 0;
    virtual const plugin::Layout& layout() const = 0;
    virtual const plugin::ParamMap& map() const = 0;
    // Its own clock (render_mode.h): the runner bumps the tick and wakes it
    // after each submit. Null: nothing to wake (a fake the test drives).
    virtual plugin::ClockHeader* clock() = 0;

    enum class Startup { Starting, Ready, Failed };
    // One look, never a wait. Failed sets `error`, naming the plug-in.
    virtual Startup poll_startup(uint64_t now_ms, std::string& error) = 0;
    // The chain latency (chain + one IPC block) read at Ready through
    // checked_latency.
    virtual uint32_t latency_frames() const = 0;
    // The process still runs. False once it has exited or was killed.
    virtual bool running() = 0;
    // Why it is not running ("exited with code 4"), once it is not.
    virtual std::string exit_text() = 0;
    // Services its socket and drops what it sent (a render host has no
    // editor and nobody reads its gestures). False when it broke the
    // contract; `error` says how.
    virtual bool pump(uint64_t now_ms, std::string& error) = 0;
};

class RenderHostFactory {
public:
    virtual ~RenderHostFactory() = default;
    // Spawned and not waited for; null with `error` when it could not be.
    virtual std::unique_ptr<RenderHost> spawn(const plugin_client::ChainSpec& spec, std::string& error) = 0;
};

// The bounce thread's clock and sleep.
class RenderTiming {
public:
    virtual ~RenderTiming() = default;
    virtual uint64_t now_ns() = 0;
    // Sleeps until `word` is no longer `seen`, or `max_ns` passes, or
    // earlier: the caller looks again either way.
    virtual void wait_change(const std::atomic<uint32_t>& word, uint32_t seen, uint64_t max_ns) = 0;
};

}  // namespace sonora
