// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Modern parallel-path runner (ADR-0356 section 11; plan
// finisher.role_rack A.2, A.3). prepare() builds every stage of a PathSet
// through the injected PathFactory, sets its parameters, prepares it and
// sizes every buffer and delay line; process() runs the paths and adds
// their sum into the base's output.
//
// Alignment: each path is delayed so that its own latency plus its delay
// equals `budget`, the latency of the signal it is summed with (the
// Finisher core's). The researcher measured the hand mix's parallel buses
// 66-76 samples off the dry path (brain/research/2026-12-20-role-profiles-
// from-the-mix.md): a comb whose first notch falls at 300-360 Hz. Here the
// offset is zero by construction and test_native_finisher_paths proves it
// to the sample. A path longer than the budget would have to delay the
// base too, which changes the reported latency and therefore Classic: it
// fails prepare() instead, with its name and both figures.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/finisher/modern/paths.h"
#include "sonora/finisher/path_factory.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

class PathRunner {
public:
    // Control thread. On false, `error` names the path, the stage and the
    // rule; the runner is then empty and process() adds nothing.
    bool prepare(const PathSet& set, PathFactory& factory, double sample_rate, std::uint32_t max_frames,
                 std::uint32_t channels, std::uint32_t budget, std::string& error);

    // Clears every stage, delay line and ramp state; gains land on target.
    void reset() noexcept SONORA_RT;

    std::size_t path_count() const noexcept { return count_; }
    std::uint32_t path_latency(std::size_t p) const noexcept { return paths_[p].latency; }
    std::uint32_t budget() const noexcept { return budget_; }

    // The path's linear gain into the sum; the next block ramps to it.
    void set_gain(std::size_t p, float gain) noexcept SONORA_RT;
    // Lands every gain on its target now (prepare, state restore).
    void land_gains() noexcept SONORA_RT;
    // No path audible and none ramping: process() would add nothing.
    bool silent() const noexcept SONORA_RT;

    // Adds the aligned paths into `out` (the base's output, `budget` behind
    // `in`). A path at gain 0 sleeps once its delay line has drained: it
    // costs nothing, and it is cleared when it wakes, so it never replays a
    // stale tail.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT;

private:
    struct Path {
        std::array<std::unique_ptr<native::Processor>, kMaxStages> stages;
        std::size_t stage_count = 0;
        std::uint32_t latency = 0;
        std::uint32_t delay = 0;  // budget - latency
        std::array<std::vector<float>, 2> ring;
        std::uint32_t ring_pos = 0;
        float gain = 0.0f, target = 0.0f;
        std::uint32_t quiet = 0;  // samples at gain 0, saturating at the delay
        bool asleep = true;
    };

    bool build(const PathSpec& spec, PathFactory& factory, Path& path, std::string& error) const;
    static bool drained(const Path& path) noexcept SONORA_RT;
    void wake(Path& path) noexcept SONORA_RT;
    void run(Path& path, const float* const* in, float* const* out, std::uint32_t at,
             std::uint32_t frames) noexcept SONORA_RT;

    std::array<Path, kMaxPaths> paths_;
    std::size_t count_ = 0;
    std::array<std::vector<float>, 2> work_;
    double rate_ = 48000.0;
    std::uint32_t max_frames_ = 0, channels_ = 0, budget_ = 0;
};

}  // namespace sonora::finisher::modern
