// SPDX-License-Identifier: GPL-3.0-or-later
//
// The offline bounce's hosts (ADR-0305): one render host per strip with an
// active insert (a track, an aux return, the Master), built from the
// bounce's snapshot the way a session open builds the live ones (the scan's
// parameter order and defaults, the document's values and bypass, the saved
// state), all spawned first and then all awaited (R0: 64 in parallel were
// Ready in under 0.5 s; 30 s each is the bound). Never the live session's
// hosts: a hang or a crash here costs the bounce, not the session.
//
// It answers the render plan's chain and lane questions (ChainResolver,
// LaneResolver) with slot i for chain i at kRenderGeneration, and names the
// plug-in, its track and the reason when anything goes wrong. A refusal at
// start (not installed, refused by the scan, a state that cannot be read,
// a host that does not come up) is said before any file is opened.
//
// The bounce thread only; it allocates, spawns and waits.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/bounce_offline_inserts.h"
#include "sonora/plan_builder.h"
#include "sonora/render_chain_runner.h"

namespace sonora {

class RenderHosting {
public:
    static constexpr uint64_t kReadyTimeoutMs = 30'000;

    RenderHosting(const OfflineInsertsEnv& env, RenderHostFactory& factory, RenderTiming& timing);

    // Every chain of `snapshot` spawned, then awaited. `session_dir` is
    // where the saved states' files are. False with the reason, every host
    // already started then killed by the destructor.
    bool start(const model::Snapshot& snapshot, const std::string& session_dir, std::string& error);

    // Slot i's host, for RenderChainRunner.
    std::vector<RenderHost*> hosts() const;
    std::size_t chains() const { return chains_.size(); }

    void resolve(const model::TrackEdit& track, uint32_t engine_track, ChainBinding& binding) const;
    bool resolve_lane(const model::TrackEdit& track, model::Id insert, const std::string& key,
                      LaneTarget& target) const;

    // Every host's socket serviced; false, with the reason, when one broke
    // the contract or its latency moved since Ready (compensating mid-file
    // would shift the audio after it).
    bool check(uint64_t now_ms, std::string& error);

    // The operator's line for a runner failure: the plug-in, its track, what
    // happened, and that nothing was kept.
    std::string describe(const RenderChainRunner::Failure& f) const;

private:
    struct Chain {
        model::Id track = 0;
        std::string track_name;
        std::vector<model::Id> inserts;           // chain order
        std::vector<std::string> names;           // plug-in names, chain order
        std::vector<const plugin::probe::Record*> records;
        std::unique_ptr<RenderHost> host;
        uint32_t latency = 0;
        uint32_t latency_generation = 0;
        // ADR-0367: what the chain leaves, and its key's width (0: none).
        uint16_t out_channels = 1;
        uint16_t key_channels = 0;
    };

    bool plan_chain(const model::TrackEdit& track, const model::Snapshot& snapshot, const std::string& dir,
                    Chain& chain, plugin_client::ChainSpec& spec, std::string& error);
    bool await_ready(std::string& error);
    const Chain* chain_of(model::Id track) const;
    std::string who(const Chain& c, int32_t instance) const;

    const OfflineInsertsEnv& env_;
    RenderHostFactory& factory_;
    RenderTiming& timing_;
    std::vector<Chain> chains_;
};

}  // namespace sonora
