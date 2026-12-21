// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every Modern profile's paths, built at prepare() (plan finisher.role_rack
// A.2), so a profile change or a Classic/Modern switch on the audio thread
// is a crossfade between already-prepared runners, never a build: the
// `profile` and `engine` parameters are not reconfiguring (ADR-0356
// section 11). Only the active profile's runner sounds, and only in Modern;
// the others sleep at no cost.
//
// The Classic guarantee: with the engine on Classic the bank adds nothing.
// After prepare() in Classic no runner is ever processed; after a switch
// back to Classic the paths fade out over kActivationMs and then sleep.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "sonora/dsp/smoothing.h"
#include "sonora/finisher/modern/macros.h"
#include "sonora/finisher/modern/path_runner.h"

namespace sonora::finisher::modern {

// A profile or engine switch fades the paths over this, like the 250 ms
// profile glide of the tonal stage but shorter: a path is a level, not a
// shape the deciders must follow.
inline constexpr double kActivationMs = 50.0;

class PathBank {
public:
    // One PathSet per profile index (empty sets allowed). Control thread.
    bool prepare(const std::vector<PathSet>& table, PathFactory& factory, double sample_rate,
                 std::uint32_t max_frames, std::uint32_t channels, std::uint32_t budget, std::string& error);

    // Lands every fade and gain on the given state (prepare, reset).
    void land(std::size_t profile, bool modern, const MacroValues& macros) noexcept SONORA_RT;
    void reset(std::size_t profile, bool modern, const MacroValues& macros) noexcept SONORA_RT;

    // Adds the active profile's aligned paths into `out`.
    void process(const float* const* in, float* const* out, std::uint32_t frames, std::size_t profile,
                 bool modern, const MacroValues& macros) noexcept SONORA_RT;

    std::size_t profile_count() const noexcept { return slots_.size(); }
    const PathRunner& runner(std::size_t profile) const noexcept { return slots_[profile].runner; }
    // Whether any path of any profile ran in the last process() call.
    bool ran() const noexcept { return ran_; }

private:
    struct Slot {
        PathRunner runner;
        std::array<float, kMaxPaths> level{};  // linear, from the spec
        std::array<Macro, kMaxPaths> macro{};
        dsp::LinearSmoother active;
        double want = 0.0;
    };

    void set_gains(Slot& s, double activation, const MacroValues& macros) noexcept SONORA_RT;

    std::vector<Slot> slots_;
    bool ran_ = false;
};

}  // namespace sonora::finisher::modern
