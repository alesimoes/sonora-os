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
//        max(1/48 octave, 10 Hz), then level matched: m_i - 10 log10(mean
//        power over the grid), so only the shape counts; a point that
//        stands far off the octave's mean level (a held note's partial)
//        counts for less, kMatchTonalGuardDb;
//   t_i  the target, the same level match;
//   g_i  clamp((t_i - m_i) * weight_i * depth, +-range), then a short moving
//        average (points / 60), and fading to 0 dB over about half an octave
//        beyond the band edges (no cliff).
// The long-term average is an exponential mean of the STFT's bin powers with
// a time constant of `average_seconds` (a running mean at the start, so the
// first seconds are not biased to zero); it freezes on silence, and so do
// the gains. The FIR is designed by frequency sampling, Hann-windowed and
// delayed by taps / 2 (A. V. Oppenheim and R. W. Schafer, Discrete-Time
// Signal Processing, 3rd ed., §7.5), and run by the zero-delay partitioned
// convolver (dsp/convolver.h, W. G. Gardner, JAES 43(3), 1995), so the
// declared latency is exactly taps / 2.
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

namespace sonora::tonaltrim {

struct MatchParams {
    double depth = 1.0;                                    // 0 .. 1
    double range_db = kMatchDefaultRangeDb;                // per-point ceiling
    double average_seconds = kMatchDefaultAverageSeconds;  // long-term time constant
    double update_seconds = kMatchDefaultUpdateSeconds;    // FIR redesign period
};

// Clamps every field into its range, a non-finite one to the default.
MatchParams sanitize_match(const MatchParams& p) noexcept SONORA_RT;

class MatchEngine {
public:
    // channels 1 or 2 (one linked curve from the channels' mean power, the
    // same FIR on both: the image never moves). Allocates; false for an
    // unsupported rate, layout or grid.
    bool prepare(double rate, std::uint32_t channels, const MatchGridSpec& spec = kGuitarMatchGrid);
    // Signal state only (history, averages, convolvers); the gains return to
    // 0 dB at the next design chunk. The target and the parameters are kept.
    void reset() noexcept SONORA_RT;

    void set_params(const MatchParams& p) noexcept SONORA_RT;
    // The target on the grid, grid_size() values; weight (0..1 per point,
    // null = all 1). Any absolute level: the shape counts. Non-finite
    // values read as a point to leave alone (weight 0).
    void set_target(const double* db, const double* weight) noexcept SONORA_RT;
    // No target: the gains return to 0 dB at the next design.
    void clear_target() noexcept SONORA_RT;
    // in may alias out.
    void process(const float* const* in, float* const* out, std::uint32_t frames) noexcept SONORA_RT;

    const MatchGeometry& geometry() const noexcept { return geo_; }
    std::uint32_t latency() const noexcept { return geo_.latency; }
    std::uint32_t grid_size() const noexcept { return n_; }
    const std::vector<double>& grid_hz() const noexcept { return grid_hz_; }
    // The gains the current FIR was designed from (dB per grid point).
    const std::vector<double>& applied_db() const noexcept { return applied_db_; }
    // The last designed gains and the level-matched measurement behind them.
    const std::vector<double>& gains_db() const noexcept { return gain_db_; }
    const std::vector<double>& measured_db() const noexcept { return meas_db_; }
    // Frames of the long-term average so far (0: nothing measured yet).
    std::uint64_t frames_measured() const noexcept { return frames_; }
    std::uint64_t designs() const noexcept { return designs_; }

private:
    enum class Stage : std::uint8_t { Idle, Gains, Design, Install };

    void step() noexcept SONORA_RT;
    void on_hop() noexcept SONORA_RT;
    void analyse() noexcept SONORA_RT;
    void design_gains() noexcept SONORA_RT;
    void design_fir() noexcept SONORA_RT;
    void install() noexcept SONORA_RT;
    void render_chunk(const float* const* in, float* const* out, std::uint32_t len) noexcept SONORA_RT;
    bool build_tables(const MatchGridSpec& spec);

    MatchGeometry geo_;
    MatchGridSpec spec_ = kGuitarMatchGrid;
    std::uint32_t channels_ = 0;
    std::uint32_t n_ = 0;  // grid points
    std::vector<double> grid_hz_;
    MatchParams params_;
    std::uint32_t update_hops_ = 1;
    double avg_alpha_ = 0.0;

    // Analysis.
    dsp::RealFft ana_fft_;
    std::vector<double> ana_window_, ana_buf_, ring_, avg_, prefix_;
    std::vector<std::complex<double>> ana_spec_;
    double ana_scale_ = 0.0;
    std::vector<std::uint32_t> bin_lo_, bin_hi_;  // per grid point, inclusive
    std::uint32_t ring_pos_ = 0, ring_count_ = 0, hop_count_ = 0;
    std::uint64_t frames_ = 0;
    bool frozen_ = false;

    // Gains.
    std::vector<double> target_db_, target_w_, meas_lin_, point_prefix_, meas_db_, raw_db_, gain_db_, applied_db_;
    bool has_target_ = false;
    std::uint32_t smooth_points_ = 3;
    std::uint32_t guard_half_ = 1;  // points either side of the tonal guard's window

    // FIR design.
    dsp::RealFft design_fft_;
    std::vector<double> window_, design_imp_, design_h_;
    std::vector<std::complex<double>> design_spec_;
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
    Stage stage_ = Stage::Idle;
    std::uint32_t chunk_fill_ = 0;
    std::uint32_t hops_since_design_ = 0;
    bool dirty_ = false;
    bool flat_pending_ = false;
    std::uint64_t designs_ = 0;
};

}  // namespace sonora::tonaltrim
