// SPDX-License-Identifier: GPL-3.0-or-later
//
// The mix agent's measure render (E2, plan ai.agent_protocol §4): the staged
// copy played by the offline bounce's render (a private Session on a worker
// thread, never the live session or its audio thread) and measured as it
// goes: integrated loudness and true peak (BS.1770, dsp::LoudnessMeter) and
// crest (sample peak over RMS). Nothing is written: no file, no document.
//
// The contract's AgentMeasure carries these three figures; the plan's
// spectral balance and correlation need an AgentMeasure amendment first.
// Plug-in inserts run in render hosts as an offline bounce runs them
// (ADR-0305) when the server has hosting up; without it, or for a plug-in
// that runs in real time only, a staged copy with that insert is refused,
// as an offline bounce is.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>

#include "sonora/api/agent_control.h"
#include "sonora/bounce_offline_inserts.h"
#include "sonora/model/model.h"

namespace sonora {

namespace dsp {
class LoudnessMeter;
}

// Stereo blocks in, the three figures out. Allocates in prepare() only.
class MixMeasure {
public:
    MixMeasure();
    ~MixMeasure();
    bool prepare(uint32_t sample_rate);
    void add(const float* l, const float* r, std::size_t n);
    api::AgentMeasure result() const;

private:
    std::unique_ptr<dsp::LoudnessMeter> meter_;
    double sum_squares_ = 0.0;
    uint64_t samples_ = 0;
    float peak_ = 0.0f;
};

// One render at a time, owned by the control thread.
class AgentMeasureJob {
public:
    AgentMeasureJob() = default;
    ~AgentMeasureJob();
    AgentMeasureJob(const AgentMeasureJob&) = delete;
    AgentMeasureJob& operator=(const AgentMeasureJob&) = delete;

    // Refuses at once (`why`) what the render cannot play; otherwise starts
    // the worker on its own copy of `staged`.
    // `inserts` null: no hosting, and an active insert is refused.
    // `declick_frames` is BounceHooks::declick_frames.
    bool start(const model::Snapshot& staged, const std::string& session_dir,
               std::shared_ptr<const OfflineInsertsEnv> inserts, std::string& why,
               uint32_t declick_frames = 0);
    // False while it runs; then `ok` and `out` or `why`, and the worker is joined.
    bool finished(bool& ok, api::AgentMeasure& out, std::string& why);
    // Stops the render at its next block and joins it.
    void cancel();

private:
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> done_{false};
    bool ok_ = false;
    api::AgentMeasure out_;
    std::string why_;
};

}  // namespace sonora
