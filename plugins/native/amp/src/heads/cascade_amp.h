// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player of cascade.h. Per channel:
//
//   gate, TIGHT --> 4x up (2x above 60 kHz); a head may ask for more in Standard
//     --> [high-pass, valve curve, low-pass] per stage, stack, GAIN
//     --> snubber, body --> MASTER --> PRESENCE, DEPTH --> power_amp.h:
//     inverter, grids, push-pull pair and supply, transformer, speaker
//   --> down --> level
//
// Why not the circuit solver of head_engine.cpp: at its 2x a high-gain
// cascade aliased at -17 dB, and 4x, at twice the cost, bought 5 dB. Curves
// with first-order antiderivative anti-aliasing (Parker et al., DAFx-16,
// adaa.h) cost a fraction of a solved sample. Eco runs every head at 4x (2x
// from 88.2 kHz); Standard runs what the head needs to hold -70 dBc, up to 16x
// (CascadeChannel::oversample). What lands just above Nyquist needs, in both,
// the sharper decimator of CascadeChannel::up_share.
//
// Latency depends on the rate alone, never on a head, a switch or the quality
// (oversampling.h, `latency`).
#pragma once

#include <array>
#include <cstdint>

#include "../voice_input.h"
#include "heads.h"
#include "power_amp.h"
#include "sonora/dsp/adaa.h"
#include "sonora/dsp/biquad.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/dsp/tone_stack.h"
#include "sonora/rt.h"

namespace sonora::native::amp {

class CascadeAmp {
public:
    static constexpr std::uint32_t kMaxChannels = VoiceInput::kMaxChannels;
    static constexpr std::uint32_t kChunk = 16;

    // Not real-time. `spec.cascade` is on; spec.power.load is the rig's speaker.
    // `full` is the Standard quality: the head's own `oversample` on top.
    bool prepare(const HeadSpec& spec, double sample_rate, std::uint32_t channels, bool full);
    std::uint32_t latency() const noexcept { return latency_; }
    double level() const noexcept { return level_; }

    void reset() noexcept SONORA_RT;
    void set_knobs(const HeadKnobs& k, bool jump) noexcept SONORA_RT;
    void process(float* const* io, std::uint32_t frames) noexcept SONORA_RT;

private:
    struct OnePole {
        double a = 0.0, z = 0.0;
        double low(double x) noexcept SONORA_RT { return z = x + a * (z - x); }
        double high(double x) noexcept SONORA_RT { return x - low(x); }
    };
    struct Stage {
        OnePole coupling, miller, cathode, shelf;
        dsp::ValveCurve curve;
        double divider = 1.0;
        // 0 / 1: the part is not there (cascade.h).
        double charge = 0.0, conducts_v = 0.0;
        double cathode_floor = 1.0, shelf_floor = 1.0;
        double tick(double x) noexcept SONORA_RT {
            double v = coupling.high(x);
            // What the grid takes above the cathode charges the coupling
            // capacitor, which the leak (coupling's own pole) empties.
            if (charge > 0.0 && v > conducts_v) coupling.z += charge * (v - conducts_v);
            if (cathode_floor < 1.0) v = cathode_floor * v + (1.0 - cathode_floor) * cathode.high(v);
            v = divider * curve.process(miller.low(v));
            if (shelf_floor < 1.0) v = shelf_floor * v + (1.0 - shelf_floor) * shelf.high(v);
            return v;
        }
    };
    struct Channel {
        std::array<Stage, kMaxCascadeStages> stage;
        dsp::ToneStack stack;
        OnePole bright, cut, lift;
        double cap_x = 0.0, cap_y = 0.0;  // the Gain pot's capacitor
        double bcap_x = 0.0, bcap_y = 0.0;  // and the Bright switch's
        OnePole jumper;                     // the bright channel's cathode
        dsp::SvfState snub, body, scoop, presence, depth;
        PowerAmp power;
    };
    struct Drive {
        double gain = 0.0, gain2 = 0.0, master = 0.0, bright = 0.0;
        double cap = 0.0, cap_pole = 0.0;  // what the capacitor adds, and its high-pass
        double bcap = 0.0, bcap_pole = 0.0;  // the Bright capacitor's, faded by `bright`
    };

    bool prepare_oversampler(double sample_rate, std::uint32_t channels, bool full);
    bool build_stage(std::uint32_t k, Stage* stage) const;
    bool cathode_shelf(const StageSpec& s, double farads, double& floor, OnePole& filter) const;
    void design();
    void calibrate(double sample_rate);
    double tick(Channel& ch, double x, const Drive& d) noexcept SONORA_RT;
    void set_tone(const HeadKnobs& k, bool jump) noexcept SONORA_RT;
    void gain_capacitor(double farads, double position, double& share, double& high_pass) const noexcept SONORA_RT;
    void clear(Channel& ch) noexcept SONORA_RT;
    void part_channels() noexcept SONORA_RT;

    CascadeChannel v_;
    std::uint32_t channels_ = 0, factor_ = 1, latency_ = 0;
    double top_rate_ = 0.0, level_ = 1.0;
    double jumper_floor_ = 1.0;
    // Both inputs the same bits since reset(): one channel plays for both.
    bool mono_ = true;
    Drive now_, target_;
    HeadKnobs knobs_;
    dsp::SvfState::Derived snub_, body_, scoop_;
    double cut_pole_ = 0.0, bright_step_ = 0.0;
    dsp::SvfRamp presence_, depth_;
    dsp::Oversampler os_;
    VoiceInput input_;
    std::array<Channel, kMaxChannels> ch_;
};

}  // namespace sonora::native::amp
