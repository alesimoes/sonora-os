// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Master's Loudness stage (ADR-0356 section 16; plan finisher.role_rack
// 11d): the one place the Finisher may raise loudness, and only when `loud`
// > 0 asks. Modern Master only; it runs after `level_match` and the A/B
// `match` (both measure before it) and before the true-peak ceiling.
//
//   in -> [native Clip kernel: input pre-gain, soft clip at the ceiling]
//      -> make-up gain -> wet/dry fade -> out
//
// The kernel is `org.sonora.clip` built by the PathFactory, at quality Off
// (residual ADAA at the session rate, ADR-0357; no oversampler, latency 0,
// which prepare() checks, so the Master's reported latency never moves).
// The make-up is here because the kernel's Output spans only -12..+6 dB and
// sits before its own sample-peak guard.
//
// The macro: at `loud` L %, pre-gain = input_db * L/100, ceiling =
// ceiling_db * L/100, make-up = makeup_db * L/100 (LoudCurve, the seed's
// `loud_curve`). A change reaches all three over `smoothing_ms` (20 ms): the
// kernel ramps its own Input and Ceiling over 20 ms (clip.cpp), the make-up
// and the wet/dry fade are ramped here over the same length.
//
// Why a wet/dry fade: at L -> 0 the ceiling reaches 0 dBFS, where the knee
// (softness 70 %) still starts at -4.2 dBFS, so the kernel is not the
// identity there. The fade goes to dry with `loud`, so 0 % is bit-identical
// (the stage sleeps and does not touch the buffer) and waking or sleeping is
// a 20 ms ramp, not a step.
//
// Real time: prepare() allocates and builds; process(), reset() never do.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "sonora/dsp/smoothing.h"
#include "sonora/finisher/modern/profile_schema2.h"
#include "sonora/finisher/path_factory.h"
#include "sonora/native/processor.h"

namespace sonora::finisher::modern {

inline constexpr const char* kLoudnessKernel = "org.sonora.clip";
inline constexpr float kLoudMaxPercent = 200.0f;

class LoudnessStage {
public:
    // Control thread. A curve that is absent or `gated` builds nothing: the
    // stage stays inert (active() false, process() returns at once).
    bool prepare(const LoudCurve& curve, PathFactory& factory, double sample_rate, std::uint32_t max_frames,
                 std::uint32_t channels, std::string& error);
    void reset() noexcept SONORA_RT;
    bool active() const noexcept { return clip_ != nullptr; }

    // Audio thread, in place. `loud_percent` is the target (0..200 %; a
    // non-finite value reads 0); the ramps start from where the last block
    // ended.
    void process(float* const* io, std::uint32_t frames, float loud_percent) noexcept SONORA_RT;

    // The make-up gain and wet fraction the last sample used (tests).
    double makeup_db_now() const noexcept { return makeup_db_.current(); }
    double wet_now() const noexcept { return wet_.current(); }

private:
    void aim(float loud_percent) noexcept SONORA_RT;
    void run_chunk(float* const* io, std::uint32_t at, std::uint32_t n) noexcept SONORA_RT;

    std::unique_ptr<native::Processor> clip_;
    LoudCurve curve_;
    std::uint32_t channels_ = 0, max_frames_ = 0;
    std::uint32_t input_index_ = 0, ceiling_index_ = 0;
    std::array<native::ParamEvent, 2> events_{};
    std::uint32_t event_count_ = 0;
    float aimed_ = 0.0f;
    bool asleep_ = true;
    dsp::LinearSmoother makeup_db_, wet_;
    std::array<std::vector<float>, 2> dry_;
};

// The three numbers at `loud_percent` (tests and the editor's readout).
struct LoudSettings {
    double input_db = 0.0, ceiling_db = 0.0, makeup_db = 0.0;
};
LoudSettings loud_settings(const LoudCurve& curve, float loud_percent) noexcept SONORA_RT;

}  // namespace sonora::finisher::modern
