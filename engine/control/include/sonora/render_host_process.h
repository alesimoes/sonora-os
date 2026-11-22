// SPDX-License-Identifier: GPL-3.0-or-later
//
// The real seams of render_host.h (ADR-0305): sonora-plugin-host processes
// in render mode, spawned through engine/plugin_client's HostSupervisor
// (SupervisorConfig::render_mode: SetRenderMode before Load, a clock of
// their own in WakeMode::Futex, no SCHED_FIFO so a bounce during playback
// never starves the live audio), and the steady clock with the futex.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "sonora/render_host.h"

namespace sonora {

struct RenderHostConfig {
    std::string host_path;
    std::vector<std::string> bundles;
    std::string scratch_dir = "/tmp";
};

// One supervisor for the bounce, made on the bounce's thread. Null with
// `error` when the host binary does not answer its --version as this engine
// speaks (wire 6), or the clock cannot be sealed.
std::unique_ptr<RenderHostFactory> make_render_host_factory(const RenderHostConfig& config, uint32_t sample_rate,
                                                            uint32_t block_frames, std::string& error);

std::shared_ptr<RenderTiming> steady_render_timing();

}  // namespace sonora
