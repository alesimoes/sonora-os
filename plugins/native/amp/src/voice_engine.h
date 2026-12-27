// SPDX-License-Identifier: GPL-3.0-or-later
//
// One amplifier voice on the audio thread (ADR-0392). Per channel, stereo in
// stays stereo:
//
//   gate, TIGHT (voice_input.h) --> oversampler up -->
//     stage 1 --[stack, Glass]--> GAIN + BRIGHT --> stages 2..n
//     --[stack, the others]--> MASTER --> PRESENCE, DEPTH
//     --> push-pull pair on a sagging supply --> output transformer's band
//   --> oversampler down --> level
//
// Every valve is a static curve with first-order ADAA (valve_curves.h) and
// everything runs at 4x a 44.1 or 48 kHz session and 2x a faster one, so the
// curves always see 176 kHz or more. PRESENCE and DEPTH are the two ends of
// the output stage's feedback, drawn as what they do to its drive: a high
// and a low shelf before it.
//
// Level: prepare() plays a fixed chord at -12 dBFS through the voice with
// its controls at noon and sets the output so it leaves as loud as it came
// in, both under a loudspeaker-like low-pass. Changing voice is then a
// change of tone, not a jump, whatever the curves are.
//
// Latency: the oversampler's round trip, plus the half samples ADAA adds at
// the top rate, padded up to whole session samples. Crown's four curves come
// out exact; three (Glass, Tweed) or five (Molten) leave half a top-rate
// sample over, an eighth of a session sample at 4x and a quarter at 2x. The
// filters' own group delay is the amplifier's sound and is not counted.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sonora/dsp/adaa.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/dsp/tone_stack.h"
#include "sonora/rt.h"
#include "voice_input.h"
#include "voice_spec.h"

namespace sonora::native::amp {

// The panel's positions, 0 to 10, and the rest in their units.
struct VoiceKnobs {
    double gain = 5.0, bass = 5.0, middle = 5.0, treble = 5.0;
    double presence = 5.0, depth = 5.0, master = 5.0;
    double sag = 30.0;  // percent
    double tight_hz = 20.0;
    double gate_db = VoiceInput::kGateOffDb;
    bool bright = false;
};

class VoiceEngine {
public:
    static constexpr std::uint32_t kMaxChannels = VoiceInput::kMaxChannels;
    // set_knobs() is called at least this often, and process() takes no more.
    static constexpr std::uint32_t kChunk = 16;

    // Not real-time. False when a voice's circuit has no operating point.
    bool prepare(std::uint32_t voice, double sample_rate, std::uint32_t channels);
    std::uint32_t latency() const noexcept { return latency_; }
    // The level prepare() set. For reports.
    double level() const noexcept { return level_; }

    void reset() noexcept SONORA_RT;
    // The next process() moves to these over its block; `jump` puts them
    // there at once.
    void set_knobs(const VoiceKnobs& k, bool jump) noexcept SONORA_RT;
    // In place, frames <= kChunk.
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;

private:
    struct OnePole {
        double a = 0.0, z = 0.0;
        double low(double x) noexcept SONORA_RT { return z = x + a * (z - x); }
        double high(double x) noexcept SONORA_RT { return x - low(x); }
    };
    struct Stage {
        OnePole coupling, miller;
        dsp::ValveCurve curve;
        double divider = 1.0;
        double tick(double x) noexcept SONORA_RT { return divider * curve.process(miller.low(coupling.high(x))); }
    };
    struct Channel {
        std::array<Stage, kMaxPreampStages> stage;
        dsp::ToneStack stack;
        OnePole bright, power_in, iron_low, iron_high;
        dsp::SvfRamp presence, depth;
        dsp::SvfState presence_state, depth_state;
        dsp::ValveCurve power;
        double sag_env = 0.0;
        std::array<double, 8> pad{};
        std::uint32_t pad_at = 0;
    };

    // Drives that ramp across a block, volts per volt.
    struct Drive {
        double gain = 0.0, master = 0.0;
    };

    bool build_channel(const VoiceSpec& spec, double top_rate, Channel* ch) const;
    void calibrate(double sample_rate);
    double tick(Channel& ch, double x, const Drive& d) noexcept SONORA_RT;
    double power_stage(Channel& ch, double x) noexcept SONORA_RT;
    void set_shelves(const VoiceKnobs& k, bool jump) noexcept SONORA_RT;

    const VoiceSpec* spec_ = nullptr;
    std::uint32_t channels_ = 0;
    std::uint32_t factor_ = 1;
    std::uint32_t latency_ = 0;
    std::uint32_t pad_ = 0;
    double top_rate_ = 0.0;
    double level_ = 1.0;
    double sag_step_ = 0.0;
    double sag_depth_ = 0.0;
    double bright_amount_ = 0.0;
    Drive now_, target_;
    VoiceKnobs knobs_;
    dsp::Oversampler os_;
    VoiceInput input_;
    std::array<Channel, kMaxChannels> ch_;
};

}  // namespace sonora::native::amp
