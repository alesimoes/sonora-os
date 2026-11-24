// SPDX-License-Identifier: GPL-3.0-or-later
// The plug-in half of one offline bounce with inserts (ADR-0305): its render
// hosts, the runner its session is built around, and the checks the bounce
// loop makes around each process() call. The bounce thread only.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "sonora/bounce_offline_inserts.h"
#include "sonora/render_chain_runner.h"
#include "sonora/render_hosting.h"

namespace sonora::bounce_detail {

class OfflineRender {
public:
    // Every host spawned and Ready, or null with the reason. Before any
    // file is opened: a bounce that cannot start leaves nothing.
    static std::unique_ptr<OfflineRender> start(const OfflineInsertsEnv& env, const model::Snapshot& snapshot,
                                                const std::string& session_dir, std::string& error);

    RenderChainRunner& runner() { return *runner_; }
    const RenderHosting& hosting() const { return *hosting_; }
    uint32_t block_frames() const { return env_.block_frames; }

    // Before process(): every block given to a host is back. False with
    // the operator's line when one is not (a hang, a crash, a fault, a
    // latency change, a protocol break).
    bool before_block(std::string& error);
    // After process(): the runner found nothing wrong in the call.
    bool after_block(std::string& error) const;

private:
    explicit OfflineRender(const OfflineInsertsEnv& env) : env_(env) {}

    const OfflineInsertsEnv& env_;
    std::unique_ptr<RenderHostFactory> factory_;
    std::unique_ptr<RenderHosting> hosting_;
    std::unique_ptr<RenderChainRunner> runner_;
    uint64_t blocks_ = 0;
};

}  // namespace sonora::bounce_detail
