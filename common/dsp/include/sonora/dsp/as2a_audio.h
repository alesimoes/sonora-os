// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio path of the owner's AS-2A, rev 2.2 (ADR-0356): input
// transformer T1, the 68k pads and the Limit switch, the optical cell as a
// shunt at V1's grid, V1 (12AX7), the concertina phase splitter, the
// push-pull output triodes and transformer T2 into 600 ohm. Each is solved
// per sample from the circuit (as2a_input.h, as2a_stage.h, as2a_output.h).
// The side chain (slice S2) closes the loop through two numbers per sample,
// the tap going out and the cell's resistance coming back (as2a_link.h).
//
// Modes. oversample_factor 1 is eco, the default: the tubes' plate current
// from tables (as2a_tables.h), no oversampling, zero latency. 2, 4 and 8
// run the law directly at the oversampled rate (Oversampler, FIR half-bands,
// exact latency()). The side chain and the cell are the caller's, at the
// base rate: a shunt value holds across a sample's sub-steps, and the tap is
// the mean of them.
//
// Level. The circuit's gain at minimum reduction (dark cell, Limit closed)
// is about +38 dB, and its output stage clips near 70 V on 600 ohm: with the
// plan's "0 dBFS = +12 dBu at the primary" and unity gain the circuit would
// clip at -14 dBFS. So prepare() measures the small-signal gain G once and
// trims the input by 1 / G: 0 dBFS in is then 12 dBu - G dB at the
// primary, 0 dBFS out is +12 dBu at the secondary, the gain at minimum
// reduction is 0 dB, and the tubes run at the levels they were drawn for,
// with 12 dB of headroom above 0 dBFS. The tap is reported at the
// plan's scale (divided by the trim), so a side chain calibrated to
// "+12 dBu at the primary" need not know.
//
// GAIN is a make-up after T2, -12 to +24 dB, smoothed.
//
// Real-time: process() allocates nothing, takes no lock and cannot throw;
// every buffer is sized in prepare().
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/as2a_input.h"
#include "sonora/dsp/as2a_link.h"
#include "sonora/dsp/as2a_output.h"
#include "sonora/dsp/as2a_stage.h"
#include "sonora/dsp/as2a_tables.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/rt.h"

namespace sonora::dsp {

class As2aAudioPath {
public:
    As2aAudioPath() = default;
    // The stages point at this object's own tables.
    As2aAudioPath(const As2aAudioPath&) = delete;
    As2aAudioPath& operator=(const As2aAudioPath&) = delete;

    // Not real-time. oversample_factor in {1, 2, 4, 8}; max_block is the
    // most frames one process() call may carry (larger calls are split).
    // Returns false for a bad argument or an operating point that does not
    // solve; the object is then unusable.
    bool prepare(double sample_rate, std::uint32_t oversample_factor, std::uint32_t max_block);
    // Every state back to its value after prepare(), bit for bit.
    void reset() noexcept SONORA_RT;

    // The Limit switch (closed = compress, the 10k bypassed). Applied smoothly.
    void set_limit_closed(bool closed) noexcept {
        input_.set_limit_closed(closed);
        key_input_.set_limit_closed(closed);
    }
    // Lands the smoothed controls (GAIN, the Limit switch) on their targets
    // at once: for a value that is the initial state, not automation.
    void snap_controls() noexcept SONORA_RT {
        gain_ = gain_mid_ = gain_target_;
        input_.snap_limit();
        key_input_.snap_limit();
    }
    // The make-up gain after T2, clamped to -12 .. +24 dB, smoothed.
    void set_output_gain_db(float db) noexcept;

    // Samples of delay from in to out (the oversampler's; 0 in eco).
    std::uint32_t latency() const noexcept { return os_.latency(); }
    std::uint32_t oversample_factor() const noexcept { return factor_; }

    // `n` frames. `shunt_ohms`: the photocell alone, ohms per frame (the 100k leak is put in parallel here), or null for
    // a dark cell. `node_a_out`: receives the side chain's tap per frame
    // (volts, plan scale), or null. `in` and `out` may be the same buffer.
    // A non-finite input sample is read as 0.
    void process(const float* in, float* out, int n, const float* shunt_ohms, float* node_a_out) noexcept SONORA_RT;

    // The side chain's tap for an external key: `key` through the same
    // oversampler and the same input network (T1, the pads, the Limit
    // switch, the cell's shunt) as process() sends the input through, so a
    // key equal to the input gives the tap process() reports, bit for bit.
    // `shunt_ohms` as in process(); `node_a_out` receives n frames. It has
    // state of its own, advanced by every call, which reset() clears.
    void process_key(const float* key, int n, const float* shunt_ohms, float* node_a_out) noexcept SONORA_RT;

    // Measurement and reporting.
    struct OperatingPoint {
        double v1_ip = 0.0, v2_ip = 0.0, v3_ip = 0.0;  // amperes
        double v3_plate_volts = 0.0;
        double reflected_load_ohms = 0.0;
    };
    OperatingPoint operating_point() const noexcept;
    // Volts of the primary per unit of input, relative to the plan's scale.
    double input_trim() const noexcept { return trim_; }
    // Small-signal gain of the untrimmed circuit at the calibration tone, linear.
    double circuit_gain() const noexcept { return circuit_gain_; }
    // Newton passes per tube-stage-sample since reset(): the cost in a
    // figure no machine moves. And how many samples restarted from the
    // operating point because a solve failed (zero on any sane input).
    double mean_passes() const noexcept;
    std::uint64_t restarts() const noexcept;

private:
    // One hi-rate sample: input units in, output units out (before GAIN).
    double step(double u, double shunt_ohms, double& node_a) noexcept SONORA_RT;
    double measure_circuit_gain();

    std::uint32_t factor_ = 1;
    std::uint32_t max_block_ = 0;
    double sample_rate_ = 48000.0;
    double trim_ = 1.0, circuit_gain_ = 1.0;
    double gain_target_ = 1.0, gain_mid_ = 1.0, gain_ = 1.0, gain_coef_ = 0.0;

    as2a::TubeTable table_ax7_, table_out_;
    as2a::TubeEval tube_ax7_, tube_out_;
    as2a::InputNetwork input_, key_input_;
    as2a::Preamp pre_;
    as2a::PushPull out_;
    Oversampler os_, key_os_;
    std::vector<float> scratch_, key_scratch_;
};

}  // namespace sonora::dsp
