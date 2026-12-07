// SPDX-License-Identifier: GPL-3.0-or-later
//
// ValveStage: the one valve gain stage the colour processors share
// (ADR-0357; plan plugins.valve_drive, PR-4). A contract: nothing in the
// suite calls it yet, and no processor's sound changes with this header.
//
// It composes what common/dsp already has, in this order, per channel:
//
//   x --drive, reference scale--> Oversampler::up
//     --> valve (one of three, below) --> DC blocker --> [supply sag]
//     --> Oversampler::down --> makeup at the reference level --> y
//
// The valve, chosen at prepare by ValveStageConfig:
// - Triode + Circuit: TriodeStage (triode.h), the common-cathode stage
//   solved from its circuit with its coupling and Miller capacitances.
// - Pentode + Circuit: PentodeStage (pentode.h), Koren's pentode on its
//   transformer load line.
// - Triode or Pentode + Curve: the same device's static load-line curve,
//   tabulated in prepare from its operating point and played back with
//   first-order ADAA (adaa.h). The eco path: cheap, and anti-aliased at 1x.
//
// Why a DC blocker inside the oversampled domain: an asymmetric curve
// makes DC and sub-audio content proportional to the level, and makeup of
// up to +40 dB carries it to the output (measured in the plan's audit: DC
// at -65 and -87 dBFS on two processors). Blocking it before decimation
// keeps the decimator and the makeup working on an AC signal. One pole at
// kDcBlockHz (Smith, "Introduction to Digital Filters", the DC blocker
// y = x - x1 + R y1), placed in the top-rate domain so R does not depend
// on the oversampling factor's rounding.
//
// Supply sag (optional): a first-order approximation of the supply's
// series resistance seen by the stage's average current. The envelope of
// the stage's swing over the supply's own time constant lowers B+ by
// R_series I / B+, and the swing scales with it. The full supply-coupled
// solve (TriodeStage::small_signal_supply, supply.h) stays where it is;
// this is the cheap dynamic part a processor can turn on.
//
// Levels: a sine whose peak is the reference level (dBFS) drives the grid
// with kReferenceGridV peak at 0 dB of drive. Makeup returns that sine to
// the same level: with auto level, by the stage's RMS gain at the drive in
// use; without, by the inverse small-signal gain, so the clean level is
// unity and drive is heard as drive. The static paths read both from the
// curve (in the setters: bounded, no allocation). The triode circuit's
// grid current charges its input capacitor and shifts its bias on loud
// passages, which no static curve has (measured: 2.4 dB low at +18 dB of
// drive from the curve), so prepare() runs the circuit itself on the
// reference sine at every dB of drive and its makeup reads that table;
// its clean makeup is TriodeStage::small_signal_gain at 1 kHz.
//
// Latency is the oversampler's round trip, an exact number of base-rate
// samples, and latency_samples() reports it. The Curve path also delays
// by half a sample at the top rate (ADAA's rectangle), 0.5 / factor of a
// base sample: below a sample at every factor, so it is not PDC's, and
// the contract test pins the integer part.
//
// Threads: process(), reset() and every setter belong to the audio thread
// (or to whichever single thread owns the stage); nothing here is safe to
// call from two threads at once. process() before a successful prepare()
// leaves the buffer untouched.
//
// Bias and makeup: the static paths hear bias and their makeup is read at
// that bias; the triode circuit ignores bias, and so does its makeup.
// Because auto level compensates the bias shift, ValveStage is NOT the
// vari-mu seam: the push-pull pair and the remote-cutoff law belong to the
// vari-mu slice (plan PR-6), built over ValveCurve.
//
// Real time: prepare() allocates (oversampler buffers, tables, the
// triode's matrices); process() and the setters do not, nor lock, log or
// throw. Non-finite input resets the stage and silences that block (as
// the Finisher does since its non-finite recovery), so a NaN cannot stay
// in a filter state. Denormals are flushed by DenormalGuard
// (src/arch/), never by an inline intrinsic.
#pragma once

#include <cstdint>
#include <vector>

#include "sonora/dsp/adaa.h"
#include "sonora/dsp/oversampling.h"
#include "sonora/dsp/pentode.h"
#include "sonora/dsp/smoothing.h"
#include "sonora/dsp/supply.h"
#include "sonora/dsp/triode.h"
#include "sonora/rt.h"

namespace sonora::dsp {

// What a processor holds: the real stage, or the fake in host tests.
class ValveStageApi {
public:
    virtual ~ValveStageApi() = default;
    // Not real-time. oversample_factor in {1, 2, 4, 8}. False on a bad
    // argument or a circuit with no operating point.
    virtual bool prepare(double sample_rate, std::uint32_t max_block,
                         std::uint32_t oversample_factor) = 0;
    virtual void reset() noexcept SONORA_RT = 0;
    // One channel, in place. n <= max_block.
    virtual void process(float* io, std::uint32_t n) noexcept SONORA_RT = 0;
    virtual void set_drive_db(double db) noexcept SONORA_RT = 0;
    virtual void set_bias(double bias) noexcept SONORA_RT = 0;
    virtual void set_reference_level_dbfs(double dbfs) noexcept SONORA_RT = 0;
    virtual void set_auto_level(bool on) noexcept SONORA_RT = 0;
    // Base-rate samples, exact.
    virtual std::uint32_t latency_samples() const noexcept = 0;
};

enum class ValveKind : std::uint8_t { Triode, Pentode };
enum class ValveSolver : std::uint8_t { Circuit, Curve };

struct ValveStageConfig {
    ValveKind kind = ValveKind::Triode;
    ValveSolver solver = ValveSolver::Circuit;
    TriodeLaw triode_law = TriodeLaw::Dempwolf;
    TriodeStageCircuit triode_circuit;
    TriodeDevice triode_device;
    PentodeStageCircuit pentode_circuit;
    PentodeDevice pentode_device;
    bool supply_sag = false;
    SupplyCircuit supply;
};

class ValveStage final : public ValveStageApi {
public:
    static constexpr double kDcBlockHz = 5.0;
    static constexpr double kReferenceGridV = 0.25;   // peak, at 0 dB drive
    static constexpr double kBiasRangeV = 1.0;        // set_bias(+-1)
    static constexpr double kMaxDriveDb = 48.0;
    static constexpr double kSmoothSeconds = 0.02;
    // The Curve table: the grid swing it spans (+-40 V, past cutoff and
    // deep into grid conduction at the top drive) and its nodes, about
    // 10 mV apart: small next to the curvature of either law, and a table
    // that builds in tens of milliseconds.
    static constexpr double kCurveRangeV = 40.0;
    static constexpr std::uint32_t kCurvePoints = 8193;
    static constexpr double kMaxOutput = 16.0;        // +24 dBFS
    // The triode circuit's level table: run at this rate in prepare, 1 dB
    // apart over +-kMaxDriveDb (see build_circuit_level).
    static constexpr double kLevelTableRate = 96000.0;

    explicit ValveStage(const ValveStageConfig& config = {}) : cfg_(config) {}
    // Replaces the configuration; takes effect at the next prepare().
    void configure(const ValveStageConfig& config) { cfg_ = config; }
    const ValveStageConfig& config() const noexcept { return cfg_; }

    bool prepare(double sample_rate, std::uint32_t max_block,
                 std::uint32_t oversample_factor) override;
    void reset() noexcept SONORA_RT override;
    void process(float* io, std::uint32_t n) noexcept SONORA_RT override;
    void set_drive_db(double db) noexcept SONORA_RT override;
    void set_bias(double bias) noexcept SONORA_RT override;
    void set_reference_level_dbfs(double dbfs) noexcept SONORA_RT override;
    void set_auto_level(bool on) noexcept SONORA_RT override;
    std::uint32_t latency_samples() const noexcept override { return os_.latency(); }

    // The static curve every mode's makeup reads (volts in, volts out,
    // non-inverting). For tests and the processors' reports.
    const ValveCurve& curve() const noexcept { return curve_; }
    // Blocks silenced by non-finite input since prepare(). For tests.
    std::uint32_t nonfinite_resets() const noexcept { return nonfinite_resets_; }
    // Most solver iterations one top-rate sample took since prepare()
    // (Pentode + Circuit; 0 otherwise). The RT cost bound, for tests.
    std::uint32_t pentode_max_iterations() const noexcept { return pentode_.max_iterations(); }

private:
    bool build_curve();
    bool build_circuit_level();
    double valve(double vin, double bias_v) noexcept SONORA_RT;
    double dc_block(double v) noexcept SONORA_RT;
    double sag(double v) noexcept SONORA_RT;
    void update_targets() noexcept SONORA_RT;
    double makeup_for(double drive_db, double bias_v) const noexcept SONORA_RT;
    void run_top_rate(double* top, std::uint32_t n) noexcept SONORA_RT;

    ValveStageConfig cfg_;
    Oversampler os_;
    TriodeStage triode_;
    PentodeStage pentode_;
    ValveCurve curve_;     // the static curve: makeup, and the Curve solver
    ValveCurve player_;    // the Curve solver's ADAA state
    std::vector<double> gain_;   // per base sample, sized in prepare
    std::vector<double> bias_v_; // per base sample, sized in prepare
    // Triode + Circuit only: the circuit's own RMS output (volts) for the
    // reference sine at each whole dB of drive, and its small-signal gain.
    std::vector<double> circuit_rms_;
    double circuit_gain_ = 0.0;
    LinearSmoother drive_s_, makeup_s_, bias_s_;
    double fs_ = 48000.0;
    std::uint32_t factor_ = 1;
    std::uint32_t max_block_ = 0;
    bool prepared_ = false;
    double drive_db_ = 0.0, bias_ = 0.0, ref_dbfs_ = -18.0;
    bool auto_level_ = true;
    double volts_per_fs_ = 1.0;
    double dc_r_ = 0.0, dc_x1_ = 0.0, dc_y1_ = 0.0;
    double sag_a_ = 0.0, sag_k_ = 0.0, sag_env_ = 0.0;
    std::uint32_t nonfinite_resets_ = 0;
};

}  // namespace sonora::dsp
