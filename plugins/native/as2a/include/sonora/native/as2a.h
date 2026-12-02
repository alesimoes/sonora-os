// SPDX-License-Identifier: GPL-3.0-or-later
//
// AS-2A: a levelling amplifier that follows the owner's circuit (ADR-0356,
// brain/research/as-2a-owner-circuit.md): input transformer, pads, optical
// cell as a shunt at the first grid, tube gain stages and a push-pull output
// into a transformer (common/dsp As2aAudioPath), and a tube side chain with
// the electroluminescent panel and the photocell (As2aSideChain). The
// separate plugin `opto` keeps the reissue's behaviour; neither is a mode of
// the other.
//
// Parameters (ids are session state: append only):
// - peak_reduction 0..100 %, printed 0..10 on the panel: the side chain's
//   pot. It sets the threshold and the amount together. 0 is no reduction.
// - gain -12..+24 dB: make-up after the output transformer. The drawing has
//   no gain control; it does not change the compression.
// - mode: compress (the Limit switch closed, the 10k bypassed) or limit.
// - sc_hp: off or the 150 Hz high-pass in the side chain (the switch selects
//   the smaller coupling capacitor; the corner the drawn parts give is
//   As2aSideChain::hp_corner_hz()).
// - meter_mode: GR or OUT, the faceplate's meter. A real stepped parameter so
//   the view is saved with the state; the audio never reads it. Both meters
//   are published either way.
// - link: two channels share one side chain (one cell); unlinked, two.
// - mix: dry against processed, for parallel compression (ours).
// - external_sc: the side chain listens to the key input instead of the input.
// - quality: eco (default, no latency), standard (4x) or high (8x) in the
//   audio path; latency is the oversampler's and the dry is delayed by it.
//   Reconfigures (ADR-0011 1.5), so not automatable.
// The reissue's `emphasis` is not carried: the HP switch is the circuit's.
//
// The loop. The side chain reads node A of the audio path and the audio path
// needs the photocell's resistance, so within a sample they depend on each
// other. They are solved in SUB-BLOCKS of kSubBlock (16) samples at the base
// rate: the audio path runs a sub-block with the shunt the side chain gave at
// the end of the previous one, and the side chain then consumes that
// sub-block's node A. The cell's own time constants are milliseconds (attack
// about 2.5 ms), so a 0.33 ms hold is not audible; the suite checks the
// reduction against a per-sample reference. The sub-blocks sit on a global
// grid that the host's block size does not move, so the output does not
// depend on it.
//
// Stereo link: the side chain is fed the mean of the two channels' node A,
// as `opto` joins its grids (an anti-phase pair cancels, as there; unlink
// for it). One cell, both channels get the same shunt.
// External key: the key goes through its own copy of the audio path's front
// end (the same oversampler, T1, pads, Limit switch and the held cell's share
// of the divider: As2aAudioPath::process_key), so a key that is the input is
// the switch off to the bit (the host connects the input there when nothing is
// routed). It runs whether or not the switch is on.
//
// Initial state. A value delivered as a jump (the host's first block, a
// re-activation) lands the audio path's GAIN and Limit and the side chain's
// pot on it at once (on_param), so a fresh instance and a re-prepared one
// render the same bits; the sub-block grid restarts at reset().
//
// Calibration (accepted, S1): the plan's literal "0 dBFS = +12 dBu at the
// primary and unity gain" cannot hold with the circuit's +38 dB of gain (the
// output stage would clip near -14 dBFS). The audio path trims the input by
// 1 / G measured in prepare(): unity at minimum reduction and GAIN 0 dB, 0
// dBFS out is +12 dBu at the secondary, and the tubes run at the levels they
// were drawn for with 12 dB of headroom above 0 dBFS.
#pragma once

#include <memory>

#include "sonora/native/processor.h"

namespace sonora::native {

std::unique_ptr<Processor> make_as2a();

namespace as2a {
enum : std::uint32_t {
    kBypass = 0,
    kPeakReduction,
    kGain,
    kMode,
    kScHp,
    kMeterMode,
    kLink,
    kMix,
    kExternalSc,
    kQuality,
    kParamCount,
};
// Meter slots (UiHints::meters): the gain reduction in dB, the input and
// output peaks in dBFS (the base publishes the last two), the lamp 0..1
// (the EL panel's drive).
enum : std::uint32_t { kMeterGr = 0, kMeterIn, kMeterOut, kMeterLamp };
// Oversampling factor of each quality choice.
constexpr std::uint32_t kFactors[] = {1, 4, 8};
// Samples per sub-block of the loop above.
constexpr std::uint32_t kSubBlock = 16;
}  // namespace as2a

}  // namespace sonora::native
