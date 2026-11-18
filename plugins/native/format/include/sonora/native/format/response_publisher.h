// SPDX-License-Identifier: GPL-3.0-or-later
//
// The bundle's side of the response-publish hook (contracts/plugin
// response_hook.h, ADR-0272 amendment 2026-11-17): evaluates the bridged
// Processor's ResponseModel onto the insert's telemetry block when the
// host's control thread asks and a parameter or the band changed.
//
// Format-neutral, so it is tested without DPF or a host; the DPF glue only
// registers hook() with the host.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include "sonora/native/format/bridge.h"
#include "sonora/plugin/response_hook.h"

namespace sonora::native {
class Telemetry;
}

namespace sonora::native::format {

class ResponsePublisher {
public:
    // `bridge` outlives this object. Not RT: sizes the value copies.
    explicit ResponsePublisher(Bridge& bridge);
    ~ResponsePublisher();
    ResponsePublisher(const ResponsePublisher&) = delete;
    ResponsePublisher& operator=(const ResponsePublisher&) = delete;

    // The shared block (TelemetryBlock*), or nullptr for none. Not while
    // publish() may run.
    void set_block(void* block) noexcept;
    // The rate the frequency curves are drawn at. Not while publish() may run.
    void set_sample_rate(double rate) noexcept;

    // The host transport's tempo (0: none), as the audio callback sees it;
    // the delay's graph follows it when tempo sync is on. A relaxed atomic
    // store, so the audio thread may call it every block.
    void set_host_tempo(double bpm) noexcept { host_tempo_.store(static_cast<float>(bpm), std::memory_order_relaxed); }

    // True when there is a model and a block, i.e. worth registering.
    bool active() const noexcept;
    // The host's control thread (one caller at a time); see response_hook.h.
    // Allocates nothing, locks nothing.
    int32_t publish(std::int32_t band) noexcept;

    // The C entry the host calls, with `this` as its context.
    static int32_t hook(void* context, std::int32_t band) noexcept;

private:
    Bridge& bridge_;
    const std::uint32_t count_;
    std::unique_ptr<float[]> now_;
    std::unique_ptr<float[]> last_;
    // A writer of its own on the shared block: bound, never offered, so the
    // processor's own Telemetry keeps the meters and this one only the
    // curves (ADR-0272 decision 2: one writer per curve). On the heap
    // because its private block is too big for a control thread's stack.
    std::unique_ptr<Telemetry> writer_;
    void* block_ = nullptr;
    double sample_rate_ = 48000.0;
    std::atomic<float> host_tempo_{0.0f};
    float last_tempo_ = 0.0f;
    std::int32_t last_band_ = -1;
    bool published_ = false;
};

}  // namespace sonora::native::format
