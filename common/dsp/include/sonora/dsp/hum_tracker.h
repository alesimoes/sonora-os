// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analysis half of the mains hum remover (ADR-0370): finds the mains
// phase to a few microseconds and the amplitude and phase of every harmonic
// of it, from the signal being cleaned.
//
// Method: synchronous (cycle-locked) analysis. A phase accumulator runs at
// the estimated mains frequency f0. At each whole cycle the samples of that
// cycle are resampled onto a uniform grid in PHASE (8-point Lagrange) and one FFT gives the complex amplitude X_n of every
// harmonic n at once, with the bins orthogonal by construction. Hum is the
// part of X_n that repeats from cycle to cycle: it is averaged into a template
// C_n (exponential, the `adapt` time constant); a played note, whose partials
// are not locked to f0, averages away at about 1 / (2 pi |n f0 - f_note| T).
// This is a lock-in amplifier per harmonic at the cost of one FFT per cycle:
// time-synchronous averaging in the frequency domain (P. D. McFadden, "A
// revised model for the extraction of periodic waveforms by time domain
// averaging", Mech. Syst. Signal Process. 1(1), 1987).
//
// Phase tracking. The same measurements drive a phase-locked loop (F. M.
// Gardner, Phaselock Techniques, 3rd ed., 2005, ch. 2) whose filter is a
// Kalman tracker (see track() in the source): the
// fundamental's phase error is the least-squares fit of the harmonics' phase
// errors, arg(X_n C_n*) = n theta, weighted by each harmonic's coherent energy.
// Harmonic n multiplies the error by n, so 133 harmonics make the loop 133
// times as sensitive as the fundamental alone, which is what keeps the 8 kHz
// partial in the removal band. Only harmonics up to n_lim take part, with
// n_lim growing as the loop's own error shrinks, so the lock is acquired from
// the low harmonics (phase unambiguous) upwards.
//
// Acquisition. A loud guitar can bury the low harmonics a loop would first
// lean on, so the lock is not bootstrapped from the first cycles. The tracker
// collects kAcqCycles cycle spectra at the nominal frequency, then scans the
// frequency offset -1..+1 Hz for the one at which harmonics 1..48 all line up
// in phase from cycle to cycle (a guitar partial lines up at an offset of its
// own for each harmonic, never the same one), and starts the loop from the
// coherent average at that offset.
//
// A confidence per harmonic (signal-to-noise of the template against the
// cycle-to-cycle scatter) gates what the synthesiser may subtract.
//
// Audio thread: prepare() allocates everything; push() and step() never do.
// step() is one bounded job (one channel's analysis, or the loop and template
// update), so a caller spreads a cycle's work over several blocks.
#pragma once

#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/dsp/fft.h"
#include "sonora/rt.h"

namespace sonora::dsp {

// 8 kHz over the lowest mains in the 50 Hz family (49.5 Hz) is 161.6.
inline constexpr std::uint32_t kHumMaxHarmonics = 164;
inline constexpr std::uint32_t kHumMaxChannels = 2;
inline constexpr std::uint32_t kHumAcqCycles = 48;
inline constexpr std::uint32_t kHumAcqHarmonics = 48;
// Offsets scanned: -1 .. +1 Hz in 0.01 Hz steps (hum_acquire.cpp).
inline constexpr std::uint32_t kHumAcqCandidates = 201;

enum class HumState : std::uint8_t { Collecting, Scanning, Tracking };

class HumTracker {
public:
    bool prepare(double sample_rate, std::uint32_t channels);
    // Back to the first cycle, at `nominal_hz` (50 or 60), keeping settings.
    void reset(double nominal_hz) noexcept;

    // Template time constant, seconds (the `adapt` parameter).
    void set_adapt(double seconds) noexcept { adapt_ = seconds; }
    // Freezes the template; the loop still follows the phase. While held, each
    // harmonic is subtracted only as far as the signal still shows it in phase
    // with the template (hold_step() in the source).
    void set_hold(bool hold) noexcept SONORA_RT;
    // Template adaptation runs `factor` times faster until reset or cleared.
    void set_boost(double factor) noexcept { boost_ = factor < 1.0 ? 1.0 : factor; }

    // The phase (cycles) of the first sample of the next push(), and the
    // advance per sample. Constant between jobs, so a caller reads the phase
    // of sample i of a block as phase() + i * increment().
    double phase() const noexcept { return cum_; }
    double increment() const noexcept { return dphi_; }
    // How far the hum is ahead of the accumulator at `phase` (a value of
    // phase() + i * increment()), predicted from the last cycles. The
    // synthesiser reads its table at phase + offset(phase).
    double offset(double phase) const noexcept SONORA_RT;

    // Writes the block into the history and advances the phase.
    void push(const float* const* x, std::uint32_t frames) noexcept SONORA_RT;
    // One job; false when there is nothing ready to do.
    bool step() noexcept SONORA_RT;
    // What the next job costs in units of a small one (a scan job tries one
    // candidate offset over 48 harmonics: about three of the others, 22 us
    // against 8 us on the development machine).
    std::uint32_t next_cost() const noexcept { return state_ == HumState::Scanning && !scan_done_ ? 3u : 1u; }

    double f0() const noexcept { return f_int_; }
    HumState state() const noexcept { return state_; }
    // The last finished acquisition scan: its best score (0..1, the mean
    // coherence of harmonics 1..48 at the best offset) and offset in Hz.
    // Whether it was good enough is the caller's decision in Auto, so a
    // scan below `min_score` is reported, not acted on, until accept().
    double acq_score() const noexcept { return acq_score_; }
    double acq_offset_hz() const noexcept { return acq_delta_; }
    bool acq_ready() const noexcept { return state_ == HumState::Scanning && scan_done_; }
    // Starts the loop from the finished scan. Ignored when not acq_ready().
    void accept() noexcept;
    // Throws the finished scan away and collects a new window.
    void restart_acquisition() noexcept;
    // Minimum score the tracker accepts by itself (set_auto_accept(0) leaves
    // the decision to the caller, as Auto does between 50 and 60 Hz).
    void set_auto_accept(double min_score) noexcept { auto_accept_ = min_score; }
    std::uint32_t channels() const noexcept { return ch_; }
    // Cycles analysed since reset().
    std::uint64_t cycles() const noexcept { return count_; }
    // Harmonics the loop currently uses.
    std::uint32_t n_lim() const noexcept { return nlim_; }
    // RMS of the loop's phase error, in cycles of the fundamental.
    double phase_error() const noexcept;
    bool locked() const noexcept;
    // Fraction (0..1) of the energy of harmonics 1..48 that repeats cycle to
    // cycle: what tells 50 Hz from 60 Hz in Auto.
    double coherence() const noexcept { return coherence_; }
    // Number of harmonics (up to `max_n`) with a confidence above one half.
    std::uint32_t locked_harmonics(std::uint32_t max_n) const noexcept;
    // Cycles dropped because the jobs could not keep up.
    std::uint64_t dropped() const noexcept { return dropped_; }
    // Increments each time the template was updated.
    std::uint64_t generation() const noexcept { return generation_; }

    // Confidence-weighted complex amplitude of harmonic n (1-based) in
    // channel c: the hum to subtract, before depth, taper and top.
    std::complex<double> hum(std::uint32_t c, std::uint32_t n) const noexcept {
        return gain_[c][n] * tmpl_[c][n];
    }
    double confidence(std::uint32_t c, std::uint32_t n) const noexcept { return gain_[c][n]; }

private:
    struct Cycle {
        std::uint64_t first = 0, last = 0;
        double c0 = 0.0;
    };
    static constexpr std::uint32_t kQueue = 4;

    void analyse(const Cycle& cy, std::uint32_t c, std::uint32_t part) noexcept;
    void loop_step() noexcept;
    void template_step(std::uint32_t c) noexcept;
    void begin_hold() noexcept SONORA_RT;
    void hold_step(std::uint32_t c, double alpha) noexcept SONORA_RT;
    // The cycle-to-cycle spread the loop weighs harmonic n with: the
    // template's own, or while it is held what the signal shows now.
    double spread(std::uint32_t c, std::uint32_t n) const noexcept {
        return hold_ && seen_[c][n] >= 2 ? noise_[c][n] : scatter_[c][n];
    }
    void finish_cycle() noexcept;
    void collect() noexcept;
    void scan_step() noexcept;
    void finish_scan() noexcept;
    void track(double tc, double r_meas) noexcept;
    void advance(double dt) noexcept;
    // Phase of the cycle against the template (radians of the fundamental);
    // *r_cycles receives the variance of that estimate, in cycles squared.
    double phase_fit(double* r_cycles) const noexcept;
    void enqueue(const Cycle& cy) noexcept;

    double fs_ = 48000.0;
    std::uint32_t ch_ = 0, grid_ = 0, ring_mask_ = 0;
    RealFft fft_;
    std::vector<double> grid_buf_;
    std::vector<std::complex<double>> spec_;
    std::vector<float> ring_x_[kHumMaxChannels];
    std::vector<double> ring_ph_;

    std::uint64_t write_ = 0;
    double cum_ = 0.0, dphi_ = 0.0;
    std::int64_t cur_cycle_ = 0;
    std::uint64_t cycle_first_ = 0;
    bool partial_ = true;
    Cycle queue_[kQueue];
    std::uint32_t q_head_ = 0, q_len_ = 0, stage_ = 0;

    std::complex<double> x_[kHumMaxChannels][kHumMaxHarmonics + 1];
    std::complex<double> tmpl_[kHumMaxChannels][kHumMaxHarmonics + 1];
    double scatter_[kHumMaxChannels][kHumMaxHarmonics + 1];
    std::uint32_t seen_[kHumMaxChannels][kHumMaxHarmonics + 1];
    double gain_[kHumMaxChannels][kHumMaxHarmonics + 1];
    // Hold only: the spread of the signal about the held template, and the
    // share of the template found in it (1: all of it, in phase).
    double noise_[kHumMaxChannels][kHumMaxHarmonics + 1] = {};
    double present_[kHumMaxChannels][kHumMaxHarmonics + 1] = {};

    double nominal_ = 60.0, f_int_ = 60.0;
    double adapt_ = 2.0, boost_ = 1.0;
    std::uint32_t settle_ = 0;
    bool hold_ = false;
    std::uint64_t count_ = 0, dropped_ = 0, generation_ = 0;
    std::uint32_t nlim_ = 3;
    double sig2_ = 0.01, coherence_ = 0.0;
    // Kalman state: phase error (cycles), its slope and acceleration, at stamp_.
    bool tracking_ = false;
    double th_ = 0.0, v_ = 0.0, a_ = 0.0, stamp_ = 0.0;
    double p_[3][3] = {};
    double innov2_ = 0.0;
    bool disturbed_ = false;
    double theta_used_ = 0.0, coh_num_ = 0.0, coh_den_ = 0.0;
    std::uint64_t rs_k_ = 0;
    std::int64_t last_c0_ = 0;
    std::uint32_t skipped_ = 0;
    // Acquisition.
    HumState state_ = HumState::Collecting;
    std::vector<std::complex<double>> acq_;  // [cycle][channel][harmonic - 1]
    std::uint32_t acq_n_ = 0, scan_j_ = 0, poor_ = 0;
    bool scan_done_ = false;
    double acq_score_ = 0.0, acq_delta_ = 0.0, auto_accept_ = 0.12;
    std::vector<double> scan_score_;
    double acq_stamp_[kHumAcqCycles] = {};
};

}  // namespace sonora::dsp
