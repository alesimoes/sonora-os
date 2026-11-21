// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tone Match Drum's Shape stage (tonematch_drum.h): gate -> transient ->
// compressor -> four bells -> saturator, mono, with an amount that blends
// the shaped signal against its own input. The dynamics and the saturator
// are the natives themselves, owned; the bells are matched SVFs here.
//
// The natives are driven by ParamEvents at offset 0 of each block, only
// when a value changed, so each one's own smoother ramps the move (a
// set_param() would jump, and zipper). A stage whose controls sit at
// "off" (gate threshold -96 dB, transient 0/0, ratio 1, drive 0) is
// bypassed through its own latency-compensated, crossfaded bypass, so a
// default Shape is the input exactly, not "unity within rounding".
//
// Audio thread except prepare(). Nothing here allocates after prepare().
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "sonora/dsp/biquad.h"
#include "sonora/native/processor.h"
#include "sonora/rt.h"

namespace sonora::native::tonematch_drum {

// The Shape parameters as plain values (contract units), read by the
// processor from its targets each block.
struct ShapeControls {
    float gate_threshold_db = -96.0f, gate_range_db = -80.0f, gate_release_ms = 100.0f;
    float transient_attack_db = 0.0f, transient_sustain_db = 0.0f;
    float comp_threshold_db = 0.0f, comp_ratio = 1.0f, comp_attack_ms = 10.0f, comp_release_ms = 150.0f;
    std::array<float, 4> bell_hz{{60.0f, 400.0f, 2500.0f, 8000.0f}};
    std::array<float, 4> bell_db{{0.0f, 0.0f, 0.0f, 0.0f}};
    float sat_drive_db = 0.0f;
};

// Four peaking bells whose frequency and gain move per block with
// coefficient ramps (no zipper). At 0 dB a band's mix is exactly the input,
// so the flat EQ is bit-transparent.
class ShapeBells {
public:
    static constexpr int kBands = 4;
    void prepare(double rate) noexcept;
    void reset() noexcept;
    void target(int b, double hz, double gain_db, std::uint32_t frames) noexcept SONORA_RT;
    void jump(int b, double hz, double gain_db) noexcept SONORA_RT;
    float tick(float x) noexcept SONORA_RT;

private:
    dsp::SvfCoeffs coeffs(double hz, double gain_db) const noexcept SONORA_RT;
    double rate_ = 48000.0;
    double hz_[kBands] = {}, db_[kBands] = {};
    dsp::SvfRamp ramp_[kBands];
    dsp::SvfState state_[kBands];
};

class ShapeStage {
public:
    ShapeStage();
    // Control thread. All the natives at `rate`, mono, `max_frames`; their
    // latency is 0 in the settings used here (no look-ahead, saturator at
    // its "off" quality), which prepare() checks.
    bool prepare(double rate, std::uint32_t max_frames);
    void reset() noexcept SONORA_RT;
    // Values at once (prepare, reset): the natives' smoothers jump too.
    void jump(const ShapeControls& c) noexcept SONORA_RT;
    // In place on `x[0..frames)`. `amount_from`/`amount_to` ramp the blend
    // across the block.
    void process(float* x, std::uint32_t frames, const ShapeControls& c, double amount_from,
                 double amount_to) noexcept SONORA_RT;

private:
    struct Sub {
        std::unique_ptr<Processor> p;
        std::array<float, 24> sent{};  // last value sent, by native index
        std::uint32_t count = 0;       // the native's parameter count
    };
    void send(Sub& s, std::uint32_t index, float v, ParamEvent* ev, std::uint32_t& n, bool jump) noexcept SONORA_RT;
    void run(Sub& s, float* x, std::uint32_t frames, const ParamEvent* ev, std::uint32_t n) noexcept SONORA_RT;
    void drive(const ShapeControls& c, bool jump, std::uint32_t frames) noexcept SONORA_RT;

    Sub gate_, transient_, comp_, sat_;
    ShapeBells bells_;
    std::vector<float> dry_, tmp_;  // [max_frames]
    std::uint32_t max_frames_ = 0;
    // The events of the block being driven, per native.
    std::array<ParamEvent, 24> ev_gate_{}, ev_tr_{}, ev_comp_{}, ev_sat_{};
    std::uint32_t n_gate_ = 0, n_tr_ = 0, n_comp_ = 0, n_sat_ = 0;
};

}  // namespace sonora::native::tonematch_drum
