// SPDX-License-Identifier: GPL-3.0-or-later
//
// The amplifier voices' table (voice_spec.h, ADR-0392).
//
// How the free figures (divider, gain_at_noon, drive_at_noon) were set: in an
// offline prototype of this chain, with a 200 Hz sine at -12 dBFS and every
// other control at noon, for the total harmonic distortion the class is
// known by as Gain goes 1, 3, 5, 7, 10:
//   Glass   0.9  0.5   3  19  38 %   clean to past noon
//   Tweed   1.2  1.0   8  26  35 %   breaks up at noon
//   Crown   2.2  5.6  19  28  33 %   crunch
//   Molten  25   34   35  35  35 %   saturated from the start
// Those are the prototype's figures, not a measurement of this code.
#include "voice_spec.h"

namespace sonora::native::amp {

namespace {

// N. Koren, "Improved vacuum tube models for SPICE simulations", Glass Audio
// 8(5), 1996, Table 1: the beam tetrode and the power pentode of the usual
// guitar output stages (mu, ex, kg1, kg2, kp, kvb).
constexpr dsp::PentodeDevice kBeamTetrode = {8.7, 1.35, 1460.0, 4500.0, 48.0, 12.0};
constexpr dsp::PentodeDevice kPowerPentode = {11.0, 1.35, 650.0, 4200.0, 60.0, 24.0};

// Treble, bass, middle, slope; treble, bass, middle capacitors.
constexpr dsp::ToneStackCircuit kStackTweed = {250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9};
constexpr dsp::ToneStackCircuit kStackGlass = {250e3, 250e3, 10e3, 100e3, 120e-12, 100e-9, 47e-9};
constexpr dsp::ToneStackCircuit kStackCrown = {220e3, 1e6, 22e3, 33e3, 470e-12, 22e-9, 22e-9};
constexpr dsp::ToneStackCircuit kStackMolten = {250e3, 1e6, 25e3, 47e3, 600e-12, 20e-9, 20e-9};

const VoiceSpec kVoices[kVoiceCount] = {
    // Glass: two clean stages with the scooped stack between them, a big
    // output stage that stays out of the way.
    {2,
     {{270.0, 100e3, 1.5e3, true, 34e3, 20.0, 12e3, 1.0}, {270.0, 100e3, 1.5e3, true, 100e3, 20.0, 9e3, 0.32}},
     kStackGlass, true, 0.21, 1.5,
     {kBeamTetrode, 430.0, -46.0, 4200.0, 0.12}},
    // Tweed: little before the stack, an output stage that gives way early,
    // on a supply that does too.
    {2,
     {{250.0, 100e3, 1.5e3, true, 68e3, 15.0, 10e3, 0.30}, {250.0, 100e3, 1.5e3, true, 220e3, 15.0, 8e3, 0.5}},
     kStackTweed, false, 0.135, 2.4,
     {kBeamTetrode, 400.0, -43.0, 5600.0, 0.30}},
    // Crown: the second stage biased cold and left without its bypass
    // capacitor, so it clips one side first; power pentodes.
    {3,
     {{300.0, 100e3, 2.7e3, true, 68e3, 60.0, 10e3, 0.30},
      {300.0, 100e3, 10e3, false, 470e3, 40.0, 8e3, 0.5},
      {300.0, 100e3, 820.0, true, 220e3, 40.0, 9e3, 0.30}},
     kStackCrown, false, 0.105, 1.6,
     {kPowerPentode, 450.0, -38.0, 3400.0, 0.12}},
    // Molten: four stages, the lows held back between them so the
    // distortion stays tight, an output stage that is mostly a level.
    {4,
     {{320.0, 220e3, 1.8e3, true, 68e3, 60.0, 9e3, 0.25},
      {320.0, 100e3, 1.8e3, true, 470e3, 90.0, 7e3, 0.16},
      {320.0, 100e3, 1.8e3, true, 470e3, 60.0, 7e3, 0.20},
      {320.0, 100e3, 3.9e3, false, 220e3, 40.0, 8e3, 0.5}},
     kStackMolten, false, 0.15, 1.3,
     {kBeamTetrode, 460.0, -50.0, 3800.0, 0.08}},
};

}  // namespace

const VoiceSpec& voice_spec(std::uint32_t voice) noexcept {
    return kVoices[voice >= 1 && voice <= kVoiceCount ? voice - 1 : 0];
}

}  // namespace sonora::native::amp
