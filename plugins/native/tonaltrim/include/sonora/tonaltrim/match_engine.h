// SPDX-License-Identifier: GPL-3.0-or-later
//
// Tonal Trim "Match" engine (plan tonaltrim.match_mode): a static timbre
// match without the host. It steers a track's long-term spectrum to a target,
// point by point on a dense log-frequency grid (match_geometry.h), at equal
// loudness, through ONE fixed linear-phase FIR that changes only on a slow
// design hop. It shares nothing with the adaptive core (core.h): a different
// geometry, its own analysis, no per-hop FIR, so the adaptive mode and its
// goldens are untouched bit for bit.
//
// Per grid point i (the maths of tools/timbre_match.py):
//   m_i  the long-term average of the input's power, smoothed over
//        max(1/48 octave, 20 Hz), then level matched: m_i - 10 log10(mean
//        power over the grid), so only the shape counts; on a short
//        measurement a point that stands far off the octave's mean level (a
//        held note's partial) counts for less, kMatchTonalGuardDb;
//   t_i  the target, the same level match;
//   g_i  clamp((t_i - m_i) * weight_i * depth, +-range), then a short moving
//        average (points / 60), and fading to 0 dB over about half an octave
//        beyond the band edges (no cliff).
// Learn, and settle (ADR-0385, amendments 1 and 2). The long-term average
// is the mean of the STFT's bin powers over EVERYTHING measured since the
// learning started (rests and hiss are not measured: kSilencePower,
// kMatchGateRatio), every frame with the same weight:
//   - under kMatchLearnMinSeconds of signal the FIR stays flat;
//   - from then on a FIR is designed every `update_seconds` from the mean so
//     far, each from more signal than the last;
//   - from `average_seconds` of signal on (never under the minimum) the
//     measurement is SETTLED: it is what a state save keeps, and a new FIR
//     is installed only when a gain has drifted kMatchSettledStepDb, which
//     the mean of ever more signal does ever more rarely.
// It never stops learning. Amendment 1 froze the measurement at
// `average_seconds`: a bounce that started in a section with little low end
// then held that section's balance over the whole song (the owner's session:
// the mids 5 dB down, where 1 dB was asked). The mean of everything heard
// does not depend on where the listening started.
// The measurement is state, not signal: reset() keeps it, set_learned()
// restores one (a saved session, a bounce) with the weight of the signal it
// came from and the learning goes on from it; a change of `average_seconds`,
// or restart_learn(), forgets it. Before amendment 1 the FIR followed a
// short moving average and never settled: a moving EQ that chased the riff.
//
// Lock (ADR-0385, amendment 4). A mean of ever more signal still moves, so the
// timbre drifts through a song. With set_lock() the filter in use stays, and so
// does the measurement it was designed from (not a later one that had not moved
// the filter): nothing is analysed and nothing is designed, except for a change
// of target, depth, range or level, from that same measurement. Locked before
// there is a correction, the engine learns until the first one and holds that.
// Unlocked, the mean goes on from where it stopped.
//
// Level (plan native-finishers-v2, 5.1). With set_level_neutral() every
// design also carries one gain for the whole spectrum, so that the K-weighted
// power (ITU-R BS.1770 Annex 1) of the measured signal is the same after the
// curve as before it: the level is right from the first sample of a new
// filter, and nothing follows the programme afterwards. What the signal holds
// outside the band counts too (kMatchOutsideZones). Off, the engine designs
// and schedules exactly as it did before there was one.
//
// The FIR is designed by frequency sampling, Hann-windowed and
// delayed by taps / 2 (A. V. Oppenheim and R. W. Schafer, Discrete-Time
// Signal Processing, 3rd ed., §7.5), and run by the zero-delay partitioned
// convolver (dsp/convolver.h, W. G. Gardner, JAES 43(3), 1995), so the
// declared latency is exactly taps / 2.
//
// CPU class (ADR-0011 3.5): every transform and every long loop is sliced
// (sliced_fft.h, a few thousand butterflies or a few hundred points per
// slice), one slice per 128 samples, on the half of the convolver's 256
// block that its own transforms do not use; the kernel is installed a few
// partitions at a time (ConvolutionKernel::begin_set / set_partition) into the
// kernel nobody is listening to. Measured before this: p99.9 261 us and max
// 458 us per 128-sample block against the class's 150 and 300.
//
// A new FIR is installed into the idle one of two kernels and crossfaded
// over half an analysis hop; both convolvers always see the input, so a
// fade needs no warm-up. The work is spread over successive 256-sample
// chunks (analysis; gains; FIR design; kernel install) so no single
// process() call carries all of it; none of it allocates.
//
// Real time: prepare() allocates; everything else is noexcept, allocation
// free and lock free.
#pragma once

#include <array>
#include <complex>
#include <cstdint>
#include <vector>

#include "sonora/dsp/convolver.h"
#include "sonora/dsp/fft.h"
#include "sonora/rt.h"
#include "sonora/tonaltrim/match_geometry.h"
#include "sonora/tonaltrim/sliced_fft.h"

namespace sonora::tonaltrim {

struct MatchParams {
    double depth = 1.0;                                    // 0 .. 1
    double range_db = kMatchDefaultRangeDb;                // per-point ceiling
    double average_seconds = kMatchDefaultAverageSeconds;  // signal learned before it counts as settled
    double update_seconds = kMatchDefaultUpdateSeconds;    // FIR redesign period while learning
    // The band the correction may act in (Low cut, High cut): 0 dB outside,
    // fading over half an octave. At the defaults nothing is cut.
    double low_hz = kMatchNoLowHz;
    double high_hz = kMatchNoHighHz;
};

// Clamps every field into its range, a non-finite one to the default.
MatchParams sanitize_match(const MatchParams& p) noexcept SONORA_RT;

// The grid points a target says something about, first to last inclusive.
// Points outside are not matched, and do not count in the level match either:
// a reference that stops at 1 kHz says nothing of what the track has above it.
struct MatchCover {
    std::uint32_t first = 0;
    std::uint32_t last = 0xFFFFFFFFu;  // past the grid: to its end
};

class MatchEngine {
public:
    using Outside = std::array<double, kMatchOutsideZones>;

    // channels 1 or 2 (one linked curve from the channels' mean power, the
    // same FIR on both: the image never moves). Allocates; false for an
    // unsupported rate, layout or grid.
    bool prepare(double rate, std::uint32_t channels, const MatchGridSpec& spec = kGuitarMatchGrid);
    // Signal state only (history, convolvers). The measurement, the FIR, the
    // target and the parameters are kept: what was learned is not signal.
    void reset() noexcept SONORA_RT;

    // A change of average_seconds starts the learning again, unless locked.
    void set_params(const MatchParams& p) noexcept SONORA_RT;
    // Holds the correction in use (above, "Lock").
    void set_lock(bool on) noexcept SONORA_RT;
    // True once the measurement is settled (learned long enough, or restored)
    // or locked: it is what a state save keeps.
    bool held() const noexcept SONORA_RT { return held_ || holding_; }
    // The lock is in force: the filter is one that will not move.
    bool holding() const noexcept SONORA_RT { return holding_; }
    // 0..1 of the signal a locked engine asks for before its correction.
    double lock_progress() const noexcept SONORA_RT;
    // Moves whenever learned_db() changes: every design once settled, a
    // restore, a new learning.
    std::uint32_t learn_generation() const noexcept SONORA_RT { return learn_gen_; }
    // The settled measurement, level matched, grid_size() values in dB, and
    // how many analysis frames it is the mean of.
    const std::vector<double>& learned_db() const noexcept { return meas_db_; }
    std::uint64_t learned_frames() const noexcept SONORA_RT { return learned_frames_; }
    // Takes `db` (grid_size() values, as learned_db() gave them) as what
    // `frames` frames of signal measured: the FIR follows at the next design
    // chunk, and what is heard from now on is averaged into it.
    // `outside` (null: nothing known) is what learned_outside() gave with it.
    void set_learned(const double* db, std::uint64_t frames, const double* outside = nullptr) noexcept SONORA_RT;
    // K-weighted power outside the band, zone by zone, against that inside it.
    const Outside& learned_outside() const noexcept SONORA_RT { return outside_; }
    // Not real time, right after prepare() and set_learned(): the restored
    // measurement's filter at once, so that the first sample already has it.
    void design_restored() noexcept;
    // Forgets the measurement: flat, then learns from the next signal on.
    void restart_learn() noexcept SONORA_RT;

    // The target on the grid, grid_size() values; weight (0..1 per point,
    // null = all 1). Any absolute level: the shape counts. Non-finite
    // values read as a point to leave alone (weight 0).
    void set_target(const double* db, const double* weight, MatchCover cover = {}) noexcept SONORA_RT;
    // No target: the gains return to 0 dB at the next design.
    void clear_target() noexcept SONORA_RT;
    // Whether each design keeps the signal's loudness (above). A change is a
    // new design.
    void set_level_neutral(bool on) noexcept SONORA_RT;
    // The gain the current FIR carries for it, dB; 0 when off or flat.
    double makeup_db() const noexcept SONORA_RT { return applied_makeup_db_; }
    // in may alias out.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT;

    const MatchGeometry& geometry() const noexcept { return geo_; }
    std::uint32_t latency() const noexcept { return geo_.latency; }
    std::uint32_t grid_size() const noexcept { return n_; }
    const std::vector<double>& grid_hz() const noexcept { return grid_hz_; }
    // The gains the current FIR was designed from (dB per grid point),
    // without makeup_db().
    const std::vector<double>& applied_db() const noexcept { return applied_db_; }
    // The last designed gains and the level-matched measurement behind them.
    const std::vector<double>& gains_db() const noexcept { return gain_db_; }
    const std::vector<double>& measured_db() const noexcept { return meas_db_; }
    // Frames of the long-term average so far (0: nothing measured yet).
    std::uint64_t frames_measured() const noexcept { return frames_; }
    // No background job is half done, so measured_db() is whole: what a
    // reader that runs the engine offline waits for before it takes it.
    bool idle() const noexcept SONORA_RT { return phase_ == Phase::Idle; }
    std::uint64_t designs() const noexcept { return designs_; }

private:
    // One job at a time, a slice per step(): analysis (pack, FFT, post),
    // gains (prefix, points, guard, finish), FIR (spec, pre, FFT, unpack),
    // kernel (begin, parts). match_phases.cpp.
    enum class Phase : std::uint8_t {
        Idle, AnaPack, AnaFft, AnaPost, GainPrefix, GainPoints, GainGuard, GainFinish, GainLevel,
        FirSpec, FirPre, FirFft, FirUnpack, KernelBegin, KernelParts
    };

    void step() noexcept SONORA_RT;
    void run_phase() noexcept SONORA_RT;
    void ana_pack() noexcept SONORA_RT;
    void ana_fft() noexcept SONORA_RT;
    void ana_post() noexcept SONORA_RT;
    void gain_prefix() noexcept SONORA_RT;
    void gain_points() noexcept SONORA_RT;
    void gain_guard() noexcept SONORA_RT;
    void gain_finish() noexcept SONORA_RT;
    double cut_weight(std::uint32_t point) const noexcept SONORA_RT;
    void gain_level() noexcept SONORA_RT;
    void measure_outside() noexcept SONORA_RT;
    void fir_spec() noexcept SONORA_RT;
    void fir_pre() noexcept SONORA_RT;
    void fir_fft() noexcept SONORA_RT;
    void fir_unpack() noexcept SONORA_RT;
    void kernel_begin() noexcept SONORA_RT;
    void kernel_parts() noexcept SONORA_RT;
    // prepare(): the flat design, whole, then into both kernels.
    void design_flat() noexcept;
    void forget_measurement() noexcept SONORA_RT;
    // match_lock.cpp.
    void hold_correction() noexcept SONORA_RT;
    void keep_applied_measurement() noexcept SONORA_RT;
    void take_applied_measurement() noexcept SONORA_RT;
    void render_chunk(const float* const* in, float* const* out, std::uint32_t len) noexcept SONORA_RT;
    bool build_tables(const MatchGridSpec& spec);
    void build_level_tables(const MatchGridSpec& spec);

    MatchGeometry geo_;
    MatchGridSpec spec_ = kGuitarMatchGrid;
    std::uint32_t channels_ = 0;
    std::uint32_t n_ = 0;  // grid points
    std::vector<double> grid_hz_;
    MatchParams params_;
    std::uint32_t update_hops_ = 1;
    // Learn, then hold: frames before the first design, frames at the hold.
    std::uint64_t first_frames_ = 1, hold_frames_ = 1;
    bool held_ = false, hold_next_ = false;
    std::uint32_t learn_gen_ = 0;
    // Lock: asked for, and in force. The measurement the filter in use was
    // designed from (corrected_: there is one), which meas_db_ runs ahead of.
    bool lock_ = false, holding_ = false, corrected_ = false;
    bool measured_job_ = false;  // the design under way is a measurement's, not the flat one
    std::vector<double> applied_meas_db_;
    Outside applied_outside_{};
    std::uint64_t applied_frames_ = 0;
    // A restored measurement: its shape (linear, mean 1 over the grid) and the
    // frames it stands for; the frames heard since are averaged in with it.
    std::vector<double> prior_lin_;
    std::uint64_t prior_frames_ = 0, learned_frames_ = 0;
    double ref_ms_ = 0.0;     // the loudest frame learned from so far (mean square)
    double guard_mix_ = 1.0;  // the tonal guard's share in the design under way

    // Analysis.
    SlicedFft ana_sf_;  // a real FFT of analysis_n as a complex one of half
    std::vector<double> ana_window_, ring_, avg_, prefix_;
    std::vector<std::complex<double>> ana_z_, ana_tw_;
    double ana_scale_ = 0.0;
    double ana_alpha_ = 0.0, ms_ = 0.0, used_mean_ = 0.0;
    std::uint32_t frame_start_ = 0;
    std::vector<std::uint32_t> bin_lo_, bin_hi_;  // per grid point, inclusive
    std::uint32_t ring_pos_ = 0, ring_count_ = 0, hop_count_ = 0;
    std::uint64_t frames_ = 0;
    bool frozen_ = false;

    // Gains.
    std::vector<double> target_db_, target_w_, meas_lin_, point_prefix_, meas_db_, raw_db_, gain_db_, applied_db_;
    bool has_target_ = false;
    std::uint32_t cover_first_ = 0, cover_last_ = 0;  // what the target covers
    std::uint32_t cut_only_ = 0;                      // points under this index are never raised
    std::uint32_t smooth_points_ = 3;
    std::uint32_t guard_half_ = 1;  // points either side of the tonal guard's window

    // Level.
    struct OutsideBand {  // a run of analysis bins outside the grid
        std::uint32_t lo, hi, zone;
        double k;  // the K-weighting's power gain there
    };
    std::vector<OutsideBand> outside_bands_;
    std::vector<double> level_w_;  // per point: its bandwidth in bins times the K-weighting's power gain
    Outside outside_{}, prior_outside_{};
    bool level_neutral_ = false;
    double makeup_db_ = 0.0, applied_makeup_db_ = 0.0;
    double level_in_ = 0.0, level_out_ = 0.0;

    // FIR design.
    SlicedFft des_sf_;  // the inverse real FFT of taps, as a forward complex one of half
    std::vector<double> window_, design_mag_, design_imp_, design_h_;
    std::vector<std::complex<double>> des_z_, des_tw_;
    std::vector<std::uint32_t> bin_seg_;
    std::vector<double> bin_t_, bin_fade_;

    // Convolution.
    std::array<dsp::ConvolutionKernel, 2> kernels_;
    std::array<std::array<dsp::Convolver, 2>, 2> conv_;  // [kernel][channel]
    std::vector<float> out_a_, out_b_;
    std::vector<double> mix_buf_;
    double mix_ = 0.0;          // weight of kernel 1
    std::uint32_t goal_ = 0;    // the kernel mix_ is heading to
    std::uint32_t fade_hold_ = 0;
    std::uint32_t fade_len_ = 1;

    // Scheduling.
    Phase phase_ = Phase::Idle;
    std::uint32_t idx_ = 0;         // progress inside the phase
    std::uint32_t slice_ = 4096;    // work units per step
    std::uint32_t chunk_fill_ = 0;
    std::uint32_t hops_since_design_ = 0;
    bool dirty_ = false;
    bool flat_pending_ = false;
    std::uint64_t designs_ = 0;
};

}  // namespace sonora::tonaltrim
