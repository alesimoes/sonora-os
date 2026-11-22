// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ChainRunner of the offline bounce with inserts (ADR-0305): the same
// Session::process(), plan and PDC as the live engine, with the render hosts
// behind the InsertChain nodes instead of the live ones.
//
// Same pipeline as the live client (contracts/plugin kPipelineDepth 1): a
// callback collects the block its node submitted in the previous callback
// and submits this one, so the IPC block the host's latency_frames counts is
// the same block here and the plan's PDC lines the file up exactly as it
// lines up playback. What differs is that a block is never missed: between
// two process() calls the bounce thread calls await_all(), which waits for
// every host to complete what it was given (a ~20 us spin, then the futex on
// done_word, 10 s per block), so run() always finds its host idle.
//
// That pipeline is also the wave of R0's measurement: every chain of one
// callback reads only what the previous callback returned, so the whole
// graph's chains are independent and run in parallel, each in its own host
// process, between two calls. There are no levels to wait between, and no
// width to cap: a host is a process, and the scheduler shares the cores.
//
// run() therefore never waits, as the interface requires: it writes the
// region, collects, submits, bumps the host's own clock and wakes it
// (common/platform wake_all, the audited RT call). A fault it finds (a host
// not idle, which await_all makes a broken contract, or a node of a shape
// the host was not laid out for) is recorded, the rest of the bounce plays
// silence, and the bounce thread reads failure() after the call and aborts.
//
// Never installed in the live session; the live engine's runner is
// PluginChainRunner. Single-threaded: the bounce's session has no graph
// workers, and run() and await_all() are both the bounce thread's.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sonora/chain_runner.h"
#include "sonora/render_host.h"

namespace sonora {

// The generation a render plan names every slot at: the hosts are bound
// once, for the bounce, and never swapped.
inline constexpr uint32_t kRenderGeneration = 1;

class RenderChainRunner final : public ChainRunner {
public:
    static constexpr uint64_t kBlockTimeoutNs = 10'000'000'000ull;   // the plan's 10 s
    static constexpr uint64_t kSpinNs = 20'000;                      // R0: ~20 us, then the futex
    // How long one futex sleep lasts before the process is looked at again.
    static constexpr uint64_t kSliceNs = 50'000'000;

    // Slot i is hosts[i]; not owned, they outlive the runner.
    RenderChainRunner(std::vector<RenderHost*> hosts, uint32_t block_frames);

    void begin(uint64_t now_ns) noexcept SONORA_RT override;
    void run(const PlanNode& node, const float* const in[2], float* const out[2], uint32_t frames,
             const ChainParamEvent* events, uint32_t event_count) noexcept SONORA_RT override;
    void run_keyed(const PlanNode& node, const float* const in[2], const float* const* key,
                   float* const out[2], uint32_t frames, const ChainParamEvent* events,
                   uint32_t event_count) noexcept SONORA_RT override;
    void end() noexcept SONORA_RT override;
    void skip(const PlanNode& node, float* const out[2], uint32_t frames) noexcept SONORA_RT override;
    uint32_t block_frames() const noexcept SONORA_RT override { return block_frames_; }

    enum class Fault {
        None,
        Timeout,   // no block back within kBlockTimeoutNs
        Exited,    // the host process ended
        Faulted,   // the region says Faulted, Refused or Stopped
        NotIdle,   // run() found a block still out: await_all was skipped
        Shape,     // a node the host was not laid out for
    };
    struct Failure {
        Fault fault = Fault::None;
        uint32_t slot = 0;
        // The chain index the host reported running (or refusing), -1 when
        // it named none.
        int32_t instance = -1;
        std::string detail;   // exit text, when it exited
    };

    // The bounce thread, between process() calls: every block submitted
    // comes back, or the first host that does not is the failure. False
    // then (and once anything failed); nothing more is submitted.
    bool await_all(RenderTiming& timing);
    bool failed() const { return failure_.fault != Fault::None; }
    const Failure& failure() const { return failure_; }
    // Non-finite samples a host returned, zeroed in the copy (protocol.h
    // collect_output). Counted: the render keeps going, as playback would.
    uint64_t nonfinite_samples() const { return nonfinite_; }
    uint64_t blocks_submitted() const { return submitted_; }

private:
    struct Slot {
        RenderHost* host = nullptr;
        plugin::EngineChannel eng;
    };
    void fail(Fault f, uint32_t slot) noexcept SONORA_RT;
    void process(const PlanNode& node, const float* const in[2], const float* const* key,
                 float* const out[2], uint32_t frames, const ChainParamEvent* events,
                 uint32_t event_count) noexcept SONORA_RT;
    bool await_one(uint32_t slot, RenderTiming& timing);

    std::vector<Slot> slots_;
    uint32_t block_frames_;
    Failure failure_;
    uint64_t nonfinite_ = 0;
    uint64_t submitted_ = 0;
};

}  // namespace sonora
