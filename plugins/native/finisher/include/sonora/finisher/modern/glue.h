// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Glue stage (ADR-0356 section 12; plan finisher.role_rack S8):
// the existing tape kernel and the existing bus-compressor kernel in series,
// after the Master's tonal stage and before the true-peak ceiling, which
// stays last. Modern only; a profile without a `glue` block has none, and
// at amount 0 the stage is bypassed to the bit.
//
// Data (profile key `glue`, Master role profiles):
//   "glue": {"threshold_rel_db": 4.0, "stages": [
//       {"kind": "org.sonora.tape", "params": {"speed": 2, "drive": -0.5}},
//       {"kind": "org.sonora.mixbus", "params": {"ratio": 1, "mix": 60}}]}
// The compressor's threshold is programme-relative: the bus compressor stage
// follows a slow (3 s) RMS of the input plus `threshold_rel_db`, so the glue
// acts on the same peaks whatever level the mix arrives at (the hand mix's
// absolute threshold only held for its own level).
//
// Zero latency by construction: prepare() refuses a stage that reports any
// (tape at quality "off", motion off), so enabling the stage never moves the
// Master's reported latency and PDC stays exact. `amount` is a crossfade of
// the stage's output against its input, ramped across each block.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/finisher/modern/paths.h"
#include "sonora/finisher/path_factory.h"
#include "sonora/json/json.h"

namespace sonora::finisher::modern {

inline constexpr std::size_t kMaxGlueStages = 3;

struct GlueSpec {
    bool present = false;
    double threshold_rel_db = 0.0;
    std::vector<StageSpec> stages;
};

// Reads a profile's `glue` block (strict). Control thread.
bool parse_glue_block(const json::Value& block, GlueSpec& out, std::string& error);

class GlueStage {
public:
    // Control thread: builds and prepares the kernels. A spec that is not
    // `present` leaves the stage inert (process() returns at once).
    bool prepare(const GlueSpec& spec, PathFactory& factory, double sample_rate, std::uint32_t max_frames,
                 std::uint32_t channels, std::string& error);
    void reset() noexcept;
    bool active() const noexcept { return count_ != 0; }

    // Audio thread: in place, `amount` 0..1 (non-finite reads 0).
    void process(float* const* io, std::uint32_t frames, float amount) noexcept;

    // The gain reduction the compressor last applied is not read back; the
    // programme level the threshold follows is, for the tests and the meter.
    double programme_db() const noexcept { return programme_db_; }

private:
    void follow_level(const float* const* io, std::uint32_t frames) noexcept;

    std::array<std::unique_ptr<native::Processor>, kMaxGlueStages> stages_;
    std::size_t count_ = 0;
    std::uint32_t channels_ = 0, max_frames_ = 0;
    std::size_t bus_stage_ = kMaxGlueStages;  // the compressor, or none
    std::uint32_t threshold_index_ = 0;
    double rel_db_ = 0.0, rate_ = 48000.0;
    double mean_square_ = 0.0, programme_db_ = -60.0, applied_db_ = 1000.0;
    float amount_ = 0.0f;
    bool asleep_ = true;
    std::array<std::vector<float>, 2> dry_, wet_;
};

}  // namespace sonora::finisher::modern
