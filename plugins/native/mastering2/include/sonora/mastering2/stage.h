// SPDX-License-Identifier: GPL-3.0-or-later
//
// One stage of the mastering console (ADR-0389 section 2): a processor, or
// none for a stage that only measures, with
// - a bypass that keeps the processor's latency, so no other stage moves when
//   it is switched, and that crossfades over 10 ms;
// - no cost but the delay line while it is bypassed: the processor stops, and
//   starts again from reset() with a warm-up before it is heard;
// - meters: the level in and out, and the processor's own gain reduction;
// - optional level matching, K-weighted, so the stage does not change loudness.
//
// A stage is replaced by a better processor by handing the constructor
// another one: the console and its tests know only this class.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/native/processor.h"
#include "sonora/rt.h"

namespace sonora::native::mastering2 {

struct StageMeter {
    float in_db = -120.0f;    // power over 300 ms
    float out_db = -120.0f;
    float change_db = 0.0f;   // out - in, 0 while there is no signal
};

class Stage {
public:
    // `processor` may be null: the stage passes the signal and has no latency.
    explicit Stage(std::unique_ptr<Processor> processor);
    Stage(Stage&&) = default;

    Processor* processor() noexcept { return processor_.get(); }
    const Processor* processor() const noexcept { return processor_.get(); }

    // Not real-time. The processor's reconfiguring parameters must be set.
    bool prepare(double sample_rate, std::uint32_t max_frames, std::uint32_t channels);
    void reset() noexcept SONORA_RT;
    std::uint32_t latency() const noexcept { return latency_; }

    // `jump`: outside playback, no fade.
    void set_on(bool on, bool jump) noexcept SONORA_RT;
    bool on() const noexcept { return on_; }
    // Whether the processor runs: on, or still fading out.
    bool running() const noexcept { return running_; }
    // A processor parameter. While it runs the change goes in as an event at
    // the next process(), so the processor smooths it.
    void set(std::uint32_t index, float value, bool jump) noexcept SONORA_RT;
    void set_level_match(bool on) noexcept SONORA_RT { match_ = on; }

    // In place, frames <= max_frames.
    void process(float* const* io, std::uint32_t frames, const Transport& transport) noexcept SONORA_RT;

    StageMeter meter() const noexcept;
    // What the processor's own gain-reduction meter says, dB >= 0; 0 for one
    // that has none, or while it is stopped.
    float gain_reduction_db() const noexcept SONORA_RT;

private:
    static constexpr std::uint32_t kMaxChannels = 2;
    struct Weighting {
        dsp::BiquadState a[kMaxChannels], b[kMaxChannels];
        double power = 0.0;
    };
    double weighted_power(Weighting& w, const std::vector<float>* x, std::uint32_t frames) noexcept SONORA_RT;
    void match_level(std::uint32_t frames) noexcept SONORA_RT;
    void mix(float* const* io, std::uint32_t frames) noexcept SONORA_RT;
    void track(double& tracker, double power, std::uint32_t frames) noexcept SONORA_RT;

    std::unique_ptr<Processor> processor_;
    const Processor* metered_ = nullptr;  // processor_ when it has a reduction meter
    double rate_ = 48000.0;
    std::uint32_t channels_ = 0;
    std::uint32_t latency_ = 0;

    bool on_ = false, running_ = false;
    std::uint32_t warm_ = 0, warm_len_ = 0;  // samples still played dry after a start
    std::uint32_t fade_ = 0, fade_len_ = 1;  // fade_len_: fully the processor

    std::vector<float> line_[kMaxChannels];  // the dry signal, latency_ + 1 long
    std::uint32_t line_pos_ = 0;
    std::vector<float> in_[kMaxChannels], dry_[kMaxChannels], wet_[kMaxChannels];

    std::vector<float> pending_;
    std::vector<std::uint8_t> has_pending_;
    std::vector<ParamEvent> events_;

    bool match_ = false;
    dsp::BiquadCoeffs k1_, k2_;
    Weighting dry_w_, wet_w_;
    double match_gain_ = 1.0;

    double in_power_ = 0.0, out_power_ = 0.0;
};

}  // namespace sonora::native::mastering2
